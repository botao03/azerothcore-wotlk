// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/Runtime/ManagedSession.h"
#include "AgentPlayer/Runtime/ActionExecutor.h"
#include "AgentPlayer/Planning/TaskPlanner.h"
#include "AgentPlayer/Adapters/JsonRpcTransport.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <thread>

namespace AgentPlayer
{
namespace
{
using Json = nlohmann::json;

template <typename T> T Require(Protocol::Result<T> result)
{
    if (auto const* error = std::get_if<Protocol::Error>(&result))
        throw BridgeError(error->Code, error->Message);
    return std::get<T>(std::move(result));
}

bool StopMessage(std::string const& text)
{
    return text == "停止" || text == "停下" || text == "取消" || text == "取消任务" ||
        text == "停止任务" || text == "stop" || text == "cancel";
}

bool StatusMessage(std::string const& text)
{
    std::string_view phrase = text;
    for (std::string_view suffix : {"？", "?", "。"})
        if (phrase.ends_with(suffix))
            phrase.remove_suffix(suffix.size());
    return phrase == "进度" || phrase == "任务状态" || phrase == "进度怎么样了" || phrase == "进度如何" ||
        phrase == "做完了吗" || phrase == "怎么样了" || phrase == "status" || phrase == "progress";
}

bool Reconnectable(std::string const& code)
{
    return code == "transport_error" || code == "http_error" || code == "world_timeout" ||
        code == "world_queue_full" || code == "actor_transferring";
}

Json SessionJson(Protocol::SessionContext const& session)
{
    return {{"binding", session.BindingId}, {"game", session.GameId}, {"instance", session.GameInstanceId},
        {"actor", session.ActorRef}, {"epoch", session.WorldEpoch}, {"session_id", session.SessionId}};
}

Protocol::SessionContext SessionValue(Json const& value)
{
    return {value.at("session_id"), value.at("binding"), value.at("game"), value.at("instance"),
        value.at("actor"), value.at("epoch")};
}
}

struct ManagedSession::State
{
    IGameAdapter& Adapter;
    IModelProvider& Model;
    ITextJournal& Store;
    IAccountMemory* Memory;
    std::vector<std::string> Allowed;
    Protocol::SessionContext Session;
    Protocol::ControlLeaseRef Lease;
    std::string Cursor = "0";
    std::string Phase = "acquiring";
    std::optional<ActionCheckpoint> Task;
    Json Inbox = nullptr;
    Json QueuedRetreats = Json::array();
    Json History = Json::array();
    Json Outbox = Json::array();
    std::string TaskReplyRoute;
    std::string LastReport;
    std::string LastTaskReport;
    std::string LastError;
    std::string LastErrorDetail;
    std::string LastModelProposal;
    Json LastModelMetrics = nullptr;
    std::uint64_t Generation = 0;
    std::uint64_t PlanningGeneration = 0;
    std::future<Protocol::Result<ModelResponse>> Planning;
    ModelRequest PlanningRequest;
    bool PlanRepaired = false;
    std::vector<Protocol::Capability> PlanningCapabilities;
    unsigned PlansThisMinute = 0;
    std::chrono::steady_clock::time_point PlanWindow = std::chrono::steady_clock::now();

    State(IGameAdapter& adapter, IModelProvider& model, ITextJournal& store, std::vector<std::string> allowed,
        IAccountMemory* memory)
        : Adapter(adapter), Model(model), Store(store), Memory(memory), Allowed(std::move(allowed)) { }

    void Save()
    {
        Store.Save(Json{{"version", 1}, {"kind", "managed_session"}, {"session", SessionJson(Session)},
            {"lease_id", Lease.LeaseId}, {"fence", Lease.FenceToken}, {"cursor", Cursor}, {"phase", Phase},
            {"task", Task ? Json::parse(SerializeCheckpoint(*Task)) : Json(nullptr)}, {"inbox", Inbox},
            {"queued_retreats", QueuedRetreats}, {"history", History}, {"outbox", Outbox},
            {"task_reply_route", TaskReplyRoute}, {"last_report", LastReport}, {"last_task_report", LastTaskReport},
            {"last_error", LastError}, {"last_error_detail", LastErrorDetail},
            {"last_model_proposal", LastModelProposal}, {"last_model_metrics", LastModelMetrics},
            {"generation", Generation}}.dump());
    }

    void AdvanceInbox()
    {
        if (QueuedRetreats.empty())
            Inbox = nullptr;
        else
        {
            Inbox = QueuedRetreats.front();
            QueuedRetreats.erase(QueuedRetreats.begin());
        }
    }

