// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PROTOCOL_RESULT_H
#define AGENTPLAYER_PROTOCOL_RESULT_H

#include <string>
#include <variant>

namespace AgentPlayer::Protocol
{
struct Error
{
    std::string Code;
    std::string Message;
};

template <typename T>
using Result = std::variant<T, Error>;
}

#endif
