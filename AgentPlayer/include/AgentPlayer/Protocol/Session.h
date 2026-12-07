// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PROTOCOL_SESSION_H
#define AGENTPLAYER_PROTOCOL_SESSION_H

#include <string>

namespace AgentPlayer::Protocol
{
enum class ClockMode
{
    Realtime,
    TurnBased,
    Hybrid
};

struct SessionContext
{
    std::string SessionId;
    std::string BindingId;
    std::string GameId;
    std::string GameInstanceId;
    std::string ActorRef;
    std::string WorldEpoch;

    bool operator==(SessionContext const&) const = default;
};

struct SessionDescription
{
    SessionContext Context;
    std::string ProtocolVersion;
    std::string AdapterVersion;
    std::string GameRuleset;
    ClockMode Clock = ClockMode::Realtime;
    std::string EventCursor;
};
}

#endif
