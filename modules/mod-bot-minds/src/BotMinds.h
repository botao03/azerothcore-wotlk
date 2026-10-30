/*
 * Chat-only adaptation of mod-bot-minds by Tom Glenn <hello@tomglenn.co.uk>.
 * Source: 3af0d3996fb49842b9f159d7f778b164e49e32f4. See UPSTREAM.md and LICENSE (AGPL-3.0).
 */

#ifndef BOT_MINDS_H
#define BOT_MINDS_H

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace BotMinds
{
using Clock = std::chrono::steady_clock;

struct Settings
{
    bool Enabled = false;
    std::string Host;
    std::string Path;
    std::string Model;
    std::string ApiKeyFile;
    std::string MemoryFile;
    std::string CommandPrefix;
    uint32_t TimeoutSec = 10;
    uint32_t MaxCallsPerMinute = 30;
    uint32_t CooldownSec = 2;
    uint32_t MaxQueue = 16;
    uint32_t MaxTokens = 512;
    uint32_t MaxReplyChars = 80;
    uint32_t HistoryTurns = 4;
    uint32_t MaxConversations = 256;
};

struct Request
{
    uint64_t BotGuid = 0;
    uint64_t PlayerGuid = 0;
    uint32_t AccountId = 0;
    std::string CharacterProfile;
    std::string System;
    std::string Message;
    Clock::time_point Created;
    std::shared_ptr<Settings const> Config;
};

struct Reply
{
    Request Turn;
    std::string Text;
    bool Failed = false;
};

std::string ClipUtf8(std::string const& text, uint32_t maxCharacters);

class Client
{
public:
    Client();
    ~Client();
    Client(Client const&) = delete;
    Client& operator=(Client const&) = delete;

    bool Submit(Request request);
    std::vector<Reply> TakeReplies();
    void Stop();

private:
    class Impl;
    std::unique_ptr<Impl> _impl;
};
}  // namespace BotMinds

#endif
