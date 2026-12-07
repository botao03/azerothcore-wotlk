// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_PLANNING_TASKPLANNER_H
#define AGENTPLAYER_PLANNING_TASKPLANNER_H

#include "AgentPlayer/Ports/IModelProvider.h"
#include "AgentPlayer/Protocol/Action.h"
#include <optional>
#include <string_view>
#include <vector>

namespace AgentPlayer
{
struct TaskProposal
{
    std::optional<Protocol::ActionRequest> Action;
    std::string Reply;
};

// Only advertised, explicitly enabled capabilities can become executable tasks.
class TaskPlanner
{
public:
    static std::vector<Protocol::Capability> Constrain(std::vector<Protocol::Capability> capabilities,
        std::string const& contextJson, std::string const& message = {});
    static std::optional<TaskProposal> Direct(std::string const& message, std::string const& contextJson,
        Protocol::SessionContext const& session, std::vector<Protocol::Capability> const& capabilities,
        std::string const& actionId);
    static bool IsRegroupRequest(std::string_view message);
    static bool IsRetreatRequest(std::string_view message);
    static std::optional<std::string> WalletReply(std::string_view message, std::optional<std::uint64_t> copper);
    static ModelRequest Prompt(std::string const& message, std::string const& contextJson,
        std::vector<Protocol::Capability> const& capabilities);
    static ModelRequest Repair(ModelRequest const& original, std::string const& proposal,
        std::string const& error);
    static TaskProposal Validate(std::string const& responseJson, Protocol::SessionContext const& session,
        std::vector<Protocol::Capability> const& capabilities, std::string const& actionId);
};
}

#endif