    struct TaskJournal final : IActionJournal
    {
        State& Owner;
        explicit TaskJournal(State& owner) : Owner(owner) { }
        std::optional<ActionCheckpoint> Load() override { return Owner.Task; }
        void Save(ActionCheckpoint const& checkpoint) override
        {
            Owner.Task = checkpoint;
            if (!Owner.Inbox.is_null() && Owner.Inbox.at("id") == checkpoint.Request.RequestId)
                Owner.AdvanceInbox();
            Owner.Save();
        }
    };

    void Report(std::string message, std::string const& key, std::string const& route, std::string gmStatus = {})
    {
        if (key == LastReport)
            return;
        LastReport = key;
        // Leave room for the ellipsis and never split a UTF-8 character at the whisper limit.
        for (std::string* line : {&message, &gmStatus})
        {
            if (line->size() <= 240)
                continue;
            size_t end = 237;
            while ((static_cast<unsigned char>((*line)[end]) & 0xc0) == 0x80)
                --end;
            line->resize(end);
            *line += "…";
        }
        if (Outbox.size() >= 8)
            Outbox.erase(Outbox.begin());
        Outbox.push_back({{"key", key}, {"message", message}, {"gm_status", gmStatus}, {"reply_route", route}});
        Save();
    }

    void FlushReport()
    {
        if (Outbox.empty())
            return;
        Json const pending = Outbox.front();
        Outbox.erase(Outbox.begin());
        Save(); // At-most-once after an uncertain send: do not blindly repeat a whisper.
        auto const sent = Adapter.SendChat(Session, Lease, pending.at("message"), pending.at("gm_status"),
            pending.value("reply_route", std::string{})).get();
        if (auto const* error = std::get_if<Protocol::Error>(&sent))
        {
            if (error->Code == "rate_limited" || error->Code == "actor_transferring")
            {
                // Both refusals happen before delivery.
                Outbox.insert(Outbox.begin(), pending);
                Save();
            }
            else if (error->Code != "chat_suppressed")
                throw BridgeError(error->Code, error->Message);
        }
        else if (Memory)
            Memory->Remember(Session.BindingId + ":reply:" + pending.at("key").get<std::string>(),
                "assistant", pending.at("message"));
    }

