// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PORTS_IGAMEADAPTER_H
#define AGENTPLAYER_PORTS_IGAMEADAPTER_H

#include "AgentPlayer/Protocol/Action.h"
#include "AgentPlayer/Protocol/Observation.h"
#include <cstdint>
#include <future>
#include <string>
#include <vector>

namespace AgentPlayer
{
// Initial port for one game instance; network/session/lease operations are follow-up work.
// Implementations must not block the runtime owner while waiting for game or network I/O.
class IGameAdapter
{
public:
    virtual ~IGameAdapter() = default;

    virtual std::future<Protocol::Result<Protocol::SessionDescription>> Describe(
        Protocol::SessionContext session) = 0;
    virtual std::future<Protocol::Result<std::vector<Protocol::Capability>>> ListCapabilities(
        Protocol::SessionContext session) = 0;
    virtual std::future<Protocol::Result<Protocol::Observation>> Observe(
        Protocol::SessionContext session) = 0;
    virtual std::future<Protocol::Result<Protocol::EventBatch>> ReadEvents(
        Protocol::SessionContext session, std::string afterCursor, std::uint32_t limit) = 0;
    virtual std::future<Protocol::Result<Protocol::ActionReceipt>> Submit(
        Protocol::ActionRequest request) = 0;
    virtual std::future<Protocol::Result<Protocol::ActionReceipt>> GetAction(
        Protocol::ActionRef action) = 0;
    virtual std::future<Protocol::Result<Protocol::CancellationReceipt>> Cancel(
        Protocol::ActionRef action, std::string reason) = 0;
};
}

#endif
