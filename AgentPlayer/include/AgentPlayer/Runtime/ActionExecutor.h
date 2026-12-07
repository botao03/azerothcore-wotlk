// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_RUNTIME_ACTIONEXECUTOR_H
#define AGENTPLAYER_RUNTIME_ACTIONEXECUTOR_H

#include "AgentPlayer/Ports/IGameAdapter.h"
#include "AgentPlayer/Runtime/ActionJournal.h"
#include <functional>
#include <ostream>

namespace AgentPlayer
{
// Runs on a dedicated command worker, never on an engine/update thread.
// One outstanding action per journal. Unknown outcomes are never resubmitted.
class ActionExecutor
{
public:
    ActionExecutor(IGameAdapter& adapter, IActionJournal& journal);
    void Begin(Protocol::ActionRequest request, std::string cursor,
        std::function<bool()> const& interrupted = {}, bool retainControl = false, std::string goal = {});
    ActionCheckpoint Reconcile(bool cancel = false);
    int Run(std::function<bool()> const& interrupted, std::ostream& output);

private:
    void Release(ActionCheckpoint& checkpoint);
    void Persist(ActionCheckpoint& checkpoint);
    IGameAdapter& _adapter;
    IActionJournal& _journal;
};
}

#endif
