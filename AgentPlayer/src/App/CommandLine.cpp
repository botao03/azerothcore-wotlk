// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/App/CommandLine.h"
#include "AgentPlayer/App/BridgeCommand.h"
#include "AgentPlayer/Version.h"
#include <ostream>
#include <string_view>

namespace AgentPlayer
{
int RunCommandLine(int argc, char const* const* argv, ApplicationRole role, std::ostream& output, std::ostream& errors)
{
    std::string_view const name = role == ApplicationRole::Core ? "agentplayer-core" : "agentplayer-adapter";
    if (argc > 1 && std::string_view(argv[1]).rfind("-", 0) != 0)
        return RunBridgeCommand(argc, argv, output, errors);
    if (argc > 2)
    {
        errors << "Expected one option. Use --help for usage.\n";
        return 2;
    }

    std::string_view const option = argc == 2 ? argv[1] : "--help";
    if (option == "--help" || option == "-h")
    {
        output << "Usage: " << name << " [--help | --version | --describe]\n"
            << "WoW bridge commands (both entry points run the same local worker):\n";
        PrintBridgeUsage(output);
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
            << "stage=p2-managed-tasks\n"
            << "feature=account-companions-v1\n"
            << "protocol=" << ProtocolVersion << "\n"
            << "network=http-jsonrpc-on-command\n"
            << "persistence=atomic-action-and-session-journal\n"
            << "model_provider=available-on-serve\n"
            << "game_adapters=wow-synthiq-agent/0.1+gameplay/1\n";
        return 0;
    }

    errors << "Unknown option. Use --help for usage.\n";
    return 2;
}
}