    std::string Progress() const
    {
        if (!Task)
            return "我现在有空，你想让我做什么？";
        auto const& receipt = Task->Receipt;
        auto const& skill = Task->Request.Skill.Name;
        bool const hunting = skill == "wow.skill.hunt_creatures";
        switch (Task->Task)
        {
            case TaskStatus::Pending: return "好，我正准备动手。";
            case TaskStatus::Running:
                if (hunting && receipt.TotalGoals)
                    return "我在找猎物，已经打倒了" + std::to_string(receipt.CompletedGoals) + "只，还差" +
                        std::to_string(receipt.TotalGoals - receipt.CompletedGoals) + "只。";
                if (skill == "wow.skill.buff_group" && receipt.CompletedGoals)
                    return "我还在给队友加增益，已经照顾到" + std::to_string(receipt.CompletedGoals) + "位了。";
                return skill == "wow.move_to" ? "我还在路上。" : "我还在忙刚才那件事。";
            case TaskStatus::Cancelled: return "好，我停下来了。";
            case TaskStatus::Paused:
                if (receipt.Failure && receipt.Failure->Code == "actor_died")
                    return "我倒下了，刚才的事得先停一下，等我复活再说。";
                if (receipt.Failure && receipt.Failure->Code == "no_matching_creature_in_range")
                    return "我在附近没找到你说的猎物，咱们换个地方找吧。";
                return "我还没弄清刚才的结果，先等等。";
            case TaskStatus::Failed:
                if (receipt.Failure)
                {
                    auto const& error = *receipt.Failure;
                    if (error.Code == "actor_transferring")
                        return "我刚在换地图，等进去了再叫我一声。";
                    if (error.Code == "actor_dead")
                        return "我倒下了，等我复活再来。";
                    if (error.Code == "retreat_blocked" || error.Code == "movement_rejected")
                        return "这边走不过去，换个位置试试？";
                    if (error.Code == "distance_follow_unavailable")
                        return "我现在跟不上你，等我们到一块儿再试试。";
                    if (error.Code == "hold_position_rejected")
                        return "我到了，可没能在那儿站住。";
                    if (error.Code == "player_not_nearby")
                        return "我看不到你，你在哪儿？";
                    if (error.Code == "deadline_exceeded" && skill == "wow.move_to")
                        return "我没能及时走到地方。";
                    if (error.Code == "movement_unavailable" || error.Code == "game_state_interrupted")
                        return "我现在没法走开。";
                    if (error.Message != error.Code && !error.Message.empty() &&
                        static_cast<unsigned char>(error.Message.front()) >= 0x80)
                        return error.Message + "。";
                }
                return "我没能办成这件事。";
            case TaskStatus::Succeeded: break;
        }
        if (!receipt.EvidenceJson.empty())
        {
            Json const evidence = Json::parse(receipt.EvidenceJson);
            if (skill == "wow.move_to" && evidence.value("follow_distance", 0.0f) > 0.0f)
                return "好，我跟着你，咱们就隔这么远。";
            if (skill == "wow.move_to" && evidence.value("holding_position", false))
                return "我到了，就在这儿等你。";
            if (skill == "wow.emote" && evidence.value("emote", std::string{}) == "dance")
                return "来，和我一起跳！";
            if (skill == "wow.emote" && evidence.value("completion", std::string{}) == "persistent_state_cleared")
                return "好，我停下来了。";
            if (evidence.contains("walking"))
                return evidence.at("walking").get<bool>() ? "好，我慢慢走。" : "好，我跑起来了。";
            if (evidence.contains("inventory_page"))
            {
                if (evidence.at("distinct_items") == 0)
                    return "我的背包是空的。";
                return "背包（" + evidence.at("inventory_page").dump() + "/" + evidence.at("pages").dump() +
                    " 页）：" + evidence.at("contents").get<std::string>();
            }
            if (evidence.value("already_normal", false))
                return "我已经是普通形态了。";
            if (evidence.value("normal_form", false))
                return "我已恢复普通形态。";
            if (evidence.value("duel_requested", false))
                return "决斗邀请已发出，等你接受。";
            if (skill == "wow.cast_spell")
            {
                std::string const spell = evidence.value("spell_name", std::string("所请求的技能"));
                if (evidence.value("already_present", false))
                    return evidence.value("target_name", std::string("目标")) + "身上已经有「" + spell + "」。";
                return "已施放「" + spell + "」。";
            }
        }
        if (skill == "wow.move_to")
            return Json::parse(Task->Request.ArgumentsJson).at("target") == "away_from_player" ?
                "我退到这儿了，这个距离怎么样？" : "我到地方了。";
        if (hunting)
            return "打完了，一共" + std::to_string(receipt.CompletedGoals) + "只。";
        if (skill == "wow.skill.buff_group")
            return "队友们的增益都加好了。";
        if (skill == "wow.follow")
            return "走吧，我跟着你。";
        if (skill == "wow.stay")
            return "我就在这儿等你。";
        if (skill == "wow.attack")
            return "目标倒下了。";
        if (skill == "wow.use_item")
            return "东西用好了。";
        if (skill == "wow.cancel_aura")
            return "我把那个效果解除了。";
        if (skill == "wow.jump")
            return "我落地了。";
        if (skill == "wow.face")
            return "我转过来了。";
        if (skill == "wow.duel_cancel")
            return "好，这场决斗就到这儿。";
        return "好啦，照你说的做了。";
    }

    std::string TaskStatusText() const
    {
        if (!Task)
            return "目前没有正在执行的任务。";
        auto const& receipt = Task->Receipt;
        std::string progress;
        if (receipt.TotalGoals)
            progress = " " + std::to_string(receipt.CompletedGoals) + "/" + std::to_string(receipt.TotalGoals);
        std::string status;
        switch (Task->Task)
        {
            case TaskStatus::Pending: status = "任务待执行"; break;
            case TaskStatus::Running: status = "任务执行中"; break;
            case TaskStatus::Paused: status = "任务已暂停，需要核对或明确新指令"; break;
            case TaskStatus::Succeeded: status = "任务已完成"; break;
            case TaskStatus::Failed: status = "任务失败"; break;
            case TaskStatus::Cancelled: status = "任务已取消"; break;
        }
        if (Task->Task != TaskStatus::Succeeded && receipt.Failure)
            status += "（" + receipt.Failure->Code + "）";
        return status + progress;
    }

