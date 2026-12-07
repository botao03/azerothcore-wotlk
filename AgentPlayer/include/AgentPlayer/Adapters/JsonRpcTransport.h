// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_ADAPTERS_JSONRPCTRANSPORT_H
#define AGENTPLAYER_ADAPTERS_JSONRPCTRANSPORT_H

#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace AgentPlayer
{
class BridgeError : public std::runtime_error
{
public:
    BridgeError(std::string code, std::string message)
        : std::runtime_error(std::move(message)), Code(std::move(code)) { }
    std::string Code;
};

// A transport failure leaves mutations indeterminate. Implementations must never retry POST automatically.
class IJsonRpcTransport
{
public:
    virtual ~IJsonRpcTransport() = default;
    virtual std::string Exchange(std::string const& request) = 0;
};

std::shared_ptr<IJsonRpcTransport> MakeHttpTransport(std::string endpoint, std::string bearerToken,
    unsigned timeoutMs = 4000);
}

#endif
