// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/App/BridgeCommand.h"
#include "AgentPlayer/Adapters/WowAdapter.h"
#include "AgentPlayer/Adapters/ChatModelProvider.h"
#include "AgentPlayer/Planning/TaskPlanner.h"
#include "AgentPlayer/Runtime/ManagedSession.h"
#include "AgentPlayer/Runtime/ActionExecutor.h"
#include <nlohmann/json.hpp>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <ostream>
#include <string_view>

namespace AgentPlayer
{
namespace
{
using Json = nlohmann::json;
volatile std::sig_atomic_t Interrupted = 0;

void Interrupt(int) { Interrupted = 1; }

class SignalScope
{
public:
    SignalScope()
    {
        Interrupted = 0;
        _previous = std::signal(SIGINT, Interrupt);
        _terminate = std::signal(SIGTERM, Interrupt);
    }
    ~SignalScope()
    {
        std::signal(SIGINT, _previous);
        std::signal(SIGTERM, _terminate);
    }
private:
    using Handler = void (*)(int);
    Handler _previous;
    Handler _terminate;
};

Json ReadJson(std::string const& path, std::uintmax_t maxBytes = 1024 * 1024)
{
    if (std::filesystem::file_size(path) > maxBytes)
        throw BridgeError("invalid_config", "Input file is too large");
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw BridgeError("invalid_config", "Cannot read input file");
    auto value = Json::parse(input);
    if (!value.is_object())
        throw BridgeError("invalid_config", "Input must be a JSON object");
    return value;
}

std::uint64_t PositiveId(Json const& value)
{
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() == 0)
        throw BridgeError("invalid_config", "Bot and player GUIDs must be positive unsigned integers");
    return value.get<std::uint64_t>();
}

template <typename T> T Require(Protocol::Result<T> result)
{
    if (auto const* error = std::get_if<Protocol::Error>(&result))
        throw BridgeError(error->Code, error->Message);
    return std::get<T>(std::move(result));
}

Protocol::ActionRequest Movement(Json const& value, Protocol::SessionContext const& session)
{
    for (auto const& [key, unused] : value.items())
    {
        (void)unused;
        if (key != "action_id" && key != "target" && key != "tolerance" &&
            key != "start_within_ms" && key != "timeout_ms")
            throw BridgeError("invalid_request", "Unexpected field in movement file");
    }
    Protocol::ActionRequest request;
    request.ActionId = value.at("action_id").get<std::string>();
    if (request.ActionId.empty() || request.ActionId.size() > 128 ||
        request.ActionId.find_first_of("\r\n\t") != std::string::npos)
        throw BridgeError("invalid_request", "Action ID must contain 1–128 characters without control whitespace");
    auto const timeout = value.value("timeout_ms", std::int64_t(30000));
    auto const start = value.value("start_within_ms", std::int64_t(3000));
    double const tolerance = value.value("tolerance", 2.0);
    if (timeout < 1 || timeout > 120000 || start < 1 || start > 5000 ||
        !std::isfinite(tolerance) || tolerance < 0.5 || tolerance > 5)
        throw BridgeError("invalid_request", "Invalid timeout, start deadline or tolerance");
    auto const& target = value.at("target");
    for (char const* key : {"map_id", "instance_id"})
        if (!target.at(key).is_number_unsigned() || target.at(key).get<std::uint64_t>() > UINT32_MAX)
            throw BridgeError("invalid_request", "Map and instance must be unsigned 32-bit integers");
    for (char const* key : {"x", "y", "z"})
    {
        double const coordinate = target.at(key).get<double>();
        if (!std::isfinite(coordinate) || std::abs(coordinate) > 17066)
            throw BridgeError("invalid_request", "Invalid destination coordinate");
    }
    request.RequestId = request.ActionId;
    request.Session = session;
    request.Skill = {"wow.move_to", "1"};
    request.MaxDurationMs = static_cast<std::uint64_t>(timeout);
    request.ArgumentsJson = Json{{"target", target}, {"tolerance", tolerance}, {"start_within_ms", start}}.dump();
    return request;
}
}

void PrintBridgeUsage(std::ostream& output)
{
    output << "  observe --config FILE\n"
        << "  inspect --journal FILE (saved state only; no connection required)\n"
        << "  move|task --config FILE --journal FILE --request FILE\n"
        << "  serve --config FILE --journal FILE (managed chat; requires model configuration)\n"
        << "  status|resume|cancel --config FILE --journal FILE\n"
        << "Set AGENTPLAYER_MCP_TOKEN in the environment. Ctrl+C records and requests cancellation.\n"
        << "status reconciles once; resume waits for a verified result; cancel persists cancellation intent.\n";
}

