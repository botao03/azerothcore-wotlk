// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PROTOCOL_CONTROL_H
#define AGENTPLAYER_PROTOCOL_CONTROL_H

#include "AgentPlayer/Protocol/Action.h"
#include <cstdint>

namespace AgentPlayer::Protocol
{
struct ControlState
{
    ControlLeaseRef Reference;
    bool Managed = false;
    std::uint32_t RemainingMs = 0;
};
}

#endif
