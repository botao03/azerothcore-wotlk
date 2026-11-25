// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_CORE_ADAPTERREGISTRY_H
#define AGENTPLAYER_CORE_ADAPTERREGISTRY_H

#include "AgentPlayer/Ports/IGameAdapter.h"
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <utility>

namespace AgentPlayer
{
// Owned by one runtime thread. Registration never replaces an existing game instance.
class AdapterRegistry
{
public:
    bool Register(std::string gameId, std::string gameInstanceId, std::shared_ptr<IGameAdapter> adapter);
    std::shared_ptr<IGameAdapter> Find(std::string const& gameId, std::string const& gameInstanceId) const;
    std::size_t Size() const;

private:
    using Key = std::pair<std::string, std::string>;
    std::map<Key, std::shared_ptr<IGameAdapter>> _adapters;
};
}

#endif