int RunBridgeCommand(int argc, char const* const* argv, std::ostream& output, std::ostream& errors)
{
    try
    {
        std::string const command = argv[1];
        if (command != "observe" && command != "move" && command != "task" && command != "serve" &&
            command != "inspect" && command != "status" && command != "resume" && command != "cancel")
            throw BridgeError("usage", "Unknown command; use --help");
        std::map<std::string, std::string> options;
        for (int i = 2; i < argc; i += 2)
        {
            std::string const key = argv[i];
            if (i + 1 >= argc || (key != "--config" && key != "--journal" && key != "--request") ||
                !options.emplace(key, argv[i + 1]).second)
                throw BridgeError("usage", "Expected unique --config/--journal/--request FILE options");
        }
        if (command == "inspect")
        {
            if (options.size() != 1 || !options.count("--journal"))
                throw BridgeError("usage", "inspect requires only --journal FILE");
            Json const saved = ReadJson(options.at("--journal"), 4 * 1024 * 1024);
            bool const managed = saved.value("kind", std::string{}) == "managed_session";
            Json const task = managed ? saved.at("task") : saved;
            Json summary = {{"saved_state_only", true}, {"phase", saved.at("phase")}};
            if (managed && saved.contains("last_model_metrics"))
                summary["last_model_metrics"] = saved.at("last_model_metrics");
            if (!task.is_null())
                for (auto const* key : {"action_id", "goal", "task", "status", "capability", "completed", "goals",
                    "step", "steps", "failure"})
                    if (task.contains(key))
                        summary[key] = task.at(key);
            output << summary.dump(2) << '\n';
            return 0;
        }
        bool const newTask = command == "move" || command == "task";
        if (!options.count("--config") || (command != "observe" && !options.count("--journal")) ||
            (newTask && !options.count("--request")) ||
            (!newTask && options.count("--request")) || (command == "observe" && options.count("--journal")))
            throw BridgeError("usage", "Missing or inapplicable command options; use --help");
        Json const config = ReadJson(options.at("--config"));
        char const* token = std::getenv("AGENTPLAYER_MCP_TOKEN");
        if (!token || !*token)
            throw BridgeError("invalid_config", "Set AGENTPLAYER_MCP_TOKEN before connecting");
        auto const bot = PositiveId(config.at("bot_guid"));
        auto const player = PositiveId(config.at("player_guid"));
        Protocol::SessionContext session;
        session.BindingId = config.at("binding_id");
        session.GameId = "wow";
        session.GameInstanceId = config.at("game_instance_id");
        session.ActorRef = std::to_string(bot);
        WowAdapter adapter(MakeHttpTransport(config.at("endpoint"), token,
            config.value("http_timeout_ms", 4000u)), bot, player);
        SignalScope const signals;
        if (command == "serve")
        {
            auto const& modelConfig = config.at("model");
            std::string const tokenName = modelConfig.value("token_env", std::string("AGENTPLAYER_MODEL_TOKEN"));
            char const* modelToken = std::getenv(tokenName.c_str());
            if (!modelToken || !*modelToken)
                throw BridgeError("invalid_config", "Set the configured model-token environment variable");
            std::string const modelName = modelConfig.at("name");
            std::optional<bool> enableThinking;
            if (modelConfig.contains("enable_thinking"))
            {
                if (!modelConfig.at("enable_thinking").is_null())
                    enableThinking = modelConfig.at("enable_thinking").get<bool>();
            }
            else if (modelName.rfind("qwen", 0) == 0)
                enableThinking = false;
            ChatModelProvider provider(MakeHttpTransport(modelConfig.at("endpoint"), modelToken,
                modelConfig.value("timeout_ms", 10000u)), modelName, enableThinking);
            auto const allowed = config.at("managed_capabilities").get<std::vector<std::string>>();
            if (allowed.empty() || allowed.size() > 64)
                throw BridgeError("invalid_config", "Configure 1–64 managed capabilities explicitly");
            auto journal = OpenTextJournal(options.at("--journal"));
            std::unique_ptr<IAccountMemory> memory;
            if (config.contains("account_memory"))
            {
                auto const& settings = config.at("account_memory");
                auto const description = Require(adapter.Describe(session).get());
                auto const observation = Require(adapter.Observe(description.Context).get());
                auto identity = Json::parse(observation.VisibleStateJson);
                if (!identity.contains("human_account_id"))
                {
                    // Older bridges report the authorized account only in the full gameplay context.
                    auto const context = Require(adapter.ReadContext(description.Context).get());
                    identity = Json::parse(context.VisibleStateJson).at("context");
                }
                if (identity.at("human_account_id") != settings.at("account_id"))
                    throw BridgeError("binding_mismatch", "Account memory must belong to the authorized human");
                memory = OpenAccountMemory(settings.at("path").get<std::string>(), settings.at("key"),
                    std::to_string(player), std::to_string(bot));
            }
            ManagedSession managed(adapter, provider, *journal, allowed, memory.get());
            managed.Start(session);
            output << "Managed session listening; only this binding is controlled.\n" << std::flush;
            return managed.Run([] { return Interrupted != 0; }, output);
        }
        if (command == "observe" || newTask)
        {
            auto const description = Require(adapter.Describe(session).get());
            session = description.Context;
            if (command == "observe")
            {
                auto const capabilities = Require(adapter.ListCapabilities(session).get());
                auto const observation = Require(adapter.Observe(session).get());
                output << "protocol=" << description.ProtocolVersion << " epoch=" << session.WorldEpoch << '\n';
                for (auto const& item : capabilities)
                    output << "capability=" << item.Reference.Name << " version=" << item.Reference.Version << '\n';
                output << observation.VisibleStateJson << '\n';
                return 0;
            }
            auto const input = ReadJson(options.at("--request"));
            auto request = command == "move" ? Movement(input, session) :
                *TaskPlanner::Validate(Json{{"kind", "action"}, {"capability", input.at("capability")},
                    {"arguments", input.at("arguments")}, {"timeout_ms", input.value("timeout_ms", 180000)}}.dump(),
                    session, Require(adapter.ListCapabilities(session).get()), input.at("action_id")).Action;
            auto journal = OpenActionJournal(options.at("--journal"));
            ActionExecutor executor(adapter, *journal);
            if (Interrupted)
                return 1;
            executor.Begin(std::move(request), description.EventCursor, [] { return Interrupted != 0; });
            return executor.Run([] { return Interrupted != 0; }, output);
        }
        Json const envelope = ReadJson(options.at("--journal"), 4 * 1024 * 1024);
        if (envelope.value("kind", std::string{}) == "managed_session")
        {
            if (command == "resume")
                throw BridgeError("usage", "Resume a healthy managed session with serve and its existing journal");
            auto journal = OpenTextJournal(options.at("--journal"));
            auto const task = ReconcileManagedTask(adapter, *journal, session, command == "cancel");
            if (!task)
            {
                output << "No saved managed task.\n";
                return 0;
            }
            output << "task=" << ToString(task->Task) << " status=" << Protocol::ToString(task->Receipt.Status)
                << " progress=" << task->Receipt.CompletedGoals << "/" << task->Receipt.TotalGoals << '\n';
            return task->Receipt.Status == Protocol::ActionStatus::Unknown ? 3 : 0;
        }
        auto journal = OpenActionJournal(options.at("--journal"));
        auto const checkpoint = journal->Load();
        if (!checkpoint)
            throw BridgeError("journal_missing", "No saved action in this journal");
        auto const& saved = checkpoint->Request.Session;
        if (saved.BindingId != session.BindingId || saved.GameId != session.GameId ||
            saved.GameInstanceId != session.GameInstanceId || saved.ActorRef != session.ActorRef)
            throw BridgeError("binding_mismatch", "Journal belongs to another game binding");
        ActionExecutor executor(adapter, *journal);
        if (command == "status")
        {
            auto const current = executor.Reconcile();
            output << "action=" << current.Request.ActionId << " status=" << Protocol::ToString(current.Receipt.Status)
                << " phase=" << current.Phase << " task=" << ToString(current.Task)
                << " progress=" << current.Receipt.CompletedGoals << "/" << current.Receipt.TotalGoals
                << " released=" << current.Released << '\n';
            if (current.Receipt.Failure)
                output << "reason=" << current.Receipt.Failure->Code << '\n';
            if (!current.Receipt.EvidenceJson.empty())
                output << "evidence=" << current.Receipt.EvidenceJson << '\n';
            if (!current.LastObservationJson.empty())
                output << "observation=" << current.LastObservationJson << '\n';
            return current.Receipt.Status == Protocol::ActionStatus::Unknown ? 3 : 0;
        }
        if (command == "cancel")
            executor.Reconcile(true);
        return executor.Run([] { return Interrupted != 0; }, output);
    }
    catch (BridgeError const& error)
    {
        errors << error.Code << ": " << error.what() << '\n';
        return error.Code == "usage" || error.Code == "invalid_config" ? 2 : 3;
    }
    catch (std::exception const&)
    {
        // Do not print parsing/transport exceptions that might quote credentials or local file contents.
        errors << "Invalid input or local state; no automatic replay. Check configuration and journal.\n";
        return 2;
    }
}
}
