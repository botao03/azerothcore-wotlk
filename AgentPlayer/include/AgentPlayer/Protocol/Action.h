// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PROTOCOL_ACTION_H
#define AGENTPLAYER_PROTOCOL_ACTION_H

#include "AgentPlayer/Protocol/Capability.h"
#include "AgentPlayer/Protocol/Result.h"
#include "AgentPlayer/Protocol/Session.h"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace AgentPlayer::Protocol
{
enum class ActionStatus
{
    Accepted,
    Running,
    Succeeded,
    Failed,
    Cancelled,
    Expired,
    Unknown
};

struct ControlLeaseRef
{
    std::string LeaseId;
    std::string FenceToken;
};

struct PlanRef
{
    std::string Id;
    std::uint64_t Revision = 0;
    std::string TaskId;
};

struct ActionRequest
{
    std::string RequestId;
    std::string ActionId;
    SessionContext Session;
    PlanRef Plan;
    ControlLeaseRef Control;
    CapabilityRef Skill;
    std::string ArgumentsJson;
    std::string GuardsJson;
    std::string LatestStartAt;
    std::uint64_t MaxDurationMs = 0;
    std::string RuntimeEpoch = {};
};

struct ActionRef
{
    std::string ActionId;
    SessionContext Session;
    std::string RuntimeEpoch = {};
};

struct ActionReceipt
{
    ActionRef Reference;
    ActionStatus Status = ActionStatus::Unknown;
    std::uint64_t Revision = 0;
    std::string EvidenceJson;
    std::string EffectsJson;
    std::optional<Error> Failure;
    std::uint64_t CompletedGoals = 0;
    std::uint64_t TotalGoals = 0;
    std::uint64_t CurrentStep = 0;
    std::uint64_t TotalSteps = 0;
};

struct CancellationReceipt
{
    ActionRef Reference;
    bool Requested = false;
};

bool IsTerminal(ActionStatus status);
std::string_view ToString(ActionStatus status);
}

#endif
