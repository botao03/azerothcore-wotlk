// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_RUNTIME_ACCOUNTMEMORY_H
#define AGENTPLAYER_RUNTIME_ACCOUNTMEMORY_H

#include <filesystem>
#include <memory>
#include <string>

namespace AgentPlayer
{
class IAccountMemory
{
public:
    virtual ~IAccountMemory() = default;
    virtual void Remember(std::string const& id, std::string const& role, std::string const& message) = 0;
    virtual std::string Recall(std::string const& message) = 0;
};

std::unique_ptr<IAccountMemory> OpenAccountMemory(std::filesystem::path const& path,
    std::string const& account, std::string const& character, std::string const& agent);
}

#endif
