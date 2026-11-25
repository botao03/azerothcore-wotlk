// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_CORE_IDENTITY_H
#define AGENTPLAYER_CORE_IDENTITY_H

#include <string>
#include <vector>

namespace AgentPlayer
{
enum class ControlMode
{
    Native,
    Social,
    Assist,
    Autonomous
};

struct Persona
{
    std::string Language;
    std::string CommunicationStyle;
    std::vector<std::string> Interests;
};

struct AIPlayer
{
    std::string Id;
    std::string DisplayName;
    Persona Personality;
};

struct Binding
{
    std::string Id;
    std::string AIPlayerId;
    std::string GameId;
    std::string GameInstanceId;
    std::string ActorRef;
    ControlMode Mode = ControlMode::Native;
};
}

#endif
