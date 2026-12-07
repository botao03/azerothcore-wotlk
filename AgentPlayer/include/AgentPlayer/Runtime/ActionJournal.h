// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef AGENTPLAYER_RUNTIME_ACTIONJOURNAL_H
#define AGENTPLAYER_RUNTIME_ACTIONJOURNAL_H

#include "AgentPlayer/Protocol/Action.h"
#include <filesystem>
#include <memory>
#include <optional>

namespace AgentPlayer
{
enum class TaskStatus { Pending, Running, Paused, Succeeded, Failed, Cancelled };
std::string_view ToString(TaskStatus status);

struct ActionCheckpoint
{
    Protocol::ActionRequest Request;
    Protocol::ActionReceipt Receipt;
    std::string EventCursor = "0";
    std::string Phase = "prepared";
    std::string LastObservationJson;
    bool CancelRequested = false;
    bool Released = false;
    bool RetainControl = false;
    TaskStatus Task = TaskStatus::Pending;
    std::string Goal;
};

class ITextJournal
{
public:
    virtual ~ITextJournal() = default;
    virtual std::optional<std::string> Load() = 0;
    virtual void Save(std::string const& text) = 0;
};

std::string SerializeCheckpoint(ActionCheckpoint const& checkpoint);
ActionCheckpoint DeserializeCheckpoint(std::string const& text);
std::unique_ptr<ITextJournal> OpenTextJournal(std::filesystem::path const& path);

class IActionJournal
{
public:
    virtual ~IActionJournal() = default;
    virtual std::optional<ActionCheckpoint> Load() = 0;
    virtual void Save(ActionCheckpoint const& checkpoint) = 0;
};

// Exclusive OS lock lasts for the journal's lifetime, including all network calls.
// Saves replace the file atomically and flush to disk before returning.
std::unique_ptr<IActionJournal> OpenActionJournal(std::filesystem::path const& path);
}

#endif
