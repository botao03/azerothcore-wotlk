// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/Adapters/WowAdapter.h"
#include "AgentPlayer/Adapters/ChatModelProvider.h"
#include "AgentPlayer/Runtime/ActionExecutor.h"
#include "AgentPlayer/Runtime/ManagedSession.h"
#include "AgentPlayer/Runtime/AccountMemory.h"
#include "AgentPlayer/Planning/TaskPlanner.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace
{
using namespace AgentPlayer;
using Json = nlohmann::json;

void Check(bool condition, char const* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

template <typename F> void Throws(F operation)
{
    bool threw = false;
    try
    {
        operation();
    }
    catch (BridgeError const&)
    {
        threw = true;
    }
    Check(threw, "Expected a bridge error");
}

template <typename T> T Value(Protocol::Result<T> result)
{
    if (auto const* error = std::get_if<Protocol::Error>(&result))
        throw std::runtime_error(error->Code);
    return std::get<T>(std::move(result));
}

class MemoryJournal final : public IActionJournal
{
public:
    std::optional<ActionCheckpoint> State;
    std::string FailPhase;
    std::optional<ActionCheckpoint> Load() override { return State; }
    void Save(ActionCheckpoint const& checkpoint) override
    {
        if (!FailPhase.empty() && FailPhase == checkpoint.Phase)
            throw BridgeError("journal_error", "Injected disk failure");
        State = checkpoint;
    }
};

// In-memory JSON-RPC peer, no network, worldserver, database or account required.
class Wire final : public IJsonRpcTransport
{
public:
    std::string Epoch = "world-1";
    std::string Status = "unknown";
    std::string ActionId = "move-1";
    std::string RuntimeEpoch = "runtime-1";
    bool Extended = false;
    std::uint64_t Completed = 0;
    std::uint64_t Goals = 3;
    std::uint64_t SelectedGuid = 123456;
    Json ChatEvents = Json::array();
    Json LastGameplayRequest;
    Json LastChat;
    std::string FailureReason;
    Json FailureEvidence = Json::object();
    float FollowDistance = 0.0f;
    std::uint32_t Money = 0;
    std::vector<std::string> Messages;

    void Chat(std::string text, std::string route = "whisper")
    {
        ChatEvents.push_back({{"epoch", Epoch}, {"sequence", ++Sequence}, {"botGuid", 123},
            {"type", "chat_received"}, {"data", {{"playerGuid", 789}, {"message", text}, {"reply_route", route},
                {"money_copper", Money},
                {"selected_target", {{"guid", SelectedGuid}, {"entry", 1}, {"alive", true}, {"attackable", true}}}}}});
    }

    Json Catalog() const
    {
        Json emote = {{"name", "wow.emote"}, {"available", true}, {"completion", "verified emote state"},
            {"parameters", {{"type", "object"}, {"properties", {{"emote", {{"type", "string"}}},
                {"emote_id", {{"type", "integer"}}}, {"target_guid", {{"type", "integer"}}}}}}}};
        Json attack = {{"name", "wow.attack"}, {"available", true}, {"completion", "verified kill"},
            {"parameters", {{"type", "object"}, {"required", {"target_guid"}},
                {"properties", {{"target_guid", {{"type", "integer"}}}}}}}};
        Json hunt = {{"name", "hunt_creatures"}, {"description", "Kill N creatures"},
            {"parameters", {{"type", "object"}, {"required", {"count"}}, {"properties", {
                {"count", {{"type", "integer"}, {"minimum", 1}, {"maximum", 20}}},
                {"any_hostile", {{"type", "boolean"}, {"enum", {true}}}},
                {"name", {{"type", "string"}, {"minLength", 1}}}}},
                {"anyOf", {{{"required", {"name"}}}, {{"required", {"any_hostile"}}}}}}},
            {"steps", {{{"op", "action"}, {"capability", "wow.attack"}}}}};
        Json spell = {{"name", "wow.cast_spell"}, {"available", true}, {"completion", "verified aura"},
            {"parameters", {{"type", "object"}, {"required", {"spell_id"}},
                {"properties", {{"spell_id", {{"type", "integer"}}}}}}}};
        spell["parameters"]["properties"]["target_guid"] = {{"type", "integer"}};
        Json buff = {{"name", "buff_group"}, {"description", "Buff current group"},
            {"parameters", {{"type", "object"}, {"required", {"spell_id"}},
                {"properties", {{"spell_id", {{"type", "integer"}}}}}}},
            {"steps", {{{"op", "action"}, {"capability", "wow.cast_spell"}}}}};
        return {{"enabled", true}, {"protocol", "synthiq-gameplay/1"}, {"epoch", RuntimeEpoch},
            {"tracked", Json::array({attack, spell, emote})}, {"skills", Json::array({hunt, buff})}};
    }
    std::uint64_t Lease = 0;
    int Submits = 0;
    int Cancels = 0;
    int Releases = 0;
    int Renews = 0;
    int Observations = 0;
    bool LoseSubmit = false;
    bool WorldTimeout = false;
    bool LoseAcquire = false;
    bool LoseCancel = false;
    bool Gap = false;
    bool TransferOnReadEvents = false;
    bool TransferOnSendChat = false;
    bool TransferOnCancel = false;
    bool BadId = false;
    bool BadEvent = false;
    std::uint64_t Sequence = 7;

    std::string Exchange(std::string const& text) override
    {
        Json const request = Json::parse(text);
        auto const& params = request.at("params");
        std::string const method = request.at("method");
        Json result;
        if (method == "agentplayer/session")
            result = {{"protocol", "synthiq-agent/0.1"}, {"game", "wow-3.3.5a"}, {"epoch", Epoch},
                {"latest_sequence", Sequence}, {"capabilities", Json::array({{
                    {"name", "wow.move_to"}, {"completion", "verified arrival"}, {"parameters", Json::object()}}})}};
        else if (method == "agentplayer/capabilities")
            result = Extended ? Catalog() : Json{{"enabled", false}};
        else if (params.at("epoch") != Epoch)
            result = {{"error", "epoch_mismatch"}};
        else if (method == "agentplayer/observe" || method == "agentplayer/control/get")
        {
            ++Observations;
            result = {{"epoch", Epoch}, {"managed", Lease != 0}, {"lease_id", Lease},
                {"ttl_ms", Lease ? 15000 : 0}, {"observation", Evidence()}};
        }
        else if (method == "agentplayer/context")
            result = {{"epoch", Epoch}, {"observation", Evidence()}, {"context", {
                {"get_bot_spells", {{"spells", {{{"spell_id", 1243}, {"is_positive", true}}}}}}}}};
        else if (method == "agentplayer/chat/send")
        {
            if (TransferOnSendChat)
            {
                TransferOnSendChat = false;
                result = {{"error", "actor_transferring"}};
            }
            else
            {
                LastChat = params;
                Messages.push_back(params.at("message"));
                result = {{"ok", true}};
            }
        }
        else if (method == "agentplayer/gameplay")
        {
            auto const& payload = params.at("request");
            if (payload.at("epoch") != RuntimeEpoch)
                result = {{"error", "epoch_mismatch"}};
            else
            {
                std::string const operation = params.at("operation");
                if (operation == "skill" || operation == "submit")
                {
                    LastGameplayRequest = payload;
                    ++Submits;
                    ActionId = payload.at("action_id");
                    Status = "running";
                }
                else if (operation == "cancel")
                {
                    ++Cancels;
                    Status = "cancelled";
                }
                else
                    Check(operation == "get", "Unexpected gameplay operation");
                result = Receipt();
                if (Status != "unknown")
                {
                    result["epoch"] = RuntimeEpoch;
                    result["completed"] = Completed;
                    result["goals"] = Goals;
                    result["step"] = Completed;
                    result["steps"] = Goals * 2;
                }
            }
        }
        else if (method == "agentplayer/control/acquire")
        {
            Check(Lease == 0, "Acquired an already controlled bot");
            Lease = 42;
            if (LoseAcquire)
                throw BridgeError("transport_error", "Lost acquire reply");
            result = {{"epoch", Epoch}, {"lease_id", Lease}, {"ttl_ms", 30000}};
        }
        else if (method == "agentplayer/control/renew")
        {
            ++Renews;
            Check(params.at("lease_id") == Lease, "Renewed wrong lease");
            result = {{"ok", true}, {"ttl_ms", 30000}};
        }
        else if (method == "agentplayer/control/release")
        {
            Check(params.at("lease_id") == Lease, "Released wrong lease");
            ++Releases;
            if (Status == "running" || Status == "accepted")
                Status = "cancelled";
            Lease = 0;
            result = {{"ok", true}};
        }
        else if (method == "agentplayer/action/submit")
        {
            ++Submits;
            if (params.at("target") == "away_from_player")
                ActionId = params.at("action_id");
            else
                Check(params.at("action_id") == "move-1", "Lost action ID mapping");
            Check(params.at("lease_id") == Lease && Lease != 0, "Submit without owned lease");
            Check(params.at("botGuid") == 123 && params.at("playerGuid") == 789, "Wrong binding");
            Status = "running";
            if (LoseSubmit)
                throw BridgeError("transport_error", "Lost submit reply");
            if (WorldTimeout)
                result = {{"error", "world_timeout"}, {"started", true}, {"outcome", "unknown"}};
            else
                result = Receipt();
        }
        else if (method == "agentplayer/action/get")
            result = Receipt();
        else if (method == "agentplayer/action/cancel")
        {
            if (TransferOnCancel)
            {
                TransferOnCancel = false;
                result = {{"error", "actor_transferring"}};
            }
            else
            {
                ++Cancels;
                Status = "cancelled";
                if (LoseCancel)
                    throw BridgeError("transport_error", "Lost cancel reply");
                result = Receipt();
            }
        }
        else if (method == "agentplayer/events")
        {
            if (TransferOnReadEvents)
            {
                TransferOnReadEvents = false;
                result = {{"error", "actor_transferring"}};
            }
            else if (Gap)
            {
                Gap = false;
                result = {{"error", "event_gap"}};
            }
            else
            {
                result = {{"epoch", Epoch}, {"next_sequence", Sequence}, {"events", Json::array()}};
                for (auto const& event : ChatEvents)
                    if (event.at("sequence").get<std::uint64_t>() > params.at("after_sequence").get<std::uint64_t>())
                        result["events"].push_back(event);
                if (BadEvent)
                    result["events"].push_back({{"epoch", Epoch}, {"sequence", Sequence}, {"botGuid", 999},
                        {"type", "state_changed"}, {"data", Json::object()}});
            }
        }
        else
            throw std::runtime_error("Unexpected RPC");
        return Json{{"jsonrpc", "2.0"}, {"id", BadId ? Json(999999) : request.at("id")}, {"result", result}}.dump();
    }

    Json Evidence() const
    {
        return {{"botGuid", 123}, {"map_id", 0}, {"instance_id", 0}, {"x", 10}, {"y", 20}, {"z", 30},
            {"alive", true}, {"in_combat", false}};
    }

    Json Receipt() const
    {
        if (Status == "unknown")
            return {{"status", "unknown"}, {"reconcile_required", true}};
        auto evidence = Status == "failed" ? FailureEvidence : Evidence();
        if (Status == "succeeded" && FollowDistance > 0.0f)
            evidence["follow_distance"] = FollowDistance;
        return {{"epoch", Epoch}, {"action_id", ActionId}, {"botGuid", 123}, {"lease_id", Lease},
            {"status", Status}, {"reason", Status == "succeeded" ? "destination_observed" : FailureReason},
            {"evidence", evidence}};
    }
};

struct Fixture
{
    std::shared_ptr<Wire> Transport = std::make_shared<Wire>();
    WowAdapter Adapter{Transport, 123, 789};
    MemoryJournal Journal;
    ActionExecutor Executor{Adapter, Journal};
    Protocol::SessionContext Session;

    Fixture()
    {
        Session = Value(Adapter.Describe({"", "binding-1", "wow", "realm-1", "123", ""}).get()).Context;
    }

    Protocol::ActionRequest Request() const
    {
        Protocol::ActionRequest request;
        request.ActionId = "move-1";
        request.RequestId = "request-1";
        request.Session = Session;
        request.Skill = {"wow.move_to", "1"};
        request.ArgumentsJson = R"({"target":{"map_id":0,"instance_id":0,"x":10,"y":20,"z":30}})";
        request.MaxDurationMs = 30000;
        return request;
    }

    void Begin() { Executor.Begin(Request(), "0"); }
};

void Arrival()
{
    Fixture f;
    f.Begin();
    Check(f.Journal.State->Receipt.Status == Protocol::ActionStatus::Running, "Dispatch was called completion");
    f.Executor.Reconcile();
    Check(f.Transport->Renews == 1, "Lease not renewed");
    f.Transport->Status = "succeeded";
    auto const result = f.Executor.Reconcile();
    Check(result.Phase == "terminal" && result.Released, "Arrival did not release control");
    Check(!result.Receipt.Failure && !result.Receipt.EvidenceJson.empty(), "Invalid success evidence");
    Check(f.Transport->Submits == 1 && f.Transport->Releases == 1, "Repeated movement or missed release");
    f.Executor.Reconcile();
    Check(f.Transport->Releases == 1, "Released twice");
}

void LostSubmit(bool worldTimeout)
{
    Fixture f;
    f.Transport->LoseSubmit = !worldTimeout;
    f.Transport->WorldTimeout = worldTimeout;
    f.Begin();
    Check(f.Journal.State->Receipt.Status == Protocol::ActionStatus::Unknown, "Timeout was classified as failure");
    ActionExecutor restarted(f.Adapter, f.Journal);
    auto const result = restarted.Reconcile();
    Check(result.Receipt.Status == Protocol::ActionStatus::Running, "Did not recover original receipt");
    Check(f.Transport->Submits == 1, "Replayed indeterminate submit");
}

void CancelAfterLostReply()
{
    Fixture f;
    f.Begin();
    f.Transport->LoseCancel = true;
    Throws([&] { f.Executor.Reconcile(true); });
    Check(f.Journal.State->CancelRequested, "Lost cancellation intent");
    ActionExecutor restarted(f.Adapter, f.Journal);
    auto const result = restarted.Reconcile();
    Check(result.Receipt.Status == Protocol::ActionStatus::Cancelled && result.Released, "Cancel not confirmed");
    Check(f.Transport->Cancels == 1 && f.Transport->Submits == 1, "Replayed action after cancel");
}

void EpochChange()
{
    Fixture f;
    f.Begin();
    f.Transport->Epoch = "world-2";
    f.Transport->Lease = 0;
    auto const result = f.Executor.Reconcile();
    Check(result.Receipt.Status == Protocol::ActionStatus::Unknown, "Restart inferred completion");
    Check(!result.LastObservationJson.empty() && f.Transport->Submits == 1, "Restart did not observe or replayed");
}

void EventGap()
{
    Fixture f;
    f.Begin();
    f.Transport->Gap = true;
    f.Transport->Sequence = 5000;
    int const before = f.Transport->Observations;
    auto const result = f.Executor.Reconcile();
    Check(result.EventCursor == "5000" && f.Transport->Observations >= before + 3,
        "Event gap advanced without snapshot/control reconciliation");
    Check(f.Transport->Submits == 1, "Event gap replayed action");
}

void UnknownAndTakeover()
{
    Fixture f;
    f.Begin();
    f.Transport->Status = "unknown";
    auto const unknown = f.Executor.Reconcile();
    Check(unknown.Receipt.Status == Protocol::ActionStatus::Unknown && f.Transport->Renews == 0,
        "Unknown action advanced or renewed control");
    f.Transport->Status = "cancelled";
    f.Transport->Lease = 100; // A different controller now owns it.
    auto const cancelled = f.Executor.Reconcile();
    Check(cancelled.Released && f.Transport->Releases == 0 && f.Transport->Submits == 1,
        "Touched replacement controller or replayed work");
}

void LostAcquire()
{
    Fixture f;
    f.Transport->LoseAcquire = true;
    Throws([&] { f.Begin(); });
    Check(f.Journal.State->Phase == "acquiring", "Acquire intent not saved");
    f.Executor.Reconcile();
    Check(f.Transport->Submits == 0 && f.Transport->Renews == 0 && f.Transport->Releases == 0,
        "Adopted an unrecorded lease");
}

void PreSendDurability()
{
    Fixture f;
    f.Journal.FailPhase = "submitted";
    Throws([&] { f.Begin(); });
    Check(f.Transport->Submits == 0 && f.Journal.State->Phase == "ready", "Sent before durable send intent");
    f.Journal.FailPhase.clear();
    auto const result = f.Executor.Reconcile();
    Check(result.Receipt.Status == Protocol::ActionStatus::Cancelled && result.Released,
        "Pre-send crash did not release recorded lease");
}

void InterruptedBeforeDispatch()
{
    Fixture f;
    // First check is before acquiring, second is after the reply was saved.
    unsigned checks = 0;
    f.Executor.Begin(f.Request(), "0", [&] { return ++checks == 2; });
    Check(f.Transport->Submits == 0 && f.Transport->Releases == 1 && f.Journal.State->CancelRequested,
        "An interrupt during acquire still dispatched movement");
}

void RefuseLocalReplay()
{
    Fixture f;
    f.Begin();
    Throws([&] { f.Begin(); });
    Check(f.Transport->Submits == 1, "An existing journal permitted a second submit");
}

void EnvelopeAndEventValidation()
{
    Fixture f;
    f.Transport->BadId = true;
    auto const invalid = f.Adapter.Observe(f.Session).get();
    Check(std::holds_alternative<Protocol::Error>(invalid), "Accepted foreign JSON-RPC response");
    f.Transport->BadId = false;
    f.Begin();
    f.Transport->BadEvent = true;
    Throws([&] { f.Executor.Reconcile(); });
    Check(f.Journal.State->EventCursor == "0", "Committed invalid event cursor");
}

class TextMemory final : public ITextJournal
{
public:
    std::optional<std::string> Text;
    std::optional<std::string> Load() override { return Text; }
    void Save(std::string const& text) override { Text = text; }
};

class ModelWire final : public IJsonRpcTransport
{
public:
    Json Request;
    Json Response = {{"choices", Json::array({{{"finish_reason", "tool_calls"}, {"message", {
        {"tool_calls", Json::array({{{"function", {{"name", "propose_task"},
            {"arguments", R"({"kind":"chat","capability":"","arguments":{},"reply":"hello"})"}}}}})}}}}})},
        {"usage", {{"prompt_tokens", 100}, {"completion_tokens", 50},
            {"completion_tokens_details", {{"reasoning_tokens", 30}}}}}};

    std::string Exchange(std::string const& text) override
    {
        Request = Json::parse(text);
        return Response.dump();
    }
};

void ModelThinkingPolicy()
{
    auto wire = std::make_shared<ModelWire>();
    auto const prompt = TaskPlanner::Prompt("hello", "{}", {});
    ChatModelProvider fast(wire, "qwen3.8-flash", false);
    auto response = Value(fast.Complete(prompt).get());
    Check(wire->Request.at("enable_thinking") == false, "Fast task inference left provider thinking enabled");
    Check(wire->Request.at("tool_choice").at("function").at("name") == "propose_task",
        "Thinking policy changed the required structured action contract");
    Check(response.InputTokens == 100 && response.OutputTokens == 50 && response.ReasoningTokens == 30,
        "Provider reasoning usage was lost from latency diagnostics");
    Check(!TaskPlanner::Validate(response.Content, {}, {}, "chat-1").Action,
        "Structured chat reply was turned into an action");
    ChatModelProvider compatible(wire, "other-model");
    Value(compatible.Complete(prompt).get());
    Check(!wire->Request.contains("enable_thinking"), "Provider default sent a nonstandard thinking parameter");
    wire->Response["usage"]["completion_tokens_details"] = nullptr;
    response = Value(compatible.Complete(prompt).get());
    Check(response.ReasoningTokens == 0, "Optional reasoning usage made a compatible response fail");
    wire->Response["choices"][0]["finish_reason"] = "length";
    auto const truncated = fast.Complete(prompt).get();
    Check(std::holds_alternative<Protocol::Error>(truncated) &&
        std::get<Protocol::Error>(truncated).Code == "invalid_plan", "Truncated output bypassed task validation");
}

class PlannerModel final : public IModelProvider
{
public:
    std::string Proposal = R"({"kind":"action","capability":"wow.skill.hunt_creatures",
        "arguments":{"count":3,"name":"狼"},"timeout_ms":180000})";
    bool Deferred = false;
    unsigned Calls = 0;
    std::promise<Protocol::Result<ModelResponse>> Pending;
    ModelRequest LastRequest;
    std::future<Protocol::Result<ModelResponse>> Complete(ModelRequest request) override
    {
        ++Calls;
        LastRequest = std::move(request);
        if (Deferred)
            return Pending.get_future();
        std::promise<Protocol::Result<ModelResponse>> ready;
        ready.set_value(ModelResponse{Proposal, 100, 50, 30, 125});
        return ready.get_future();
    }
};

