// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_RUNTIME_MANAGEDSESSION_H
#define AGENTPLAYER_RUNTIME_MANAGEDSESSION_H

#include "AgentPlayer/Ports/IGameAdapter.h"
#include "AgentPlayer/Ports/IModelProvider.h"
#include "AgentPlayer/Runtime/ActionJournal.h"
#include "AgentPlayer/Runtime/AccountMemory.h"
#include <functional>
#include <memory>
#include <ostream>
#include <vector>

namespace AgentPlayer
{
std::optional<ActionCheckpoint> ReconcileManagedTask(IGameAdapter& adapter, ITextJournal& journal,
    Protocol::SessionContext const& session, bool cancel = false);

// One explicit binding, one decision owner and one task at a time. No automatic lease reacquisition.
class ManagedSession
{
public:
    ManagedSession(IGameAdapter& adapter, IModelProvider& model, ITextJournal& journal,
        std::vector<std::string> allowedCapabilities, IAccountMemory* memory = nullptr);
    ~ManagedSession();
    void Start(Protocol::SessionContext session);
    void Poll();
    void Stop();
    int Run(std::function<bool()> const& interrupted, std::ostream& output);
private:
    struct State;
    std::unique_ptr<State> _state;
};
}

#endif
