// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PROTOCOL_OBSERVATION_H
#define AGENTPLAYER_PROTOCOL_OBSERVATION_H

#include "AgentPlayer/Protocol/Session.h"
#include <cstdint>
#include <string>
#include <vector>

namespace AgentPlayer::Protocol
{
struct Observation
{
    SessionContext Session;
    std::uint64_t Revision = 0;
    std::string EventCursor;
    std::string VisibleStateJson;
};

struct GameEvent
{
    SessionContext Session;
    std::string Id;
    std::uint64_t Sequence = 0;
    std::string Type;
    std::string PayloadJson;
};

struct EventBatch
{
    SessionContext Session;
    std::vector<GameEvent> Events;
    std::string NextCursor;
    bool Gap = false;
};
}

#endif
