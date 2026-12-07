// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PROTOCOL_CAPABILITY_H
#define AGENTPLAYER_PROTOCOL_CAPABILITY_H

#include <string>
#include <vector>

namespace AgentPlayer::Protocol
{
enum class CancellationMode
{
    Unsupported,
    BeforeStart,
    Cooperative
};

enum class RetryPolicy
{
    NotRetryable,
    ReadSafe,
    Deduplicated,
    ReconcileRequired
};

struct CapabilityRef
{
    std::string Name;
    std::string Version;
};

// JSON remains opaque until the transport/schema-validation boundary is implemented.
struct Capability
{
    CapabilityRef Reference;
    std::string Description;
    std::string InputSchemaJson;
    std::string ResultSchemaJson;
    std::vector<std::string> Resources;
    CancellationMode Cancellation = CancellationMode::Unsupported;
    RetryPolicy Retry = RetryPolicy::NotRetryable;
    std::string RuntimeEpoch = {};
    std::string ArgumentBindingsJson = "{}";
};
}

#endif
