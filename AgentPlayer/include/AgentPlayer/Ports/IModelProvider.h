// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PORTS_IMODELPROVIDER_H
#define AGENTPLAYER_PORTS_IMODELPROVIDER_H

#include "AgentPlayer/Protocol/Result.h"
#include <cstdint>
#include <future>
#include <string>

namespace AgentPlayer
{
struct ModelRequest
{
    std::string RequestId;
    std::string AIPlayerId;
    std::string BindingId;
    std::string MessagesJson;
    std::string OutputSchemaJson;
    std::uint32_t MaxOutputTokens = 0;
};

struct ModelResponse
{
    std::string Content;
    std::uint64_t InputTokens = 0;
    std::uint64_t OutputTokens = 0;
    std::uint64_t ReasoningTokens = 0;
    std::uint64_t DurationMs = 0;
};

class IModelProvider
{
public:
    virtual ~IModelProvider() = default;
    virtual std::future<Protocol::Result<ModelResponse>> Complete(ModelRequest request) = 0;
};
}

#endif
