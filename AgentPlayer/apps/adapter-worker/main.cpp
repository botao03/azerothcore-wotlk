// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/App/CommandLine.h"
#include <iostream>

int main(int argc, char** argv)
{
    return AgentPlayer::RunCommandLine(argc, argv, AgentPlayer::ApplicationRole::AdapterWorker, std::cout, std::cerr);
}