void ManagedPlanRejectionDiagnostics()
{
    Fixture f;
    f.Transport->Extended = true;
    TextMemory journal;
    PlannerModel model;
    std::string const valid = model.Proposal;
    model.Proposal = R"({"kind":"action","capability":"wow.skill.hunt_creatures",
        "arguments":{"count":"three","name":"wolf"}})";
    ManagedSession managed(f.Adapter, model, journal, {"wow.skill.hunt_creatures"});
    managed.Start(f.Session);
    f.Transport->Chat("kill three wolves");
    managed.Poll();
    managed.Poll();
    managed.Poll(); // The one format-only correction also failed; no action was submitted.
    auto saved = Json::parse(*journal.Text);
    Check(f.Transport->Submits == 0 && saved.at("task").is_null(), "Invalid proposal reached the game");
    Check(model.Calls == 2, "Malformed model output was not limited to one correction");
    Check(saved.at("last_model_metrics").at("duration_ms") == 125 &&
        saved.at("last_model_metrics").at("reasoning_tokens") == 30 &&
        saved.at("last_model_metrics").at("repaired") == true, "Plan repair lost model latency diagnostics");
    Check(saved.at("last_error") == "invalid_plan" &&
        saved.at("last_error_detail") == "Task argument type mismatch" &&
        saved.at("last_model_proposal") == model.Proposal, "Rejected proposal lost local diagnostics");
    model.Proposal = valid;
    f.Transport->Chat("kill three wolves");
    managed.Poll();
    managed.Poll();
    saved = Json::parse(*journal.Text);
    Check(f.Transport->Submits == 1 && saved.at("last_error").get<std::string>().empty() &&
        saved.at("last_model_proposal").get<std::string>().empty(), "Successful plan retained stale diagnostics");
}

