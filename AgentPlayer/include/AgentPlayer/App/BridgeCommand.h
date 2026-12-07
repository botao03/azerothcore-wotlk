// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_APP_BRIDGECOMMAND_H
#define AGENTPLAYER_APP_BRIDGECOMMAND_H

#include <iosfwd>

namespace AgentPlayer
{
int RunBridgeCommand(int argc, char const* const* argv, std::ostream& output, std::ostream& errors);
void PrintBridgeUsage(std::ostream& output);
}

#endif