    void CheckControl()
    {
        auto const description = Require(Adapter.Describe(Session).get());
        if (description.Context.WorldEpoch != Session.WorldEpoch)
        {
            Require(Adapter.Observe(description.Context).get());
            Pause("epoch_mismatch");
            throw BridgeError("epoch_mismatch", "Server restarted; old tasks require reconciliation");
        }
        auto const current = Require(Adapter.GetControl(Session).get());
        if (!current.Managed || current.Reference.LeaseId != Lease.LeaseId ||
            current.Reference.FenceToken != Lease.FenceToken)
        {
            // Query before classifying a lost lease; the game may already have a final receipt.
            ReconcileTask(false);
            Pause("control_lost");
            throw BridgeError("control_lost", "Player takeover or lease expiry; no automatic reacquisition");
        }
        if (current.RemainingMs < 20000)
            Require(Adapter.RenewControl(Session, Lease, 30000).get());
    }

    void Pause(std::string const& reason)
    {
        Phase = "paused";
        ++Generation;
        QueuedRetreats.clear();
        Inbox = nullptr;
        if (Task && Task->Phase != "terminal")
        {
            Task->Task = TaskStatus::Paused;
            Task->Receipt.Status = Protocol::ActionStatus::Unknown;
            Task->Receipt.Failure = Protocol::Error{reason, "Reconcile before issuing any new action"};
        }
        Save();
    }

    void ReconcileTask(bool cancel)
    {
        if (!Task)
            return;
        if (Task->Phase != "terminal")
        {
            TaskJournal journal(*this);
            ActionExecutor executor(Adapter, journal);
            Task = executor.Reconcile(cancel);
        }
    }

    void Receive(Protocol::GameEvent const& event)
    {
        if (event.Type != "chat_received")
            return;
        Json data = Json::parse(event.PayloadJson);
        std::string text = data.at("message");
        text.erase(0, text.find_first_not_of(" \t\r\n"));
        auto const last = text.find_last_not_of(" \t\r\n");
        if (last != std::string::npos)
            text.erase(last + 1);
        std::string const id = "ap-" + Session.WorldEpoch + "-" + event.Id;
        if (text.empty() || text.size() > 2048 || id.size() > 128)
            return;
        auto const route = data.value("reply_route", std::string{});
        if (Memory)
            Memory->Remember(id, "user", text);
        if (Session.GameId == "wow")
        {
            std::optional<std::uint64_t> copper;
            if (data.contains("money_copper") && data.at("money_copper").is_number_unsigned())
                copper = data.at("money_copper").get<std::uint64_t>();
            if (auto reply = TaskPlanner::WalletReply(text, copper))
            {
                Report(*reply, "wallet-" + id, route);
                return;
            }
        }
        if (StopMessage(text))
        {
            ++Generation; // Fence a model call already in flight.
            Inbox = nullptr;
            QueuedRetreats.clear();
            bool const active = Task && Task->Phase != "terminal";
            if (active)
                Task->CancelRequested = true;
            Save();
            ReconcileTask(true);
            if (active && Task->Phase == "terminal")
                LastTaskReport = TaskReportKey();
            Report(active ? Progress() : "好，我先不做别的了。", "stop-" + id, route,
                active ? TaskStatusText() : "当前没有进行中的任务。");
            return;
        }
        if (StatusMessage(text))
        {
            ReconcileTask(false);
            if (Task && Task->Phase == "terminal")
                LastTaskReport = TaskReportKey();
            Report(Progress(), "status-" + id, route, TaskStatusText());
            return;
        }
        if ((Task && Task->Request.RequestId == id) || (!Inbox.is_null() && Inbox.at("id") == id))
            return;
        for (auto const& old : History)
            if (old.at("request_id") == id)
                return;
        Json item = {{"id", id}, {"message", text}, {"reply_route", route},
            {"selected_target", data.value("selected_target", Json(nullptr))}};
        if (!Inbox.is_null())
        {
            if (TaskPlanner::IsRetreatRequest(text) &&
                TaskPlanner::IsRetreatRequest(Inbox.at("message").get_ref<std::string const&>()))
            {
                for (auto const& waiting : QueuedRetreats)
                    if (waiting.at("id") == id)
                        return;
                if (QueuedRetreats.size() < 4)
                {
                    QueuedRetreats.push_back(std::move(item));
                    Save();
                    return;
                }
            }
            Report("等我一下，我还在想你刚说的事。", "busy-" + id, route);
            return;
        }
        Inbox = std::move(item);
        Save(); // Durable inbox before any model call or effect.
    }

    bool RepairPlan(std::string const& proposal, std::string const& error)
    {
        if (PlanRepaired || Inbox.is_null() || Phase != "listening" || PlanningGeneration != Generation)
            return false;
        auto const now = std::chrono::steady_clock::now();
        if (now - PlanWindow >= std::chrono::minutes(1))
        {
            PlanWindow = now;
            PlansThisMinute = 0;
        }
        if (PlansThisMinute >= 6)
            return false;
        PlanRepaired = true;
        ++PlansThisMinute;
        LastError = "invalid_plan";
        LastErrorDetail = error.substr(0, 256);
        Save();
        Planning = Model.Complete(TaskPlanner::Repair(PlanningRequest, proposal, error));
        return true;
    }