void ManagedHuntAndRecovery()
{
    Fixture f;
    f.Transport->Extended = true;
    TextMemory journal;
    PlannerModel model;
    std::vector<std::string> allowed{"wow.attack", "wow.skill.hunt_creatures"};
    {
        ManagedSession managed(f.Adapter, model, journal, allowed);
        managed.Start(f.Session);
        f.Transport->Chat("在附近杀死3只狼", "raid/123");
        managed.Poll(); // Persist inbox and start planning.
        managed.Poll(); // Submit one persistent skill.
        Check(f.Transport->Submits == 1, "Managed task was not dispatched");
        f.Transport->Completed = 1;
        managed.Poll();
        auto saved = Json::parse(*journal.Text);
        Check(saved.at("task").at("completed") == 1 && saved.at("task").at("task") == "running",
            "Real skill progress was not checkpointed");
        Check(model.LastRequest.MessagesJson.find("message_selection") != std::string::npos,
            "Selected target snapshot missing from planner context");
    }
    {
        ManagedSession restarted(f.Adapter, model, journal, allowed);
        f.Transport->TransferOnReadEvents = true;
        restarted.Start(f.Session);
        Check(Json::parse(*journal.Text).at("task").at("completed") == 1,
            "Restoring during a transfer lost saved progress");
        f.Transport->Completed = 2;
        restarted.Poll();
        f.Transport->Completed = 3;
        f.Transport->Status = "succeeded";
        restarted.Poll();
        auto saved = Json::parse(*journal.Text);
        Check(saved.at("task").at("task") == "succeeded" && saved.at("task").at("completed") == 3,
            "Task did not finish on verified 3/3");
        Check(f.Transport->LastChat.at("reply_route") == "raid/123", "Restart lost the hunt reply channel");
        Check(f.Transport->Submits == 1 && model.Calls == 1, "Restart replayed task or model decision");
        restarted.Stop();
        Check(f.Transport->Releases == 1, "Managed stop did not release lease");
    }
}

