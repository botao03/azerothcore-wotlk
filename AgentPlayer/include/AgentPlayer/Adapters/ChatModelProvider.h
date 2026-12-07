// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_ADAPTERS_CHATMODELPROVIDER_H
#define AGENTPLAYER_ADAPTERS_CHATMODELPROVIDER_H

#include "AgentPlayer/Adapters/JsonRpcTransport.h"
#include "AgentPlayer/Ports/IModelProvider.h"
#include <optional>

namespace AgentPlayer
{
class ChatModelProvider final : public IModelProvider
{
public:
    ChatModelProvider(std::shared_ptr<IJsonRpcTransport> transport, std::string model,
        std::optional<bool> enableThinking = std::nullopt);
    std::future<Protocol::Result<ModelResponse>> Complete(ModelRequest request) override;
private:
    std::shared_ptr<IJsonRpcTransport> _transport;
    std::string _model;
    std::optional<bool> _enableThinking;
};
}

#endif
