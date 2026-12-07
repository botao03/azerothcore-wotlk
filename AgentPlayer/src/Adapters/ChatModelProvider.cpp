// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/Adapters/ChatModelProvider.h"
#include <nlohmann/json.hpp>
#include <chrono>

namespace AgentPlayer
{
ChatModelProvider::ChatModelProvider(std::shared_ptr<IJsonRpcTransport> transport, std::string model,
    std::optional<bool> enableThinking)
    : _transport(std::move(transport)), _model(std::move(model)), _enableThinking(enableThinking)
{
    if (!_transport || _model.empty())
        throw BridgeError("invalid_config", "Model provider requires an endpoint and model name");
}

std::future<Protocol::Result<ModelResponse>> ChatModelProvider::Complete(ModelRequest request)
{
    // Capture values, not this: shutdown may outlive a pending, bounded provider call.
    return std::async(std::launch::async,
        [transport = _transport, model = _model, enableThinking = _enableThinking, request]()
            -> Protocol::Result<ModelResponse>
    {
        try
        {
            using Json = nlohmann::json;
            Json body = {{"model", model}, {"messages", Json::parse(request.MessagesJson)}, {"stream", false},
                {"temperature", 0}, {"max_tokens", request.MaxOutputTokens},
                {"tools", Json::array({{{"type", "function"}, {"function", {{"name", "propose_task"},
                    {"description", "Propose one game action or chat reply. Actions must name a capability and "
                        "its nested arguments. Do not claim execution."},
                    {"parameters", Json::parse(request.OutputSchemaJson)}}}}})},
                {"tool_choice", {{"type", "function"}, {"function", {{"name", "propose_task"}}}}}};
            if (enableThinking.has_value())
                body["enable_thinking"] = *enableThinking;
            auto const started = std::chrono::steady_clock::now();
            Json result = Json::parse(transport->Exchange(body.dump()));
            auto const duration = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started).count();
            auto const& choice = result.at("choices").at(0);
            if (choice.value("finish_reason", std::string{}) == "length")
                throw BridgeError("invalid_plan", "Model response reached the output limit before completion");
            if (!choice.at("message").contains("tool_calls"))
                throw BridgeError("invalid_plan", "Model response omitted the required task tool call");
            auto const& calls = choice.at("message").at("tool_calls");
            if (!calls.is_array() || calls.size() != 1 || calls.at(0).at("function").at("name") != "propose_task")
                throw BridgeError("invalid_plan", "Model must propose exactly one structured task");
            std::string const content = calls.at(0).at("function").at("arguments");
            auto const usage = result.value("usage", Json::object());
            auto const details = usage.value("completion_tokens_details", Json::object());
            return ModelResponse{content, usage.value("prompt_tokens", std::uint64_t(0)),
                usage.value("completion_tokens", std::uint64_t(0)),
                details.is_object() ? details.value("reasoning_tokens", std::uint64_t(0)) : 0,
                static_cast<std::uint64_t>(duration)};
        }
        catch (BridgeError const& error)
        {
            return Protocol::Error{error.Code, error.what()};
        }
        catch (std::exception const&)
        {
            return Protocol::Error{"invalid_plan", "The model did not return a valid structured task"};
        }
    });
}
}