void StopFencesModel()
{
    Fixture f;
    f.Transport->Extended = true;
    TextMemory journal;
    PlannerModel model;
    model.Deferred = true;
    ManagedSession managed(f.Adapter, model, journal, {"wow.skill.hunt_creatures"});
    managed.Start(f.Session);
    f.Transport->Chat("杀3只狼");
    managed.Poll();
    f.Transport->Chat("停止");
    managed.Poll();
    model.Pending.set_value(ModelResponse{model.Proposal, 0, 0});
    managed.Poll();
    Check(f.Transport->Submits == 0, "A late model result dispatched after stop");
    managed.Stop();
}

void ManagedTakeoverAndGap()
{
    Fixture f;
    f.Transport->Extended = true;
    TextMemory journal;
    PlannerModel model;
    ManagedSession managed(f.Adapter, model, journal, {"wow.skill.hunt_creatures"});
    managed.Start(f.Session);
    f.Transport->Chat("杀3只狼");
    managed.Poll();
    managed.Poll();
    f.Transport->Gap = true;
    managed.Poll();
    Check(f.Transport->Cancels == 1, "Missing chat events did not cancel old task");
    f.Transport->Lease = 99;
    Throws([&] { managed.Poll(); });
    Check(f.Transport->Submits == 1 && f.Transport->Releases == 0, "Takeover resumed or released foreign control");
}

