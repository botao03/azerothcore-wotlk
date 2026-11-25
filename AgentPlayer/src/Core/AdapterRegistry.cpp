// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/Core/AdapterRegistry.h"

namespace AgentPlayer
{
bool AdapterRegistry::Register(std::string gameId, std::string gameInstanceId, std::shared_ptr<IGameAdapter> adapter)
{
    if (gameId.empty() || gameInstanceId.empty() || !adapter)
        return false;

    return _adapters.emplace(Key{std::move(gameId), std::move(gameInstanceId)}, std::move(adapter)).second;
}

std::shared_ptr<IGameAdapter> AdapterRegistry::Find(std::string const& gameId, std::string const& gameInstanceId) const
{
    auto const it = _adapters.find(Key{gameId, gameInstanceId});
    return it == _adapters.end() ? nullptr : it->second;
}

std::size_t AdapterRegistry::Size() const
{
    return _adapters.size();
}
}
