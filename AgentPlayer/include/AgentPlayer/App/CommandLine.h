// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_APP_COMMANDLINE_H
#define AGENTPLAYER_APP_COMMANDLINE_H

#include <iosfwd>

namespace AgentPlayer
{
enum class ApplicationRole
{
    Core,
    AdapterWorker
};

int RunCommandLine(int argc, char const* const* argv, ApplicationRole role, std::ostream& output, std::ostream& errors);
}

#endif