    std::string TaskReportKey() const
    {
        auto const& receipt = Task->Receipt;
        return Task->Request.ActionId + ":" + std::string(ToString(Task->Task)) + ":" +
            std::to_string(receipt.CompletedGoals) + ":" + std::to_string(receipt.TotalGoals);
    }

    void ReportTask()
    {
        auto const& receipt = Task->Receipt;
        auto const& skill = Task->Request.Skill.Name;
        bool const starting = (Task->Task == TaskStatus::Pending || Task->Task == TaskStatus::Running) &&
            !receipt.CompletedGoals;
        if (starting && (skill == "wow.skill.hunt_creatures" || skill == "wow.attack" ||
            skill == "wow.skill.buff_group"))
        {
            std::string const key = Task->Request.ActionId + ":started";
            if (key != LastTaskReport)
            {
                LastTaskReport = key;
                std::string message = "我去找猎物。";
                if (skill == "wow.attack")
                    message = "我先看看那个目标。";
                else if (skill == "wow.skill.buff_group")
                    message = "我来给队友加增益。";
                Report(message, key, TaskReplyRoute, TaskStatusText());
            }
            return;
        }
        if (starting || Task->Task == TaskStatus::Pending ||
            (Task->Task == TaskStatus::Running && receipt.CompletedGoals == receipt.TotalGoals))
            return;
        std::string const key = TaskReportKey();
        if (key == LastTaskReport)
            return;
        LastTaskReport = key;
        Report(Progress(), key, TaskReplyRoute, TaskStatusText());
    }

    void ApplyProposal(TaskProposal const& proposal, std::string const& id)
    {
        auto const route = Inbox.value("reply_route", std::string{});
        if (!proposal.Action)
        {
            AdvanceInbox();
            Save();
            Report(proposal.Reply, "clarify-" + id, route);
            return;
        }
        CheckControl(); // Inference never grants control and may have outlived the lease.
        if (Task && Task->Phase != "terminal")
            throw BridgeError("invalid_plan", "An active task must be stopped before submitting another");
        if (Task)
        {
            History.push_back(Json::parse(SerializeCheckpoint(*Task)));
            if (History.size() > 64)
                History.erase(History.begin());
            Task.reset();
            Save();
        }
        auto request = *proposal.Action;
        request.Control = Lease;
        std::string const goal = Inbox.at("message");
        TaskJournal journal(*this);
        ActionExecutor executor(Adapter, journal);
        TaskReplyRoute = route;
        executor.Begin(std::move(request), Cursor, {}, true, goal);
        ReportTask();
    }