void PlanValidation()
{
    Fixture f;
    f.Transport->Extended = true;
    auto const capabilities = Value(f.Adapter.ListCapabilities(f.Session).get());
    auto const valid = TaskPlanner::Validate(R"({"kind":"action","capability":"wow.skill.hunt_creatures",
        "arguments":{"count":3,"name":"狼"}})", f.Session, capabilities, "test-plan");
    Check(valid.Action && valid.Action->RuntimeEpoch == "runtime-1", "Skill lost its runtime epoch");
    for (auto const* proposal : {
        R"({"kind":"action","capability":"wow.skill.hunt_creatures","arguments":{"count":0,"name":"狼"}})",
        R"({"kind":"action","capability":"wow.skill.hunt_creatures","arguments":{"count":3}})",
        R"({"kind":"action","capability":"wow.skill.hunt_creatures","arguments":{"count":3,"name":"狼","lease_id":99}})",
        R"({"kind":"action","capability":"arbitrary_admin_command","arguments":{}})"})
        Throws([&] { TaskPlanner::Validate(proposal, f.Session, capabilities, "invalid-plan"); });
}

void AttackCannotBecomeTargetOnlyEmote()
{
    Fixture f;
    f.Transport->Extended = true;
    f.Transport->Goals = 1;
    f.Transport->SelectedGuid = 17379390980897120765ULL;
    auto const capabilities = Value(f.Adapter.ListCapabilities(f.Session).get());
    for (auto const* arguments : {R"({"target_guid":123456})", R"({"emote":""})", R"({"emote_id":0})"})
        Throws([&]
        {
            TaskPlanner::Validate(Json{{"kind", "action"}, {"capability", "wow.emote"},
                {"arguments", Json::parse(arguments)}}.dump(), f.Session, capabilities, "invalid-emote");
        });
    Check(TaskPlanner::Validate(R"({"kind":"action","capability":"wow.emote","arguments":{"emote_id":10}})",
        f.Session, capabilities, "numeric-emote").Action.has_value(), "Valid numeric emotes were disabled");
    TextMemory journal;
    PlannerModel model;
    Json const arguments = {{"target_guid", f.Transport->SelectedGuid}};
    model.Proposal = Json{{"kind", "action"}, {"capability", "wow.emote"}, {"arguments", arguments}}.dump();
    ManagedSession managed(f.Adapter, model, journal, {"wow.attack", "wow.emote"});
    managed.Start(f.Session);
    f.Transport->Chat("攻击我的目标");
    managed.Poll();
    model.Proposal = Json{{"kind", "action"}, {"capability", "wow.attack"}, {"arguments", arguments}}.dump();
    managed.Poll();
    Check(model.Calls == 2 && f.Transport->Submits == 0, "A target-only emote was executed instead of repaired");
    managed.Poll();
    Check(f.Transport->Submits == 1 && f.Transport->LastGameplayRequest.at("capability") == "wow.attack" &&
        f.Transport->LastGameplayRequest.at("params").at("target_guid") == f.Transport->SelectedGuid,
        "The corrected attack lost its capability or exact selected GUID");
    managed.Stop();
}

void GenericHuntWithoutSelection()
{
    Fixture f;
    f.Transport->Extended = true;
    f.Transport->SelectedGuid = 0;
    TextMemory journal;
    PlannerModel model;
    model.Proposal = R"({"kind":"action","capability":"wow.skill.hunt_creatures",
        "arguments":{"count":3,"any_hostile":true}})";
    ManagedSession managed(f.Adapter, model, journal, {"wow.attack", "wow.skill.hunt_creatures"});
    managed.Start(f.Session);
    f.Transport->Chat("击杀3个小怪");
    managed.Poll();
    managed.Poll();
    auto const& request = f.Transport->LastGameplayRequest;
    Check(f.Transport->Submits == 1 && request.at("skill") == "hunt_creatures" &&
        request.at("args").at("count") == 3 && request.at("args").at("any_hostile") == true &&
        !request.at("args").contains("name"), "Generic mobs were treated as a creature name or one attack");
    f.Transport->Completed = 1;
    managed.Poll();
    Check(Json::parse(*journal.Text).at("task").at("task") == "running",
        "One kill prematurely completed the three-mob goal");
    f.Transport->Completed = 3;
    f.Transport->Status = "succeeded";
    managed.Poll();
    auto const task = Json::parse(*journal.Text).at("task");
    Check(task.at("task") == "succeeded" && task.at("completed") == 3 && f.Transport->Submits == 1,
        "The generic hunt lost verified progress or was submitted again");
    managed.Stop();

    auto capabilities = Value(f.Adapter.ListCapabilities(f.Session).get());
    for (auto const* arguments : {R"({"count":3})", R"({"count":3,"any_hostile":false})",
        R"({"count":3,"any_hostile":"true"})", R"({"count":21,"any_hostile":true})"})
        Throws([&]
        {
            TaskPlanner::Validate(Json{{"kind", "action"}, {"capability", "wow.skill.hunt_creatures"},
                {"arguments", Json::parse(arguments)}}.dump(), f.Session, capabilities, "invalid-hunt");
        });
    for (auto& capability : capabilities)
        if (capability.Reference.Name == "wow.skill.hunt_creatures")
        {
            Json schema = Json::parse(capability.InputSchemaJson);
            schema["properties"].erase("any_hostile");
            schema["anyOf"] = Json::array({{{"required", {"name"}}}});
            capability.InputSchemaJson = schema.dump();
        }
    Throws([&] { TaskPlanner::Validate(model.Proposal, f.Session, capabilities, "old-runtime"); });
}

