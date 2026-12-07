// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/Runtime/ActionExecutor.h"
#include "AgentPlayer/Adapters/JsonRpcTransport.h"
#include <algorithm>
#include <chrono>
#include <thread>

namespace AgentPlayer
{
namespace
{
template <typename T> T Require(Protocol::Result<T> result)
{
    if (auto const* error = std::get_if<Protocol::Error>(&result))
        throw BridgeError(error->Code, error->Message);
    return std::get<T>(std::move(result));
}

bool Uncertain(std::string const& code)
{
    return code == "transport_error" || code == "http_error" || code == "rpc_error" ||
        code == "invalid_response" || code == "unknown" || code == "timeout" || code == "world_timeout" ||
        code == "bridge_error" || code.rfind("world task threw", 0) == 0;
}

void Unknown(ActionCheckpoint& checkpoint, std::string code)
{
    checkpoint.Phase = "unknown";
    checkpoint.Receipt.Status = Protocol::ActionStatus::Unknown;
    checkpoint.Task = TaskStatus::Paused;
    checkpoint.Receipt.Failure = Protocol::Error{code, "Reconciliation required; the action was not resubmitted"};
}
}

ActionExecutor::ActionExecutor(IGameAdapter& adapter, IActionJournal& journal)
    : _adapter(adapter), _journal(journal) { }

void ActionExecutor::Begin(Protocol::ActionRequest request, std::string cursor,
    std::function<bool()> const& interrupted, bool retainControl, std::string goal)
{
    // One immutable action per journal also prevents accidentally reusing an old ID with new arguments.
    if (_journal.Load())
        throw BridgeError("journal_exists", "Use status/resume/cancel, or choose a new journal for a new action");
    auto const capabilities = Require(_adapter.ListCapabilities(request.Session).get());
    bool const supported = std::any_of(capabilities.begin(), capabilities.end(), [&](auto const& item)
    {
        return item.Reference.Name == request.Skill.Name && item.Reference.Version == request.Skill.Version;
    });
    for (auto const& item : capabilities)
        if (item.Reference.Name == request.Skill.Name && item.Reference.Version == request.Skill.Version)
        {
            if (!request.RuntimeEpoch.empty() && request.RuntimeEpoch != item.RuntimeEpoch)
                throw BridgeError("epoch_mismatch", "Capability epoch changed after planning");
            request.RuntimeEpoch = item.RuntimeEpoch;
        }
    if (!supported)
        throw BridgeError("unsupported_capability", "The connected adapter does not expose this capability");
    Require(_adapter.Observe(request.Session).get());
    ActionCheckpoint checkpoint;
    checkpoint.Request = std::move(request);
    checkpoint.RetainControl = retainControl;
    checkpoint.Goal = std::move(goal);
    checkpoint.Receipt.Reference = {checkpoint.Request.ActionId, checkpoint.Request.Session,
        checkpoint.Request.RuntimeEpoch};
    checkpoint.EventCursor = std::move(cursor);
    Persist(checkpoint);
    auto stopBeforeDispatch = [&]
    {
        if (!interrupted || !interrupted())
            return false;
        checkpoint.CancelRequested = true;
        checkpoint.Phase = "terminal";
        checkpoint.Receipt.Status = Protocol::ActionStatus::Cancelled;
        checkpoint.Receipt.Failure = Protocol::Error{"not_dispatched", "Cancelled before action dispatch"};
        Persist(checkpoint);
        Release(checkpoint);
        return true;
    };
    if (stopBeforeDispatch())
        return;
    checkpoint.Phase = "acquiring";
    Persist(checkpoint);
    auto acquired = checkpoint.Request.Control.LeaseId.empty()
        ? _adapter.AcquireControl(checkpoint.Request.Session, 30000).get()
        : _adapter.GetControl(checkpoint.Request.Session).get();
    if (auto const* control = std::get_if<Protocol::ControlState>(&acquired))
        if (!control->Managed || (!checkpoint.Request.Control.LeaseId.empty() &&
            (control->Reference.LeaseId != checkpoint.Request.Control.LeaseId ||
             control->Reference.FenceToken != checkpoint.Request.Control.FenceToken)))
            acquired = Protocol::Error{"control_lost", "Recorded control is no longer owned"};
    if (auto const* error = std::get_if<Protocol::Error>(&acquired))
    {
        // An acquire reply has no client nonce. Never adopt an unrecorded lease after a lost reply.
        if (!Uncertain(error->Code))
        {
            checkpoint.Phase = "terminal";
            checkpoint.Receipt.Status = Protocol::ActionStatus::Failed;
            checkpoint.Receipt.Failure = *error;
            checkpoint.Released = true;
            Persist(checkpoint);
        }
        throw BridgeError(error->Code, error->Message);
    }
    checkpoint.Request.Control = std::get<Protocol::ControlState>(acquired).Reference;
    checkpoint.Phase = "ready";
    Persist(checkpoint);
    if (stopBeforeDispatch())
        return;
    // Persist the send intent BEFORE the network boundary, even if the process dies before POST.
    checkpoint.Phase = "submitted";
    Persist(checkpoint);
    auto submitted = _adapter.Submit(checkpoint.Request).get();
    if (auto const* error = std::get_if<Protocol::Error>(&submitted))
    {
        if (Uncertain(error->Code) || error->Code == "epoch_mismatch")
            Unknown(checkpoint, error->Code);
        else
        {
            checkpoint.Phase = "terminal";
            checkpoint.Receipt.Status = Protocol::ActionStatus::Failed;
            checkpoint.Receipt.Failure = *error;
        }
    }
    else
    {
        checkpoint.Receipt = std::get<Protocol::ActionReceipt>(submitted);
        if (Protocol::IsTerminal(checkpoint.Receipt.Status))
            checkpoint.Phase = "terminal";
    }
    Persist(checkpoint);
}

void ActionExecutor::Persist(ActionCheckpoint& checkpoint)
{
    switch (checkpoint.Receipt.Status)
    {
        case Protocol::ActionStatus::Accepted: checkpoint.Task = TaskStatus::Pending; break;
        case Protocol::ActionStatus::Running: checkpoint.Task = TaskStatus::Running; break;
        case Protocol::ActionStatus::Succeeded: checkpoint.Task = TaskStatus::Succeeded; break;
        case Protocol::ActionStatus::Failed: checkpoint.Task = TaskStatus::Failed; break;
        case Protocol::ActionStatus::Cancelled:
        case Protocol::ActionStatus::Expired: checkpoint.Task = TaskStatus::Cancelled; break;
        case Protocol::ActionStatus::Unknown:
            checkpoint.Task = checkpoint.Phase == "unknown" ? TaskStatus::Paused : TaskStatus::Pending;
            break;
    }
    if (checkpoint.Receipt.Failure && !checkpoint.CancelRequested)
    {
        auto const& code = checkpoint.Receipt.Failure->Code;
        if (code == "no_matching_creature_in_range" || code == "actor_died" ||
            code == "actor_or_control_lost" || code == "control_lost")
            checkpoint.Task = TaskStatus::Paused;
    }
    if (Protocol::IsTerminal(checkpoint.Receipt.Status))
        checkpoint.Phase = "terminal";
    ++checkpoint.Request.Plan.Revision;
    _journal.Save(checkpoint);
}

void ActionExecutor::Release(ActionCheckpoint& checkpoint)
{
    if (checkpoint.Released || checkpoint.RetainControl)
        return;
    auto const control = Require(_adapter.GetControl(checkpoint.Request.Session).get());
    if (control.Managed && control.Reference.LeaseId == checkpoint.Request.Control.LeaseId &&
        control.Reference.FenceToken == checkpoint.Request.Control.FenceToken)
        if (!Require(_adapter.ReleaseControl(checkpoint.Request.Session, checkpoint.Request.Control).get()))
            throw BridgeError("release_pending", "Control release has not been confirmed");
    checkpoint.Released = true;
    Persist(checkpoint);
}

ActionCheckpoint ActionExecutor::Reconcile(bool cancel)
{
    auto loaded = _journal.Load();
    if (!loaded)
        throw BridgeError("journal_missing", "No action in this journal");
    auto checkpoint = *loaded;
    auto const& session = checkpoint.Request.Session;
    if (cancel && !Protocol::IsTerminal(checkpoint.Receipt.Status))
    {
        checkpoint.CancelRequested = true;
        Persist(checkpoint);
    }
    auto const description = Require(_adapter.Describe(session).get());
    if (description.Context.WorldEpoch != session.WorldEpoch)
    {
        if (checkpoint.Phase == "terminal")
        {
            // Historical completion evidence remains valid; a restarted world has no old lease to release.
            checkpoint.Released = true;
            Persist(checkpoint);
            return checkpoint;
        }
        checkpoint.LastObservationJson = Require(_adapter.Observe(description.Context).get()).VisibleStateJson;
        Unknown(checkpoint, "epoch_mismatch");
        Persist(checkpoint);
        return checkpoint;
    }
    if (checkpoint.Phase == "terminal")
    {
        Release(checkpoint);
        return checkpoint;
    }
    checkpoint.LastObservationJson = Require(_adapter.Observe(session).get()).VisibleStateJson;
    if (checkpoint.Phase == "prepared" || checkpoint.Phase == "acquiring" || checkpoint.Phase == "ready")
    {
        if (checkpoint.Phase == "acquiring")
        {
            auto const control = Require(_adapter.GetControl(session).get());
            if (control.Managed)
            {
                Unknown(checkpoint, "acquire_outcome_unknown");
                Persist(checkpoint);
                return checkpoint;
            }
        }
        checkpoint.Phase = "terminal";
        checkpoint.Receipt.Status = Protocol::ActionStatus::Cancelled;
        checkpoint.Receipt.Failure = Protocol::Error{"not_dispatched", "Interrupted before action dispatch"};
        Persist(checkpoint);
        Release(checkpoint);
        return checkpoint;
    }
    auto receipt = _adapter.GetAction(checkpoint.Receipt.Reference).get();
    if (auto const* error = std::get_if<Protocol::Error>(&receipt))
    {
        if (error->Code == "actor_transferring")
            throw BridgeError(error->Code, error->Message);
        Unknown(checkpoint, error->Code);
        Persist(checkpoint);
        throw BridgeError(error->Code, error->Message);
    }
    auto const updated = std::get<Protocol::ActionReceipt>(receipt);
    if (!checkpoint.Request.RuntimeEpoch.empty() && updated.Status != Protocol::ActionStatus::Unknown &&
        updated.CompletedGoals < checkpoint.Receipt.CompletedGoals)
    {
        Unknown(checkpoint, "progress_regressed");
        Persist(checkpoint);
        return checkpoint;
    }
    checkpoint.Receipt = updated;
    if (Protocol::IsTerminal(checkpoint.Receipt.Status))
    {
        checkpoint.Phase = "terminal";
        Persist(checkpoint);
        Release(checkpoint);
        return checkpoint;
    }
    if (checkpoint.Receipt.Status == Protocol::ActionStatus::Unknown)
    {
        Unknown(checkpoint, "action_outcome_unknown");
        Persist(checkpoint);
        return checkpoint;
    }
    auto const control = Require(_adapter.GetControl(session).get());
    if (!control.Managed || control.Reference.LeaseId != checkpoint.Request.Control.LeaseId ||
        control.Reference.FenceToken != checkpoint.Request.Control.FenceToken)
    {
        Unknown(checkpoint, "control_lost");
        Persist(checkpoint);
        return checkpoint;
    }
    if (checkpoint.CancelRequested)
    {
        // Cancel intent survives a crash or lost reply. The bridge cancellation is idempotent.
        Require(_adapter.Cancel(checkpoint.Receipt.Reference, checkpoint.Request.Control, "user_cancel").get());
        checkpoint.Receipt = Require(_adapter.GetAction(checkpoint.Receipt.Reference).get());
        Persist(checkpoint);
        if (Protocol::IsTerminal(checkpoint.Receipt.Status))
        {
            checkpoint.Phase = "terminal";
            Persist(checkpoint);
            Release(checkpoint);
        }
        return checkpoint;
    }
    if (control.RemainingMs < 20000)
        Require(_adapter.RenewControl(session, checkpoint.Request.Control, 30000).get());
    auto events = _adapter.ReadEvents(session, checkpoint.Request.Control, checkpoint.EventCursor).get();
    if (auto const* error = std::get_if<Protocol::Error>(&events))
    {
        if (error->Code != "event_gap")
            throw BridgeError(error->Code, error->Message);
        // Establish a baseline, then reconcile the snapshot and outstanding action before advancing the cursor.
        auto const baseline = Require(_adapter.Describe(session).get());
        if (baseline.Context.WorldEpoch != session.WorldEpoch)
            throw BridgeError("epoch_mismatch", "World changed during event reconciliation");
        checkpoint.LastObservationJson = Require(_adapter.Observe(session).get()).VisibleStateJson;
        checkpoint.Receipt = Require(_adapter.GetAction(checkpoint.Receipt.Reference).get());
        checkpoint.EventCursor = baseline.EventCursor;
    }
    else
        checkpoint.EventCursor = std::get<Protocol::EventBatch>(events).NextCursor;
    checkpoint.Phase = Protocol::IsTerminal(checkpoint.Receipt.Status) ? "terminal" : "submitted";
    if (checkpoint.Receipt.Status == Protocol::ActionStatus::Unknown)
        Unknown(checkpoint, "action_outcome_unknown");
    Persist(checkpoint);
    if (checkpoint.Phase == "terminal")
        Release(checkpoint);
    return checkpoint;
}

int ActionExecutor::Run(std::function<bool()> const& interrupted, std::ostream& output)
{
    auto const started = std::chrono::steady_clock::now();
    auto const initial = _journal.Load();
    if (!initial)
        throw BridgeError("journal_missing", "No action to run");
    // Bound local monitoring as well as the game-side deadline. On expiry request cancellation, never infer failure.
    auto const deadline = started + std::chrono::milliseconds(initial->Request.MaxDurationMs + 10000);
    std::string previous;
    for (;;)
    {
        auto const now = std::chrono::steady_clock::now();
        auto const checkpoint = Reconcile(interrupted() || now >= deadline);
        std::string const status = std::string(Protocol::ToString(checkpoint.Receipt.Status)) +
            " task=" + std::string(ToString(checkpoint.Task)) + " progress=" +
            std::to_string(checkpoint.Receipt.CompletedGoals) + "/" + std::to_string(checkpoint.Receipt.TotalGoals);
        if (status != previous)
        {
            output << "action=" << checkpoint.Request.ActionId << " status=" << status << '\n' << std::flush;
            previous = status;
        }
        if (checkpoint.Phase == "terminal")
            return checkpoint.Receipt.Status == Protocol::ActionStatus::Succeeded ? 0 : 1;
        if (checkpoint.Receipt.Status == Protocol::ActionStatus::Unknown)
        {
            output << "Reconciliation required. Use status or resume with the same journal; no action was replayed.\n";
            return 3;
        }
        if (now > deadline + std::chrono::seconds(10))
            throw BridgeError("cancel_pending", "Cancellation is recorded but not confirmed; resume reconciliation");
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}
}
