// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_ADAPTERS_WOWADAPTER_H
#define AGENTPLAYER_ADAPTERS_WOWADAPTER_H

#include "AgentPlayer/Adapters/JsonRpcTransport.h"
#include "AgentPlayer/Ports/IGameAdapter.h"
#include <memory>
#include <mutex>

namespace AgentPlayer
{
// One configured human/bot binding. Numeric game IDs never enter the generic executor.
class WowAdapter final : public IGameAdapter
{
public:
    WowAdapter(std::shared_ptr<IJsonRpcTransport> transport, std::uint64_t botGuid, std::uint64_t playerGuid);
    std::future<Protocol::Result<Protocol::SessionDescription>> Describe(Protocol::SessionContext session) override;
    std::future<Protocol::Result<std::vector<Protocol::Capability>>> ListCapabilities(
        Protocol::SessionContext session) override;
    std::future<Protocol::Result<Protocol::Observation>> Observe(Protocol::SessionContext session) override;
    std::future<Protocol::Result<Protocol::Observation>> ReadContext(Protocol::SessionContext session) override;
    std::future<Protocol::Result<bool>> SendChat(Protocol::SessionContext session,
        Protocol::ControlLeaseRef control, std::string message, std::string gmStatus = {},
        std::string replyRoute = {}) override;
    std::future<Protocol::Result<Protocol::ControlState>> GetControl(Protocol::SessionContext session) override;
    std::future<Protocol::Result<Protocol::ControlState>> AcquireControl(
        Protocol::SessionContext session, std::uint32_t ttlMs) override;
    std::future<Protocol::Result<Protocol::ControlState>> RenewControl(
        Protocol::SessionContext session, Protocol::ControlLeaseRef control, std::uint32_t ttlMs) override;
    std::future<Protocol::Result<bool>> ReleaseControl(
        Protocol::SessionContext session, Protocol::ControlLeaseRef control) override;
    std::future<Protocol::Result<Protocol::EventBatch>> ReadEvents(
        Protocol::SessionContext session, Protocol::ControlLeaseRef control, std::string afterCursor) override;
    std::future<Protocol::Result<Protocol::ActionReceipt>> Submit(Protocol::ActionRequest request) override;
    std::future<Protocol::Result<Protocol::ActionReceipt>> GetAction(Protocol::ActionRef action) override;
    std::future<Protocol::Result<Protocol::CancellationReceipt>> Cancel(
        Protocol::ActionRef action, Protocol::ControlLeaseRef control, std::string reason) override;

private:
    template <typename T, typename F> std::future<Protocol::Result<T>> Start(F operation)
    {
        return std::async(std::launch::async, [this, operation = std::move(operation)]() mutable -> Protocol::Result<T>
        {
            std::lock_guard<std::mutex> lock(_mutex);
            try
            {
                return operation();
            }
            catch (BridgeError const& error)
            {
                return Protocol::Error{error.Code, error.what()};
            }
            catch (std::exception const&)
            {
                return Protocol::Error{"invalid_response", "Malformed or incompatible bridge data"};
            }
        });
    }

    std::string Call(std::string const& method, Protocol::SessionContext const& session,
        std::string const& arguments = "{}");
    std::shared_ptr<IJsonRpcTransport> _transport;
    std::uint64_t _botGuid;
    std::uint64_t _playerGuid;
    std::uint64_t _requestId = 0;
    std::mutex _mutex;
};
}

#endif