void ManagedBuff()
{
    Fixture f;
    f.Transport->Extended = true;
    f.Transport->Goals = 2;
    TextMemory journal;
    PlannerModel model;
    model.Proposal = R"({"kind":"action","capability":"wow.skill.buff_group","arguments":{"spell_id":1243}})";
    ManagedSession managed(f.Adapter, model, journal, {"wow.skill.buff_group"});
    managed.Start(f.Session);
    f.Transport->Chat("给队友补Buff");
    managed.Poll();
    managed.Poll();
    Check(f.Transport->Submits == 1, "Buff skill was not selected using the observed spell book");
    f.Transport->Completed = 2;
    f.Transport->Status = "succeeded";
    managed.Poll();
    Check(Json::parse(*journal.Text).at("task").at("task") == "succeeded", "Buff progress did not complete");
    managed.Stop();
}

void ObservedArgumentConstraints()
{
    Fixture f;
    f.Transport->Extended = true;
    auto const discovered = Value(f.Adapter.ListCapabilities(f.Session).get());
    Json const context = {{"message_selection", {{"guid", 123456}}}, {"context", {
        {"get_bot_spells", {{"spells", {{{"spell_id", 1243}}}}}}}}};
    auto const capabilities = TaskPlanner::Constrain(discovered, Json::parse(context.dump()).dump());
    // Parse via the actual wire representation so positive numeric facts have the same types as production.
    Throws([&]
    {
        TaskPlanner::Validate(R"({"kind":"action","capability":"wow.attack","arguments":{"target_guid":999}})",
            f.Session, capabilities, "wrong-target");
    });
    Throws([&]
    {
        TaskPlanner::Validate(R"({"kind":"action","capability":"wow.skill.buff_group","arguments":{"spell_id":999}})",
            f.Session, capabilities, "unknown-spell");
    });
    auto const withoutTarget = TaskPlanner::Constrain(discovered, R"({"message_selection":null})");
    Check(std::none_of(withoutTarget.begin(), withoutTarget.end(), [](auto const& item)
    {
        return item.Reference.Name == "wow.attack";
    }), "A missing message selection still advertised a selected-target attack");
}

void CompanionCommands()
{
    Fixture f;
    f.Transport->Extended = true;
    auto const catalog = Value(f.Adapter.ListCapabilities(f.Session).get());
    Json context = Json::parse(Value(f.Adapter.ReadContext(f.Session).get()).VisibleStateJson);
    context["message_selection"] = {{"guid", 17379390980897112477ULL}, {"attackable", true}};
    context["context"]["get_bot_spells"]["spells"] = Json::array({
        {{"spell_id", 1243}, {"name", "Power Word: Fortitude"}, {"localized_name", "真言术：韧"},
            {"positive", true}, {"needs_unit", true}},
        {{"spell_id", 133}, {"name", "Fireball"}, {"positive", false}, {"needs_unit", true}},
        {{"spell_id", 20549}, {"name", "War Stomp"}, {"positive", false}, {"needs_unit", false}}
    });
    std::string const snapshot = context.dump();
    auto direct = [&](std::string const& message)
    {
        auto const offered = TaskPlanner::Constrain(catalog, snapshot, message);
        return TaskPlanner::Direct(message, snapshot, f.Session, offered, "test");
    };
    auto cast = direct("给我加真言术：韧");
    Check(cast && cast->Action && cast->Action->Skill.Name == "wow.cast_spell" &&
        Json::parse(cast->Action->ArgumentsJson) == Json{{"spell_id", 1243}, {"target_guid", 789}},
        "Single-target buff was not bound to the speaker");
    cast = direct("cast Fireball");
    Check(cast && cast->Action &&
        Json::parse(cast->Action->ArgumentsJson).at("target_guid") == context.at("message_selection").at("guid"),
        "Offensive ability lost the selected unit");
    cast = direct("cast War Stomp");
    Check(cast && cast->Action && Json::parse(cast->Action->ArgumentsJson) == Json{{"spell_id", 20549}},
        "A self-centred racial ability acquired an external target");
    auto offered = TaskPlanner::Constrain(catalog, snapshot, "给我加回春");
    Throws([&] { TaskPlanner::Validate(R"({"kind":"action","capability":"wow.skill.buff_group",
        "arguments":{"spell_id":1243}})", f.Session, offered, "wrong-scope"); });
    Throws([&] { TaskPlanner::Validate(R"({"kind":"action","capability":"wow.cast_spell",
        "arguments":{"spell_id":1243,"target_guid":123}})", f.Session, offered, "wrong-target"); });
    for (auto const& [command, name] : std::vector<std::pair<std::string, std::string>>{
        {"跟我决斗", "wow.duel_request"}, {"恢复人形态", "wow.leave_form"}, {"查看背包", "wow.inventory"}})
    {
        auto const denied = direct(command);
        Check(denied && !denied->Action && !denied->Reply.empty(),
            "Unavailable companion command could fall back to an unrelated buff");
        Protocol::Capability cap;
        cap.Reference = {name, "1"};
        cap.InputSchemaJson = name == "wow.duel_request" ?
            R"({"type":"object","properties":{"target_guid":{"type":"integer"},"wait_result":{"type":"boolean"}},
                "required":["target_guid"]})" : R"({"type":"object","properties":{}})";
        auto const granted = TaskPlanner::Direct(command, snapshot, f.Session, {cap}, "test");
        Check(granted && granted->Action && granted->Action->Skill.Name == name,
            "An available companion command did not reach its actual capability");
        if (name == "wow.duel_request")
            Check(Json::parse(granted->Action->ArgumentsJson) == Json{{"target_guid", 789}, {"wait_result", false}},
                "Duel should invite the speaker even when a creature is selected");
    }
}

