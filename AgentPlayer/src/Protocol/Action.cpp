// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/Protocol/Action.h"

namespace AgentPlayer::Protocol
{
bool IsTerminal(ActionStatus status)
{
    return status == ActionStatus::Succeeded || status == ActionStatus::Failed ||
        status == ActionStatus::Cancelled || status == ActionStatus::Expired;
}

std::string_view ToString(ActionStatus status)
{
    switch (status)
    {
        case ActionStatus::Accepted: return "accepted";
        case ActionStatus::Running: return "running";
        case ActionStatus::Succeeded: return "succeeded";
        case ActionStatus::Failed: return "failed";
        case ActionStatus::Cancelled: return "cancelled";
        case ActionStatus::Expired: return "expired";
        case ActionStatus::Unknown: return "unknown";
    }

    return "invalid";
}
}
