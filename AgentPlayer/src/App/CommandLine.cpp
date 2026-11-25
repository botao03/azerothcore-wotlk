// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/App/CommandLine.h"
#include "AgentPlayer/Version.h"
#include <ostream>
#include <string_view>

namespace AgentPlayer
{
int RunCommandLine(int argc, char const* const* argv, ApplicationRole role, std::ostream& output, std::ostream& errors)
{
    std::string_view const name = role == ApplicationRole::Core ? "agentplayer-core" : "agentplayer-adapter";
    if (argc > 2)
    {
        errors << "Expected one option. Use --help for usage.\n";
        return 2;
    }

    std::string_view const option = argc == 2 ? argv[1] : "--help";
    if (option == "--help" || option == "-h")
    {
        output << "Usage: " << name << " [--help | --version | --describe]\n"
            << "Bootstrap only: no server is started and no game connection is opened.\n";
        return 0;
    }

    if (option == "--version")
    {
        output << "AgentPlayer " << ProjectVersion << " (" << ProtocolVersion << ")\n";
        return 0;
    }

    if (option == "--describe")
    {
        output << "application=" << name << "\n"
            << "stage=bootstrap\n"
            << "protocol=" << ProtocolVersion << "\n"
            << "network=not_configured\n"
            << "persistence=not_configured\n"
            << "model_provider=not_configured\n"
            << "game_adapters=not_configured\n";
        return 0;
    }

    errors << "Unknown option. Use --help for usage.\n";
    return 2;
}
}