void CompanionChatFeedback()
{
    Fixture f;
    TextMemory journal;
    PlannerModel model;
    ManagedSession managed(f.Adapter, model, journal, {"wow.move_to"});
    managed.Start(f.Session);
    f.Transport->Chat("离我远点", "party/123/0");
    f.Transport->Chat("再远点！", "raid/123");
    managed.Poll();
    Check(f.Transport->Submits == 1, "Overlapping retreat commands were dispatched together");
    f.Transport->Money = 123405;
    f.Transport->Chat("你身上有多少金币？", "say/0/0");
    managed.Poll();
    Check(f.Transport->Messages.back() == "我身上带着12金34银5铜。" && !f.Transport->LastChat.contains("gm_status") &&
        f.Transport->LastChat.at("reply_route") == "say/0/0",
        "Nearby wallet inquiry during movement lost its balance or originating channel");
    f.Transport->Status = "succeeded";
    f.Transport->FollowDistance = 12.0f;
    managed.Poll();
    Check(f.Transport->Submits == 2 && f.Transport->LastChat.at("gm_status") == "任务已完成" &&
        f.Transport->LastChat.at("reply_route") == "party/123/0" &&
        f.Transport->Messages.back() == "好，我跟着你，咱们就隔这么远。",
        "Second retreat or the separation of companion and GM feedback was lost");
    f.Transport->Money = 0;
    f.Transport->Chat("你有多少钱");
    managed.Poll();
    Check(f.Transport->Messages.back() == "我的钱袋是空的，连一枚铜币都没有。",
        "A zero balance was replaced with a stale reply");
    f.Transport->Chat("再远点");
    f.Transport->Chat("停止");
    managed.Poll();
    managed.Poll();
    Check(f.Transport->Cancels == 1 && f.Transport->Submits == 2 && model.Calls == 0,
        "Stopping a retreat replayed a queued follow-up or called the model");
    Check(!TaskPlanner::IsRetreatRequest("不要离我远点") &&
        !TaskPlanner::WalletReply("给我多少金币", 123) && !TaskPlanner::WalletReply("我身上有多少金币", 123),
        "Negation or a question about another character was treated as a direct command");
    managed.Stop();
}

void ManagedChatSurvivesMapTransfer()
{
    Fixture f;
    TextMemory journal;
    PlannerModel model;
    ManagedSession managed(f.Adapter, model, journal, {});
    managed.Start(f.Session);
    f.Transport->TransferOnReadEvents = true;
    f.Transport->TransferOnSendChat = true;
    f.Transport->Chat("你有多少钱", "party/123/0");
    unsigned polls = 0;
    std::ostringstream log;
    Check(managed.Run([&] { return polls++ == 3; }, log) == 0, "Map transfer ended the managed session");
    Check(log.str().find("actor_transferring") != std::string::npos && f.Transport->Renews > 0 &&
        f.Transport->Releases == 1 && f.Transport->Messages.size() == 1 &&
        f.Transport->LastChat.at("reply_route") == "party/123/0",
        "The managed session lost its lease or party reply during map transfer");
}

void StopDuringMapTransfer()
{
    Fixture f;
    TextMemory journal;
    PlannerModel model;
    ManagedSession managed(f.Adapter, model, journal, {"wow.move_to"});
    managed.Start(f.Session);
    f.Transport->Chat("离我远点", "party/123/0");
    managed.Poll();
    Check(f.Transport->Submits == 1, "Retreat did not start before transfer");
    f.Transport->TransferOnCancel = true;
    managed.Stop();
    auto const saved = Json::parse(*journal.Text);
    Check(f.Transport->Releases == 1 && saved.at("phase") == "stopped" &&
        saved.at("task").at("task") == "cancelled", "Stopping during transfer lost the final receipt");
}

void GameplayRefusalFeedback()
{
    Fixture f;
    f.Transport->Extended = true;
    f.Transport->Status = "failed";
    Protocol::ActionRef ref{f.Transport->ActionId, f.Session, f.Transport->RuntimeEpoch};
    f.Transport->FailureReason = "target_too_high_level";
    f.Transport->FailureEvidence = {{"bot_level", 10}, {"target_level", 50}};
    auto receipt = Value(f.Adapter.GetAction(ref).get());
    Check(receipt.Failure && receipt.Failure->Message.find("50级，我才10级") != std::string::npos,
        "Level refusal omitted the observed levels");
    f.Transport->FailureReason = "SPELL_FAILED_TARGET_AURASTATE";
    f.Transport->FailureEvidence = {{"target_is_player", true}, {"spell_name", "保护之手"}};
    receipt = Value(f.Adapter.GetAction(ref).get());
    Check(receipt.Failure && receipt.Failure->Message.find("你现在的状态接不了「保护之手」") != std::string::npos,
        "A blocked buff lost its actual target or spell name");
}

void LeaseLostReadback()
{
    Fixture f;
    f.Transport->Extended = true;
    auto const capabilities = Value(f.Adapter.ListCapabilities(f.Session).get());
    auto const proposal = TaskPlanner::Validate(R"({"kind":"action","capability":"wow.skill.hunt_creatures",
        "arguments":{"count":3,"name":"狼"}})", f.Session, capabilities, "hunt-after-expiry");
    f.Executor.Begin(*proposal.Action, "0");
    f.Transport->Completed = 1;
    f.Transport->Status = "cancelled";
    f.Transport->Lease = 0;
    auto const result = f.Executor.Reconcile();
    Check(result.Receipt.Status == Protocol::ActionStatus::Cancelled && result.Receipt.CompletedGoals == 1 &&
        result.Released && f.Transport->Submits == 1, "Lease expiry prevented original skill readback");
}

void FileDurability()
{
    auto const directory = std::filesystem::temp_directory_path() /
        ("agentplayer-offline-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto const path = directory / "action.json";
    try
    {
        Fixture f;
        f.Begin();
        {
            auto journal = OpenActionJournal(path);
            journal->Save(*f.Journal.State);
            Throws([&] { OpenActionJournal(path); });
        }
        {
            auto journal = OpenActionJournal(path);
            auto const saved = journal->Load();
            Check(saved && saved->Request.ActionId == "move-1" && saved->Request.Control.LeaseId == "42" &&
                saved->Request.Session == f.Session && saved->Request.ArgumentsJson == f.Request().ArgumentsJson,
                "Journal did not round-trip action and control identity");
            ActionExecutor restarted(f.Adapter, *journal);
            f.Transport->Status = "succeeded";
            Check(restarted.Reconcile().Released, "File recovery failed");
        }
        std::filesystem::remove_all(directory);
    }
    catch (...)
    {
        std::filesystem::remove_all(directory);
        throw;
    }
}
}

