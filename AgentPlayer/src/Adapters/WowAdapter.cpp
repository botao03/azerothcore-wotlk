// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/Adapters/WowAdapter.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>

namespace AgentPlayer
{
namespace
{
using Json = nlohmann::json;

std::uint64_t Number(std::string const& text)
{
    std::uint64_t number = 0;
    auto const [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || end != text.data() + text.size() || text.empty())
        throw BridgeError("invalid_request", "Expected an unsigned numeric bridge reference");
    return number;
}

std::uint64_t Unsigned(Json const& value)
{
    if (!value.is_number_unsigned())
        throw BridgeError("invalid_response", "Expected an unsigned bridge value");
    return value.get<std::uint64_t>();
}

void Epoch(Json const& response, Protocol::SessionContext const& session)
{
    if (response.at("epoch").get<std::string>() != session.WorldEpoch)
        throw BridgeError("epoch_mismatch", "World changed; observation and manual reconciliation required");
}

Protocol::ControlState Control(Json const& response, Protocol::SessionContext const& session, bool acquired)
{
    if (acquired)
        Epoch(response, session);
    auto const lease = Unsigned(response.at("lease_id"));
    auto const ttl = response.at("ttl_ms").get<std::int64_t>();
    if (ttl < 0 || ttl > 60000 || (acquired && (!lease || !ttl)))
        throw BridgeError("invalid_response", "Invalid control lease");
    return {{lease ? std::to_string(lease) : "", session.WorldEpoch},
        acquired || response.at("managed").get<bool>(), static_cast<std::uint32_t>(ttl)};
}

Protocol::ActionReceipt Receipt(Json const& response, Protocol::ActionRef const& reference, std::uint64_t bot)
{
    Protocol::ActionReceipt result;
    result.Reference = reference;
    std::string const status = response.at("status");
    if (status == "unknown")
        return result;
    if (reference.RuntimeEpoch.empty())
        Epoch(response, reference.Session);
    else if (response.at("epoch") != reference.RuntimeEpoch)
        throw BridgeError("epoch_mismatch", "Gameplay ledger changed; reconciliation required");
    if (response.at("action_id") != reference.ActionId || Unsigned(response.at("botGuid")) != bot)
        throw BridgeError("invalid_response", "Receipt belongs to another action or bot");
    if (status == "accepted")
        result.Status = Protocol::ActionStatus::Accepted;
    else if (status == "running")
        result.Status = Protocol::ActionStatus::Running;
    else if (status == "succeeded")
        result.Status = Protocol::ActionStatus::Succeeded;
    else if (status == "failed")
        result.Status = Protocol::ActionStatus::Failed;
    else if (status == "cancelled")
        result.Status = Protocol::ActionStatus::Cancelled;
    else
        throw BridgeError("invalid_response", "Unsupported action status");
    auto const& evidence = response.at("evidence");
    if (!evidence.is_object() || (result.Status == Protocol::ActionStatus::Succeeded && evidence.empty()))
        throw BridgeError("invalid_response", "Missing action evidence");
    result.EvidenceJson = evidence.dump();
    if (!reference.RuntimeEpoch.empty())
    {
        result.CompletedGoals = Unsigned(response.at("completed"));
        result.TotalGoals = Unsigned(response.at("goals"));
        result.CurrentStep = Unsigned(response.at("step"));
        result.TotalSteps = Unsigned(response.at("steps"));
        if (result.CompletedGoals > result.TotalGoals || result.CurrentStep > result.TotalSteps ||
            (result.Status == Protocol::ActionStatus::Succeeded && result.CompletedGoals != result.TotalGoals))
            throw BridgeError("invalid_response", "Invalid or incomplete goal counters");
    }
    std::string const reason = response.value("reason", std::string{});
    if (!reason.empty() && result.Status != Protocol::ActionStatus::Succeeded)
    {
        std::string message = reason;
        if (reason == "no_matching_creature_in_range")
            message = "附近没有符合条件的目标";
        else if (reason == "target_too_high_level")
            message = "它有" + std::to_string(evidence.at("target_level").get<unsigned>()) + "级，我才" +
                std::to_string(evidence.at("bot_level").get<unsigned>()) + "级，打不过。咱们换个目标吧";
        else if (reason == "SPELL_FAILED_TARGET_AURASTATE")
            message = (evidence.value("target_is_player", false) ? "你" : "目标") +
                std::string("现在的状态接不了「") + evidence.value("spell_name", std::string("这个技能")) + "」，得等状态变了再试";
        else if (reason == "actor_or_control_lost" || reason == "control_lost")
            message = "角色状态或控制权变化";
        else if (reason == "deadline_reconcile_required" || reason == "event_gap_reconcile_required")
            message = "需要核对游戏结果";
        else
        {
            static std::map<std::string, std::string> const reasons = {
                {"SPELL_FAILED_NOT_READY", "技能正在冷却"}, {"SPELL_FAILED_NO_POWER", "施法资源不足"},
                {"SPELL_FAILED_OUT_OF_RANGE", "目标超出射程"}, {"SPELL_FAILED_LINE_OF_SIGHT", "目标不在视线内"},
                {"SPELL_FAILED_BAD_TARGETS", "技能不能用于这个目标"}, {"SPELL_FAILED_REAGENTS", "缺少施法材料"},
                {"SPELL_FAILED_NOT_SHAPESHIFT", "当前形态无法使用这个技能"}, {"SPELL_FAILED_MOVING", "移动中无法施法"},
                {"SPELL_FAILED_NO_DUELING", "这个区域禁止决斗"}, {"cast_cancelled", "施法被打断"},
                {"spell_redirected", "技能被转移到其他目标"}, {"cast_failed", "施法没有完成"}, {"cast_busy", "一直在进行其他施法"},
                {"spell_target_missed", "技能未命中目标"}, {"spell_target_unavailable", "施法目标已不可用"},
                {"spell_not_in_active_book", "当前专精没有学会这个技能"}, {"rate_limited", "动作过于频繁"},
                {"form_cannot_be_cancelled", "当前形态不能主动解除"}, {"aura_not_cancellable", "这个效果无法主动取消"},
                {"duel_unavailable", "需要双方空闲并在十码内"}, {"duel_request_not_observed", "未能建立决斗邀请"},
                {"duel_opponent_mismatch", "没有与这位玩家的决斗"}, {"duel_accept_rejected", "没有待接受的决斗邀请"},
                {"inventory_page_out_of_range", "背包没有这一页"},
                {"SPELL_FAILED_AURA_BOUNCED", "目标身上已经有更强的效果了"},
                {"SPELL_FAILED_CASTER_AURASTATE", "我现在的状态用不了这个技能"},
                {"SPELL_FAILED_SILENCED", "我被沉默了，现在没法施法"},
                {"SPELL_FAILED_STUNNED", "我被打晕了，得缓一下"},
                {"SPELL_FAILED_IMMUNE", "目标对这个技能免疫"},
                {"SPELL_FAILED_TARGET_NOT_IN_PARTY", "这个技能只能给队友用"},
                {"SPELL_FAILED_AFFECTING_COMBAT", "得等脱战后才能用这个技能"},
                {"invalid_creature_target", "我够不着那个目标，或者它现在不能被攻击"},
                {"target_not_in_instance", "目标和我不在同一个地方"},
                {"attack_rejected", "我现在没法攻击它"},
                {"buff_member_left_group", "那位队友已经离队了，我没法再给他加增益"},
                {"jump_too_far", "这么远我跳不过去，选个近点的落脚处吧"},
                {"movement_interrupted_by_combat", "我这边进战斗了，得先应付一下"},
                {"item_not_available", "我现在拿不出这件东西"},
                {"item_target_not_owned", "这个只能对我自己的物品用"},
                {"trade_item_unavailable", "这件东西现在没法拿来交易"},
                {"invalid_trade_item_count", "我这叠物品分不出你说的数量"},
                {"no_space_to_split_trade_stack", "我包里没有空格，拆不开这叠东西"},
                {"trade_money_limit", "这个金额我付不了，换个数目吧"},
                {"trade_counterparty_mismatch", "咱们还没打开交易窗口"},
                {"trade_quote_changed", "交易内容变了，咱们再对一遍吧"}
            };
            if (auto const it = reasons.find(reason); it != reasons.end())
                message = it->second;
            else if (reason.starts_with("SPELL_FAILED_"))
                message = "现在还不满足「" + evidence.value("spell_name", std::string("这个技能")) + "」的施放条件";
        }
        result.Failure = Protocol::Error{reason, message};
    }
    return result;
}

Json LeaseArguments(Protocol::ControlLeaseRef const& control, Protocol::SessionContext const& session)
{
    if (control.FenceToken != session.WorldEpoch || !Number(control.LeaseId))
        throw BridgeError("invalid_lease", "Lease does not belong to this world epoch");
    return {{"lease_id", Number(control.LeaseId)}};
}
}

WowAdapter::WowAdapter(std::shared_ptr<IJsonRpcTransport> transport, std::uint64_t botGuid, std::uint64_t playerGuid)
    : _transport(std::move(transport)), _botGuid(botGuid), _playerGuid(playerGuid)
{
    if (!_transport || !botGuid || !playerGuid || botGuid == playerGuid)
        throw BridgeError("invalid_config", "An explicit bot and human issuer are required");
}

std::string WowAdapter::Call(std::string const& method, Protocol::SessionContext const& session,
    std::string const& arguments)
{
    if (session.GameId != "wow" || session.ActorRef != std::to_string(_botGuid) ||
        session.GameInstanceId.empty() || session.BindingId.empty())
        throw BridgeError("invalid_session", "Session does not match the configured WoW binding");
    Json params = Json::parse(arguments);
    params["botGuid"] = _botGuid;
    params["playerGuid"] = _playerGuid;
    params["epoch"] = session.WorldEpoch;
    auto const id = ++_requestId;
    Json request = {{"jsonrpc", "2.0"}, {"id", id}, {"method", "agentplayer/" + method}, {"params", params}};
    Json response = Json::parse(_transport->Exchange(request.dump()));
    if (response.at("jsonrpc") != "2.0" || response.at("id") != id)
        throw BridgeError("invalid_response", "JSON-RPC response identity mismatch");
    if (response.contains("error"))
        throw BridgeError("rpc_error", "Bridge rejected the JSON-RPC call");
    auto const& result = response.at("result");
    if (!result.is_object())
        throw BridgeError("invalid_response", "Bridge result must be an object");
    if (result.contains("error"))
    {
        auto const& error = result.at("error");
        std::string const code = error.is_string() ? error.get<std::string>() : "bridge_error";
        throw BridgeError(code, "Bridge operation rejected: " + code);
    }
    return result.dump();
}

std::future<Protocol::Result<Protocol::SessionDescription>> WowAdapter::Describe(Protocol::SessionContext session)
{
    return Start<Protocol::SessionDescription>([this, session]() mutable
    {
        Json result = Json::parse(Call("session", session));
        if (result.at("protocol") != "synthiq-agent/0.1" || result.at("game") != "wow-3.3.5a")
            throw BridgeError("unsupported_protocol", "Unsupported WoW bridge protocol or ruleset");
        session.WorldEpoch = result.at("epoch").get<std::string>();
        if (session.WorldEpoch.empty())
            throw BridgeError("invalid_response", "Missing world epoch");
        session.SessionId = session.BindingId + ":" + session.WorldEpoch;
        return Protocol::SessionDescription{session, "aip/0.1", "0.1.0", "wow-3.3.5a",
            Protocol::ClockMode::Realtime, std::to_string(Unsigned(result.at("latest_sequence")))};
    });
}

std::future<Protocol::Result<std::vector<Protocol::Capability>>> WowAdapter::ListCapabilities(
    Protocol::SessionContext session)
{
    return Start<std::vector<Protocol::Capability>>([this, session]
    {
        Json result = Json::parse(Call("session", session));
        Epoch(result, session);
        std::vector<Protocol::Capability> capabilities;
        for (auto const& item : result.at("capabilities"))
        {
            // Preserve the P1 movement endpoint alongside the extended runtime.
            if (item.at("name") != "wow.move_to")
                continue;
            Protocol::Capability capability;
            capability.Reference = {"wow.move_to", "1"};
            capability.Description = item.at("completion").get<std::string>();
            capability.InputSchemaJson = item.at("parameters").dump();
            capability.Resources = {"movement"};
            capability.Cancellation = Protocol::CancellationMode::Cooperative;
            capability.Retry = Protocol::RetryPolicy::ReconcileRequired;
            capabilities.push_back(std::move(capability));
        }
        Json catalog;
        try
        {
            catalog = Json::parse(Call("capabilities", session, R"({"request":{"limit":0}})"));
        }
        catch (BridgeError const& error)
        {
            if (error.Code == "unknown_agent_method")
                return capabilities;
            throw;
        }
        if (!catalog.at("enabled").get<bool>())
            return capabilities;
        if (catalog.at("protocol") != "synthiq-gameplay/1")
            throw BridgeError("unsupported_protocol", "Unsupported gameplay catalogue");
        std::string const epoch = catalog.at("epoch");
        if (epoch.empty())
            throw BridgeError("invalid_response", "Missing gameplay epoch");
        std::vector<std::string> available;
        for (auto const& item : catalog.at("tracked"))
        {
            if (!item.at("available").get<bool>())
                continue;
            Protocol::Capability capability;
            capability.Reference = {item.at("name"), "1"};
            available.push_back(capability.Reference.Name);
            if (capability.Reference.Name == "wow.move_to")
                continue; // Keep the compatible P1 move schema and receipt route.
            capability.Description = item.at("completion");
            capability.InputSchemaJson = item.at("parameters").dump();
            if (capability.Reference.Name == "wow.emote")
            {
                capability.Description = "Social expressions only, never attack or kill a target; " +
                    capability.Description + "; emote='dance' starts dancing; emote='stop' clears the current "
                    "persistent animation. Stop dancing with this task: "
                    R"({"kind":"action","capability":"wow.emote","arguments":{"emote":"stop"}})"
                    ". Omit emote_id and target_guid for this operation.";
                Json schema = item.at("parameters");
                schema["properties"]["emote"]["description"] =
                    "Canonical emote name. Use 'stop' to end a persistent emote, including dancing.";
                schema["properties"]["emote"]["minLength"] = 1;
                schema["properties"]["emote_id"]["minimum"] = 1;
                // Older game catalogues accepted target_guid alone as an emote, including misrouted attacks.
                schema["anyOf"] = Json::array({{{"required", {"emote"}}}, {{"required", {"emote_id"}}}});
                capability.InputSchemaJson = schema.dump();
            }
            capability.Cancellation = Protocol::CancellationMode::Cooperative;
            capability.Retry = Protocol::RetryPolicy::ReconcileRequired;
            capability.RuntimeEpoch = epoch;
            if (capability.Reference.Name == "wow.attack")
            {
                capability.Description = "Attack and kill the player's selected hostile creature. "
                    "Use for 攻击、攻击我的目标、击杀当前目标; not a social emote. " + capability.Description;
                capability.ArgumentBindingsJson = R"({"target_guid":"/message_selection/guid"})";
            }
            if (capability.Reference.Name == "wow.cast_spell")
            {
                capability.Description = "Cast one learned class or racial ability. Choose self, the requesting "
                    "player, a named party member or the message's selected unit according to the spell.";
                capability.ArgumentBindingsJson = R"({
                    "spell_id":"/context/get_bot_spells/spells/*/spell_id",
                    "target_guid":["/context/player_guid","/observation/botGuid","/message_selection/guid",
                        "/context/get_group/members/*/guid"]
                })";
            }
            if (capability.Reference.Name == "wow.cancel_aura")
                capability.ArgumentBindingsJson = R"({"aura_id":"/context/get_bot_auras/cancellable/*/aura_id"})";
            if (capability.Reference.Name == "wow.use_item")
                capability.ArgumentBindingsJson = R"({"item_guid":"/context/get_inventory/items/*/item_guid"})";
            if (capability.Reference.Name.starts_with("wow.duel_"))
                capability.ArgumentBindingsJson = R"({"target_guid":"/context/player_guid"})";
            capabilities.push_back(std::move(capability));
        }
        auto supported = [&](auto const& self, Json const& node, unsigned depth) -> bool
        {
            if (depth > 16)
                return false;
            if (node.is_object() && node.value("op", std::string{}) == "action")
                return std::find(available.begin(), available.end(), node.at("capability").get<std::string>())
                    != available.end();
            if (node.is_structured())
                for (auto const& child : node)
                    if (!self(self, child, depth + 1))
                        return false;
            return true;
        };
        for (auto const& item : catalog.at("skills"))
        {
            if (!supported(supported, item.at("steps"), 0))
                continue;
            Protocol::Capability capability;
            capability.Reference = {"wow.skill." + item.at("name").get<std::string>(), "1"};
            capability.Description = item.at("description");
            capability.InputSchemaJson = item.at("parameters").dump();
            capability.Cancellation = Protocol::CancellationMode::Cooperative;
            capability.Retry = Protocol::RetryPolicy::ReconcileRequired;
            capability.RuntimeEpoch = epoch;
            if (capability.Reference.Name == "wow.skill.buff_group")
                capability.ArgumentBindingsJson = R"({"spell_id":"/context/get_bot_spells/spells/*/spell_id"})";
            capabilities.push_back(std::move(capability));
        }
        return capabilities;
    });
}

std::future<Protocol::Result<Protocol::Observation>> WowAdapter::Observe(Protocol::SessionContext session)
{
    return Start<Protocol::Observation>([this, session]
    {
        Json result = Json::parse(Call("observe", session));
        Epoch(result, session);
        if (Unsigned(result.at("observation").at("botGuid")) != _botGuid)
            throw BridgeError("invalid_response", "Observation belongs to another bot");
        return Protocol::Observation{session, 0, "", result.dump()};
    });
}

std::future<Protocol::Result<Protocol::ControlState>> WowAdapter::GetControl(Protocol::SessionContext session)
{
    return Start<Protocol::ControlState>([this, session]
    {
        Json result = Json::parse(Call("control/get", session));
        Epoch(result, session);
        return Control(result, session, false);
    });
}

std::future<Protocol::Result<Protocol::ControlState>> WowAdapter::AcquireControl(
    Protocol::SessionContext session, std::uint32_t ttlMs)
{
    return Start<Protocol::ControlState>([this, session, ttlMs]
    {
        Json result = Json::parse(Call("control/acquire", session, Json{{"ttl_ms", ttlMs}}.dump()));
        return Control(result, session, true);
    });
}

std::future<Protocol::Result<Protocol::ControlState>> WowAdapter::RenewControl(
    Protocol::SessionContext session, Protocol::ControlLeaseRef control, std::uint32_t ttlMs)
{
    return Start<Protocol::ControlState>([this, session, control, ttlMs]
    {
        Json params = LeaseArguments(control, session);
        params["ttl_ms"] = ttlMs;
        Json result = Json::parse(Call("control/renew", session, params.dump()));
        if (!result.at("ok").get<bool>())
            throw BridgeError("invalid_lease", "Lease renewal refused");
        auto const remaining = Unsigned(result.at("ttl_ms"));
        if (!remaining || remaining > 60000)
            throw BridgeError("invalid_response", "Invalid renewed lease TTL");
        return Protocol::ControlState{control, true, static_cast<std::uint32_t>(remaining)};
    });
}

std::future<Protocol::Result<bool>> WowAdapter::ReleaseControl(
    Protocol::SessionContext session, Protocol::ControlLeaseRef control)
{
    return Start<bool>([this, session, control]
    {
        Json result = Json::parse(Call("control/release", session, LeaseArguments(control, session).dump()));
        return result.at("ok").get<bool>();
    });
}

std::future<Protocol::Result<Protocol::EventBatch>> WowAdapter::ReadEvents(
    Protocol::SessionContext session, Protocol::ControlLeaseRef control, std::string afterCursor)
{
    return Start<Protocol::EventBatch>([this, session, control, afterCursor]
    {
        Json params = LeaseArguments(control, session);
        auto const after = Number(afterCursor);
        params["after_sequence"] = after;
        Json result = Json::parse(Call("events", session, params.dump()));
        Epoch(result, session);
        Protocol::EventBatch batch;
        batch.Session = session;
        auto const next = Unsigned(result.at("next_sequence"));
        if (next < after || !result.at("events").is_array() || result.at("events").size() > 2048)
            throw BridgeError("invalid_response", "Invalid event batch");
        std::uint64_t previous = after;
        for (auto const& item : result.at("events"))
        {
            Epoch(item, session);
            auto const sequence = Unsigned(item.at("sequence"));
            if (sequence <= previous || sequence > next || Unsigned(item.at("botGuid")) != _botGuid)
                throw BridgeError("invalid_response", "Invalid event identity or ordering");
            previous = sequence;
            batch.Events.push_back({session, std::to_string(sequence), sequence,
                item.at("type").get<std::string>(), item.at("data").dump()});
        }
        batch.NextCursor = std::to_string(next);
        return batch;
    });
}

std::future<Protocol::Result<Protocol::ActionReceipt>> WowAdapter::Submit(Protocol::ActionRequest request)
{
    return Start<Protocol::ActionReceipt>([this, request]
    {
        if (!request.RuntimeEpoch.empty())
        {
            if (request.ActionId.empty() || request.ActionId.size() > 128 || request.Skill.Version != "1" ||
                !request.MaxDurationMs || request.MaxDurationMs > 600000 || !request.GuardsJson.empty() ||
                !request.LatestStartAt.empty())
                throw BridgeError("invalid_request", "Invalid tracked gameplay request");
            Json payload = {{"epoch", request.RuntimeEpoch}, {"action_id", request.ActionId},
                {"timeout_ms", request.MaxDurationMs}};
            bool const skill = request.Skill.Name.rfind("wow.skill.", 0) == 0;
            payload[skill ? "skill" : "capability"] = skill ? request.Skill.Name.substr(10) : request.Skill.Name;
            payload[skill ? "args" : "params"] = Json::parse(request.ArgumentsJson);
            Json params = LeaseArguments(request.Control, request.Session);
            params["operation"] = skill ? "skill" : "submit";
            params["request"] = payload;
            Json result = Json::parse(Call("gameplay", request.Session, params.dump()));
            return Receipt(result, {request.ActionId, request.Session, request.RuntimeEpoch}, _botGuid);
        }
        if (request.Skill.Name != "wow.move_to" || request.Skill.Version != "1" ||
            request.ActionId.empty() || request.ActionId.size() > 128 || request.MaxDurationMs < 1 ||
            request.MaxDurationMs > 120000 || !request.GuardsJson.empty() || !request.LatestStartAt.empty())
            throw BridgeError("invalid_request", "Unsupported movement request or guard");
        Json args = Json::parse(request.ArgumentsJson);
        for (auto const& [key, value] : args.items())
        {
            (void)value;
            if (key != "target" && key != "tolerance" && key != "start_within_ms")
                throw BridgeError("invalid_request", "Unexpected movement argument");
        }
        auto const& target = args.at("target");
        if (target != "away_from_player" && target != "player")
        {
            for (char const* key : {"x", "y", "z"})
            {
                double const coordinate = target.at(key).get<double>();
                if (!std::isfinite(coordinate) || std::abs(coordinate) > 17066)
                    throw BridgeError("invalid_request", "Invalid movement coordinate");
            }
            for (char const* key : {"map_id", "instance_id"})
                if (Unsigned(target.at(key)) > std::numeric_limits<std::uint32_t>::max())
                    throw BridgeError("invalid_request", "Invalid map or instance");
        }
        double const tolerance = args.value("tolerance", 2.0);
        auto const start = args.value("start_within_ms", std::int64_t(3000));
        if (!std::isfinite(tolerance) || tolerance < 0.5 || tolerance > 5 || start < 1 || start > 5000)
            throw BridgeError("invalid_request", "Invalid movement tolerance or start deadline");
        args["action_id"] = request.ActionId;
        args["capability"] = request.Skill.Name;
        args["lease_id"] = LeaseArguments(request.Control, request.Session).at("lease_id");
        args["timeout_ms"] = request.MaxDurationMs;
        Json result = Json::parse(Call("action/submit", request.Session, args.dump()));
        return Receipt(result, {request.ActionId, request.Session}, _botGuid);
    });
}

std::future<Protocol::Result<Protocol::ActionReceipt>> WowAdapter::GetAction(Protocol::ActionRef action)
{
    return Start<Protocol::ActionReceipt>([this, action]
    {
        Json params = {{"action_id", action.ActionId}};
        std::string method = "action/get";
        if (!action.RuntimeEpoch.empty())
        {
            method = "gameplay";
            params = {{"operation", "get"}, {"request", {{"action_id", action.ActionId},
                {"epoch", action.RuntimeEpoch}}}};
        }
        Json result = Json::parse(Call(method, action.Session, params.dump()));
        return Receipt(result, action, _botGuid);
    });
}

std::future<Protocol::Result<Protocol::CancellationReceipt>> WowAdapter::Cancel(
    Protocol::ActionRef action, Protocol::ControlLeaseRef control, std::string reason)
{
    return Start<Protocol::CancellationReceipt>([this, action, control, reason]
    {
        (void)reason; // The P1 bridge exposes one explicit cancel reason.
        Json params = LeaseArguments(control, action.Session);
        params["action_id"] = action.ActionId;
        std::string method = "action/cancel";
        if (!action.RuntimeEpoch.empty())
        {
            method = "gameplay";
            params.erase("action_id");
            params["operation"] = "cancel";
            params["request"] = {{"action_id", action.ActionId}, {"epoch", action.RuntimeEpoch}};
        }
        Json result = Json::parse(Call(method, action.Session, params.dump()));
        auto const receipt = Receipt(result, action, _botGuid);
        return Protocol::CancellationReceipt{action, receipt.Status == Protocol::ActionStatus::Cancelled};
    });
}
}

namespace AgentPlayer
{
std::future<Protocol::Result<Protocol::Observation>> WowAdapter::ReadContext(Protocol::SessionContext session)
{
    return Start<Protocol::Observation>([this, session]
    {
        Json result = Json::parse(Call("context", session));
        Epoch(result, session);
        if (Unsigned(result.at("observation").at("botGuid")) != _botGuid)
            throw BridgeError("invalid_response", "Context belongs to another bot");
        result.at("context")["player_guid"] = _playerGuid;
        return Protocol::Observation{session, 0, "", result.dump()};
    });
}

std::future<Protocol::Result<bool>> WowAdapter::SendChat(Protocol::SessionContext session,
    Protocol::ControlLeaseRef control, std::string message, std::string gmStatus, std::string replyRoute)
{
    return Start<bool>([this, session, control, message, gmStatus, replyRoute]
    {
        Json params = LeaseArguments(control, session);
        params["message"] = message;
        if (!replyRoute.empty())
            params["reply_route"] = replyRoute;
        if (!gmStatus.empty())
            params["gm_status"] = gmStatus;
        return Json::parse(Call("chat/send", session, params.dump())).at("ok").get<bool>();
    });
}
}
