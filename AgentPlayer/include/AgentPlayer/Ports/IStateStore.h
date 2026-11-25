// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PORTS_ISTATESTORE_H
#define AGENTPLAYER_PORTS_ISTATESTORE_H

#include "AgentPlayer/Protocol/Result.h"
#include <cstdint>
#include <future>
#include <optional>
#include <string>

namespace AgentPlayer
{
struct Checkpoint
{
    std::string AIPlayerId;
    std::string BindingId;
    std::uint64_t Revision = 0;
    std::string PayloadJson;
};

// Initial persistence boundary; transactional task/outbox operations remain to be designed.
class IStateStore
{
public:
    virtual ~IStateStore() = default;
    virtual std::future<Protocol::Result<std::optional<Checkpoint>>> Load(
        std::string aiPlayerId, std::string bindingId) = 0;
    virtual std::future<Protocol::Result<Checkpoint>> Save(
        Checkpoint checkpoint, std::uint64_t expectedRevision) = 0;
};
}

#endif