namespace
{
void AccountMemoryPersistence()
{
    auto const directory = std::filesystem::temp_directory_path() /
        ("agentplayer-memory-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto const path = directory / "memory.sqlite3";
    try
    {
        {
            auto memory = OpenAccountMemory(path, "wow:1:7", "character-1", "bot-1");
            memory->Remember("first", "user", "我喜欢冰法");
            memory->Remember("first", "user", "duplicate must not overwrite a recorded interaction");
            for (unsigned i = 0; i < 40; ++i)
                memory->Remember("later-" + std::to_string(i), "assistant", "其他聊天");
            auto other = OpenAccountMemory(path, "wow:1:8", "another-player", "bot-1");
            other->Remember("private", "user", "another account's secret");
        }
        {
            auto memory = OpenAccountMemory(path, "wow:1:7", "character-2", "bot-2");
            auto const recalled = memory->Recall("记得我喜欢的冰法吗");
            Check(recalled.find("我喜欢冰法") != std::string::npos,
                "Relevant old memory was lost after changing characters and bots");
            Check(recalled.find("another account") == std::string::npos &&
                recalled.find("duplicate") == std::string::npos,
                "Account memory leaked or an event replay overwrote history");
            auto otherRealm = OpenAccountMemory(path, "wow:2:7", "character-2", "bot-2");
            Check(Json::parse(otherRealm->Recall("冰法")).empty(), "Memory crossed a realm boundary");
        }
        std::filesystem::remove_all(directory);
    }
    catch (...)
    {
        std::filesystem::remove_all(directory);
        throw;
    }
}

void ConversationalReply()
{
    auto const proposal = TaskPlanner::Validate(Json{{"kind", "chat"}, {"reply", "记得，你喜欢冰法。"}}.dump(),
        {}, {}, "chat-1");
    Check(!proposal.Action && proposal.Reply == "记得，你喜欢冰法。", "Ordinary chat was replaced with a task hint");
    auto const prompt = TaskPlanner::Prompt("你好", "{}", {});
    auto const schema = Json::parse(prompt.OutputSchemaJson);
    Check(schema.at("properties").at("kind").at("enum").size() == 2,
        "A conversation without game capabilities must not offer actions");
}

void ExplicitActionContractAndRepair()
{
    for (bool attack : {false, true})
    {
        Fixture f;
        f.Transport->Extended = true;
        f.Transport->Goals = 1;
        f.Transport->SelectedGuid = 17379390980897120765ULL;
        TextMemory journal;
        PlannerModel model;
        std::string const capability = attack ? "wow.attack" : "wow.emote";
        Json const args = attack ? Json{{"target_guid", f.Transport->SelectedGuid}} : Json{{"emote", "dance"}};
        model.Proposal = Json{{"kind", "action"}, {"arguments", args}, {"reply", "好嘞"}}.dump();
        ManagedSession managed(f.Adapter, model, journal, {"wow.emote", "wow.attack"});
        managed.Start(f.Session);
        f.Transport->Chat(attack ? "攻击这个目标" : "跳舞");
        managed.Poll();
        auto const first = model.LastRequest;
        Json const schema = Json::parse(first.OutputSchemaJson);
        for (auto const* field : {"kind", "capability", "arguments", "reply"})
            Check(std::find(schema.at("required").begin(), schema.at("required").end(), field) !=
                schema.at("required").end(), "The planner still permits incomplete outer tool arguments");
        model.Proposal = Json{{"kind", "action"}, {"capability", capability},
            {"arguments", args}, {"reply", ""}}.dump();
        managed.Poll();
        Check(model.Calls == 2 && f.Transport->Submits == 0,
            "A missing capability was not repaired before dispatch");
        Check(model.LastRequest.OutputSchemaJson == first.OutputSchemaJson &&
            model.LastRequest.MessagesJson.find("Action proposal requires an explicit capability name") !=
                std::string::npos, "Repair changed the capability boundary or omitted the rejection reason");
        managed.Poll();
        auto const saved = Json::parse(*journal.Text);
        Check(f.Transport->Submits == 1 && saved.at("task").at("capability") == capability,
            "The corrected dance or attack was not submitted exactly once");
        if (attack)
            Check(Json::parse(saved.at("task").at("arguments").get<std::string>()).at("target_guid") ==
                f.Transport->SelectedGuid, "Attack repair lost the exact 64-bit selected target");
        managed.Stop();
    }
}

void InvalidRepairCannotExecuteOrLoop()
{
    Fixture f;
    f.Transport->Extended = true;
    TextMemory journal;
    PlannerModel model;
    model.Proposal = R"({"kind":"action","arguments":{"target_guid":123456}})";
    ManagedSession managed(f.Adapter, model, journal, {"wow.attack"});
    managed.Start(f.Session);
    f.Transport->Chat("攻击这个目标");
    managed.Poll();
    model.Proposal = R"({"kind":"action","capability":"wow.attack","arguments":{"target_guid":999}})";
    managed.Poll();
    managed.Poll();
    managed.Poll();
    Check(model.Calls == 2 && f.Transport->Submits == 0 && Json::parse(*journal.Text).at("inbox").is_null(),
        "An invalid correction escaped its target boundary or started an unbounded repair loop");
    managed.Stop();
}

void StopFencesPlanRepair()
{
    Fixture f;
    f.Transport->Extended = true;
    TextMemory journal;
    PlannerModel model;
    model.Proposal = R"({"kind":"action","arguments":{"emote":"dance"}})";
    ManagedSession managed(f.Adapter, model, journal, {"wow.emote"});
    managed.Start(f.Session);
    f.Transport->Chat("跳舞");
    managed.Poll();
    model.Deferred = true;
    managed.Poll();
    f.Transport->Chat("停止");
    managed.Poll();
    model.Pending.set_value(ModelResponse{
        R"({"kind":"action","capability":"wow.emote","arguments":{"emote":"dance"}})", 0, 0});
    managed.Poll();
    Check(model.Calls == 2 && f.Transport->Submits == 0, "A late model correction ignored the player's stop");
    managed.Stop();
}
}

int main()
{
    try
    {
        Arrival();
        LostSubmit(false);
        LostSubmit(true);
        CancelAfterLostReply();
        EpochChange();
        EventGap();
        UnknownAndTakeover();
        LostAcquire();
        PreSendDurability();
        InterruptedBeforeDispatch();
        RefuseLocalReplay();
        EnvelopeAndEventValidation();
        FileDurability();
        ModelThinkingPolicy();
        ManagedHuntAndRecovery();
        ManagedPlanRejectionDiagnostics();
        StopFencesModel();
        ManagedTakeoverAndGap();
        PlanValidation();
        AttackCannotBecomeTargetOnlyEmote();
        GenericHuntWithoutSelection();
        ManagedBuff();
        ObservedArgumentConstraints();
        CompanionCommands();
        CompanionChatFeedback();
        GameplayRefusalFeedback();
        ManagedChatSurvivesMapTransfer();
        StopDuringMapTransfer();
        LeaseLostReadback();
        AccountMemoryPersistence();
        ConversationalReply();
        ExplicitActionContractAndRepair();
        InvalidRepairCannotExecuteOrLoop();
        StopFencesPlanRepair();
        std::cout << "All offline bridge/recovery scenarios passed\n";
        return 0;
    }
    catch (std::exception const& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
