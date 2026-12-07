// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PORTS_IGAMEADAPTER_H
#define AGENTPLAYER_PORTS_IGAMEADAPTER_H

#include "AgentPlayer/Protocol/Action.h"
#include "AgentPlayer/Protocol/Control.h"
#include "AgentPlayer/Protocol/Observation.h"
#include <cstdint>
#include <future>
#include <string>
#include <vector>

namespace AgentPlayer
{
// Port for one game instance. Futures own their in-flight work; keep the adapter alive until they finish.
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
    virtual std::future<Protocol::Result<Protocol::Observation>> ReadContext(
        Protocol::SessionContext session) = 0;
    virtual std::future<Protocol::Result<bool>> SendChat(Protocol::SessionContext session,
        Protocol::ControlLeaseRef control, std::string message, std::string gmStatus = {},
        std::string replyRoute = {}) = 0;
    virtual std::future<Protocol::Result<Protocol::ControlState>> GetControl(
        Protocol::SessionContext session) = 0;
    virtual std::future<Protocol::Result<Protocol::ControlState>> AcquireControl(
        Protocol::SessionContext session, std::uint32_t ttlMs) = 0;
    virtual std::future<Protocol::Result<Protocol::ControlState>> RenewControl(
        Protocol::SessionContext session, Protocol::ControlLeaseRef control, std::uint32_t ttlMs) = 0;
    virtual std::future<Protocol::Result<bool>> ReleaseControl(
        Protocol::SessionContext session, Protocol::ControlLeaseRef control) = 0;
    virtual std::future<Protocol::Result<Protocol::EventBatch>> ReadEvents(
        Protocol::SessionContext session, Protocol::ControlLeaseRef control, std::string afterCursor) = 0;
    virtual std::future<Protocol::Result<Protocol::ActionReceipt>> Submit(
        Protocol::ActionRequest request) = 0;
    virtual std::future<Protocol::Result<Protocol::ActionReceipt>> GetAction(
        Protocol::ActionRef action) = 0;
    virtual std::future<Protocol::Result<Protocol::CancellationReceipt>> Cancel(
        Protocol::ActionRef action, Protocol::ControlLeaseRef control, std::string reason) = 0;
};
}

#endif