    void TickPlanner()
    {
        if (Planning.valid())
        {
            if (Planning.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
                return;
            auto result = Planning.get();
            if (PlanningGeneration != Generation || Inbox.is_null())
                return;
            std::string const id = Inbox.at("id");
            auto const route = Inbox.value("reply_route", std::string{});
            bool validated = false;
            try
            {
                auto const response = Require(std::move(result));
                LastModelMetrics = {{"request_id", id}, {"duration_ms", response.DurationMs},
                    {"input_tokens", response.InputTokens}, {"output_tokens", response.OutputTokens},
                    {"reasoning_tokens", response.ReasoningTokens}, {"repaired", PlanRepaired}};
                LastModelProposal = response.Content.size() <= 4096 ? response.Content : "<oversized proposal>";
                auto const proposal = TaskPlanner::Validate(response.Content, Session, PlanningCapabilities, id);
                validated = true;
                LastModelProposal.clear();
                LastError.clear();
                LastErrorDetail.clear();
                ApplyProposal(proposal, id);
            }
            catch (BridgeError const& error)
            {
                if (!validated && error.Code == "invalid_plan" && RepairPlan(LastModelProposal, error.what()))
                    return;
                if (error.Code == "actor_transferring" && !Inbox.is_null() && Inbox.at("id") == id)
                    return; // No dispatch was recorded. Replan against the destination map after arrival.
                // Begin may already have durably recorded send intent. Never erase that task.
                if (!Inbox.is_null() && Inbox.at("id") == id)
                    AdvanceInbox();
                LastError = error.Code;
                LastErrorDetail = error.Code == "invalid_plan" ? std::string(error.what()).substr(0, 256) : "";
                Save();
                if (Phase != "listening" || (validated && Task && Task->Phase != "terminal"))
                    throw;
                Report(Reconnectable(error.Code) ? "我刚才没听清，能再说一遍吗？" :
                    "我不太明白你想让我怎么做，能换个说法吗？", "invalid-" + id, route, error.Code);
            }
            catch (std::exception const&)
            {
                if (!Inbox.is_null() && Inbox.at("id") == id)
                    AdvanceInbox();
                LastError = "invalid_plan";
                LastErrorDetail = "Model proposal is not valid JSON or has an invalid field type";
                Save();
                if (validated && Task && Task->Phase != "terminal")
                    throw;
                Report("我没弄懂，能换个说法吗？", "invalid-" + id, route, LastError);
            }
            return;
        }
        if (Inbox.is_null())
            return;
        auto const route = Inbox.value("reply_route", std::string{});
        std::string const message = Inbox.at("message");
        bool const regroup = Session.GameId == "wow" && TaskPlanner::IsRegroupRequest(message);
        bool const retreat = Session.GameId == "wow" && TaskPlanner::IsRetreatRequest(message);
        if (retreat && Task && Task->Phase != "terminal")
        {
            if (Task->Task != TaskStatus::Paused && Task->Request.Skill.Name == "wow.move_to" &&
                Json::parse(Task->Request.ArgumentsJson).at("target") == "away_from_player")
                return; // Resolve the next destination after arrival, from the new position.
            std::string const id = Inbox.at("id");
            AdvanceInbox();
            Report("我手头的事还没结束。要我先停下来吗？", "busy-" + id, route);
            return;
        }
        auto const now = std::chrono::steady_clock::now();
        if (now - PlanWindow >= std::chrono::minutes(1))
        {
            PlanWindow = now;
            PlansThisMinute = 0;
        }
        PlanningCapabilities.clear();
        LastModelMetrics = nullptr;
        LastModelProposal.clear();
        LastErrorDetail.clear();
        for (auto const& item : Require(Adapter.ListCapabilities(Session).get()))
            if (std::find(Allowed.begin(), Allowed.end(), item.Reference.Name) != Allowed.end())
                PlanningCapabilities.push_back(item);
        if (regroup && Task && Task->Phase != "terminal" &&
            (Task->Request.Skill.Name == "wow.attack" || Task->Request.Skill.Name == "wow.skill.hunt_creatures") &&
            std::any_of(PlanningCapabilities.begin(), PlanningCapabilities.end(), [](auto const& item)
            {
                return item.Reference.Name == "wow.move_to";
            }))
        {
            ReconcileTask(true);
            if (Task->Phase != "terminal")
            {
                std::string const id = Inbox.at("id");
                AdvanceInbox();
                Report("刚才的战斗还没停下来，等我一下。", "busy-" + id, route, TaskStatusText());
                return;
            }
            LastTaskReport = TaskReportKey();
        }
        bool const directMovement = retreat || regroup;
        Json context = directMovement ? Json::object() :
            Json::parse(Require(Adapter.ReadContext(Session).get()).VisibleStateJson);
        context["message_selection"] = Inbox.at("selected_target");
        if (!directMovement && Memory && (route.empty() || route == "whisper"))
            context["account_memory"] = Json::parse(Memory->Recall(Inbox.at("message")));
        if (Task && Task->Phase != "terminal")
        {
            context["active_task"] = Progress();
            PlanningCapabilities.clear();
        }
        auto const snapshot = context.dump();
        if (!directMovement)
            PlanningCapabilities = TaskPlanner::Constrain(std::move(PlanningCapabilities), snapshot, message);
        std::string const id = Inbox.at("id");
        if (!Task || Task->Phase == "terminal")
        {
            try
            {
                if (auto direct = TaskPlanner::Direct(message, snapshot, Session, PlanningCapabilities, id))
                {
                    ApplyProposal(*direct, id);
                    return;
                }
            }
            catch (BridgeError const& error)
            {
                if (Phase != "listening" || Reconnectable(error.Code) || (Task && Task->Phase != "terminal"))
                    throw;
                AdvanceInbox();
                LastError = error.Code;
                Save();
                Report("我现在做不到。", "rejected-" + id, route, error.Code);
                return;
            }
        }
        if (PlansThisMinute >= 6)
        {
            AdvanceInbox();
            Save();
            Report("稍等一下，让我喘口气。", "budget-" + id, route);
            return;
        }
        auto prompt = TaskPlanner::Prompt(message, snapshot, PlanningCapabilities);
        prompt.RequestId = Inbox.at("id");
        prompt.BindingId = Session.BindingId;
        PlanningRequest = prompt;
        PlanRepaired = false;
        ++PlansThisMinute;
        PlanningGeneration = Generation;
        Planning = Model.Complete(std::move(prompt));
    }
};

ManagedSession::ManagedSession(IGameAdapter& adapter, IModelProvider& model, ITextJournal& journal,
    std::vector<std::string> allowedCapabilities, IAccountMemory* memory)
    : _state(std::make_unique<State>(adapter, model, journal, std::move(allowedCapabilities), memory)) { }
ManagedSession::~ManagedSession() = default;

void ManagedSession::Start(Protocol::SessionContext session)
{
    auto& state = *_state;
    auto const description = Require(state.Adapter.Describe(session).get());
    state.Session = description.Context;
    if (auto const saved = state.Store.Load())
    {
        Json value = Json::parse(*saved);
        if (value.at("kind") != "managed_session" || value.at("version") != 1)
            throw BridgeError("invalid_journal", "Not a supported managed-session journal");
        auto const previous = SessionValue(value.at("session"));
        if (previous.BindingId != session.BindingId || previous.GameId != session.GameId ||
            previous.GameInstanceId != session.GameInstanceId || previous.ActorRef != session.ActorRef)
            throw BridgeError("binding_mismatch", "Managed journal belongs to another actor");
        state.Session = previous;
        state.Lease = {value.at("lease_id"), value.at("fence")};
        state.Cursor = value.at("cursor");
        state.Phase = value.at("phase");
        state.Inbox = value.at("inbox");
        state.History = value.at("history");
        state.QueuedRetreats = value.value("queued_retreats", Json::array());
        state.Outbox = value.value("outbox", Json::array());
        if (!state.QueuedRetreats.is_array() || state.QueuedRetreats.size() > 4 ||
            !state.History.is_array() || state.History.size() > 64 ||
            !state.Outbox.is_array() || state.Outbox.size() > 8)
            throw BridgeError("invalid_journal", "Managed history/outbox exceeds its bounds");
        // Older journals queued unclassified technical whispers. Only replay their contents to GMs.
        for (auto& pending : state.Outbox)
            if (!pending.contains("gm_status"))
            {
                bool const conversation = pending.at("key").get<std::string>().starts_with("clarify-");
                pending["gm_status"] = conversation ? Json("") : pending.at("message");
                if (!conversation)
                    pending["message"] = "刚才的事，你可以再问我一下。";
            }
        state.TaskReplyRoute = value.value("task_reply_route", std::string{});
        state.LastReport = value.at("last_report");
        state.LastTaskReport = value.value("last_task_report", state.LastReport);
        state.LastError = value.value("last_error", std::string{});
        state.LastErrorDetail = value.value("last_error_detail", std::string{});
        state.LastModelProposal = value.value("last_model_proposal", std::string{});
        state.LastModelMetrics = value.value("last_model_metrics", Json(nullptr));
        if (state.LastErrorDetail.size() > 256 || state.LastModelProposal.size() > 4096)
            throw BridgeError("invalid_journal", "Managed diagnostics exceed their bounds");
        state.Generation = value.at("generation");
        if (!value.at("task").is_null())
            state.Task = DeserializeCheckpoint(value.at("task").dump());
        if (state.Phase != "listening")
            throw BridgeError("reconcile_required", "Session stopped or acquisition was uncertain; inspect it first");
        state.CheckControl();
        try
        {
            state.ReconcileTask(false);
        }
        catch (BridgeError const& error)
        {
            // The poll loop reads the saved action again after the worldport acknowledgement.
            if (error.Code != "actor_transferring")
                throw;
        }
        return;
    }
    state.Cursor = description.EventCursor;
    Require(state.Adapter.Observe(state.Session).get());
    state.Save(); // Save acquire intent. A lost acquire reply is never adopted on restart.
    state.Lease = Require(state.Adapter.AcquireControl(state.Session, 30000).get()).Reference;
    state.Phase = "listening";
    state.Save();
}

void ManagedSession::Poll()
{
    auto& state = *_state;
    if (state.Phase != "listening")
        throw BridgeError("reconcile_required", "Managed session is not listening");
    state.CheckControl();
    auto events = state.Adapter.ReadEvents(state.Session, state.Lease, state.Cursor).get();
    if (auto const* error = std::get_if<Protocol::Error>(&events))
    {
        if (error->Code != "event_gap")
            throw BridgeError(error->Code, error->Message);
        auto const baseline = Require(state.Adapter.Describe(state.Session).get());
        if (baseline.Context.WorldEpoch != state.Session.WorldEpoch)
            throw BridgeError("epoch_mismatch", "World changed while reconciling events");
        Require(state.Adapter.Observe(state.Session).get());
        state.Inbox = nullptr;
        state.QueuedRetreats.clear();
        ++state.Generation;
        if (state.Task && state.Task->Phase != "terminal")
            state.Task->CancelRequested = true;
        state.Save();
        state.ReconcileTask(true); // A missed stop must never silently let an old task continue.
        state.Cursor = baseline.EventCursor;
        state.Save();
        state.Report("刚有几句话我没听清，先停一下。你想让我接着做什么？", "gap-" + state.Cursor, {},
            "消息事件出现缺口，已请求停止旧任务。");
        state.FlushReport();
        return;
    }
    auto const batch = std::get<Protocol::EventBatch>(events);
    for (auto const& event : batch.Events)
        state.Receive(event);
    state.Cursor = batch.NextCursor;
    state.Save();
    state.ReconcileTask(false);
    if (state.Task)
        state.ReportTask();
    state.TickPlanner();
    state.FlushReport();
}

void ManagedSession::Stop()
{
    auto& state = *_state;
    ++state.Generation;
    state.QueuedRetreats.clear();
    state.Inbox = nullptr;
    if (state.Task && state.Task->Phase != "terminal")
        state.Task->CancelRequested = true;
    state.Save();
    try
    {
        try
        {
            state.ReconcileTask(true);
        }
        catch (BridgeError const& error)
        {
            // Releasing the lease also cancels outstanding work while the actor is between maps.
            if (error.Code != "actor_transferring")
                throw;
        }
        auto const current = Require(state.Adapter.GetControl(state.Session).get());
        if (current.Reference.LeaseId == state.Lease.LeaseId && current.Reference.FenceToken == state.Lease.FenceToken)
            Require(state.Adapter.ReleaseControl(state.Session, state.Lease).get());
        state.ReconcileTask(false);
        state.Phase = "stopped";
        state.Save();
    }
    catch (...)
    {
        state.Pause("shutdown_reconcile_required");
        throw;
    }
}

int ManagedSession::Run(std::function<bool()> const& interrupted, std::ostream& output)
{
    while (!interrupted())
    {
        try
        {
            Poll();
        }
        catch (BridgeError const& error)
        {
            output << "managed_session=" << error.Code << '\n' << std::flush;
            if (!Reconnectable(error.Code))
            {
                _state->Pause(error.Code);
                return 3;
            }
            if (error.Code != "actor_transferring" && _state->Task && _state->Task->Phase != "terminal")
            {
                _state->Task->Task = TaskStatus::Paused;
                _state->Save();
            }
        }
        catch (std::exception const&)
        {
            _state->Pause("invalid_managed_state");
            output << "managed_session=invalid_managed_state\n";
            return 3;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    Stop();
    return 0;
}
}

namespace AgentPlayer
{
std::optional<ActionCheckpoint> ReconcileManagedTask(IGameAdapter& adapter, ITextJournal& journal,
    Protocol::SessionContext const& session, bool cancel)
{
    auto const saved = journal.Load();
    if (!saved)
        throw BridgeError("journal_missing", "No saved managed session");
    Json state = Json::parse(*saved);
    if (state.at("version") != 1 || state.at("kind") != "managed_session")
        throw BridgeError("invalid_journal", "Unsupported managed session");
    auto const binding = SessionValue(state.at("session"));
    if (binding.BindingId != session.BindingId || binding.GameId != session.GameId ||
        binding.GameInstanceId != session.GameInstanceId || binding.ActorRef != session.ActorRef)
        throw BridgeError("binding_mismatch", "Managed journal belongs to another actor");
    if (state.at("task").is_null())
        return std::nullopt;
    class SavedTask final : public IActionJournal
    {
    public:
        Json& State;
        ITextJournal& Store;
        SavedTask(Json& state, ITextJournal& store) : State(state), Store(store) { }
        std::optional<ActionCheckpoint> Load() override { return DeserializeCheckpoint(State.at("task").dump()); }
        void Save(ActionCheckpoint const& checkpoint) override
        {
            State["task"] = Json::parse(SerializeCheckpoint(checkpoint));
            Store.Save(State.dump());
        }
    };
    SavedTask task(state, journal);
    ActionExecutor executor(adapter, task);
    return executor.Reconcile(cancel);
}
}
