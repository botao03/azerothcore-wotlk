// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/Runtime/ActionJournal.h"
#include "AgentPlayer/Adapters/JsonRpcTransport.h"
#include <nlohmann/json.hpp>
#include <cstdio>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace AgentPlayer
{
namespace
{
using Json = nlohmann::json;

#ifndef _WIN32
void FlushDirectory(std::filesystem::path const& path)
{
    int const directory = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory < 0)
        throw BridgeError("journal_error", "Cannot open journal directory");
    bool const synced = fsync(directory) == 0;
    close(directory);
    if (!synced)
        throw BridgeError("journal_error", "Cannot flush journal directory");
}
#endif

Json EncodeSession(Protocol::SessionContext const& session)
{
    return {{"session_id", session.SessionId}, {"binding_id", session.BindingId}, {"game_id", session.GameId},
        {"instance_id", session.GameInstanceId}, {"actor", session.ActorRef}, {"epoch", session.WorldEpoch}};
}

Protocol::SessionContext DecodeSession(Json const& value)
{
    return {value.at("session_id"), value.at("binding_id"), value.at("game_id"), value.at("instance_id"),
        value.at("actor"), value.at("epoch")};
}

Json Encode(ActionCheckpoint const& checkpoint)
{
    auto const& request = checkpoint.Request;
    Json failure = nullptr;
    if (checkpoint.Receipt.Failure)
        failure = {{"code", checkpoint.Receipt.Failure->Code}, {"message", checkpoint.Receipt.Failure->Message}};
    return {{"version", 1}, {"session", EncodeSession(request.Session)}, {"request_id", request.RequestId},
        {"action_id", request.ActionId}, {"capability", request.Skill.Name},
        {"capability_version", request.Skill.Version},
        {"arguments", request.ArgumentsJson}, {"timeout_ms", request.MaxDurationMs},
        {"lease_id", request.Control.LeaseId}, {"fence", request.Control.FenceToken},
        {"cursor", checkpoint.EventCursor}, {"phase", checkpoint.Phase}, {"cancel", checkpoint.CancelRequested},
        {"released", checkpoint.Released}, {"status", Protocol::ToString(checkpoint.Receipt.Status)},
        {"evidence", checkpoint.Receipt.EvidenceJson}, {"failure", failure},
        {"observation", checkpoint.LastObservationJson}, {"runtime_epoch", request.RuntimeEpoch},
        {"retain_control", checkpoint.RetainControl}, {"task", ToString(checkpoint.Task)}, {"goal", checkpoint.Goal},
        {"plan_id", request.Plan.Id}, {"plan_revision", request.Plan.Revision}, {"task_id", request.Plan.TaskId},
        {"completed", checkpoint.Receipt.CompletedGoals}, {"goals", checkpoint.Receipt.TotalGoals},
        {"step", checkpoint.Receipt.CurrentStep}, {"steps", checkpoint.Receipt.TotalSteps}};
}

ActionCheckpoint Decode(Json const& value)
{
    if (value.at("version") != 1)
        throw BridgeError("invalid_journal", "Unsupported journal version");
    ActionCheckpoint checkpoint;
    auto& request = checkpoint.Request;
    request.Session = DecodeSession(value.at("session"));
    request.RequestId = value.at("request_id");
    request.ActionId = value.at("action_id");
    request.Skill = {value.at("capability"), value.at("capability_version")};
    request.ArgumentsJson = value.at("arguments");
    request.MaxDurationMs = value.at("timeout_ms");
    if (!value.at("timeout_ms").is_number_unsigned() || !request.MaxDurationMs || request.MaxDurationMs > 600000)
        throw BridgeError("invalid_journal", "Invalid action duration");
    request.Control = {value.at("lease_id"), value.at("fence")};
    checkpoint.EventCursor = value.at("cursor");
    checkpoint.Phase = value.at("phase");
    if (checkpoint.Phase != "prepared" && checkpoint.Phase != "acquiring" && checkpoint.Phase != "ready" &&
        checkpoint.Phase != "submitted" && checkpoint.Phase != "unknown" && checkpoint.Phase != "terminal")
        throw BridgeError("invalid_journal", "Invalid action phase");
    checkpoint.CancelRequested = value.at("cancel");
    checkpoint.Released = value.at("released");
    checkpoint.LastObservationJson = value.at("observation");
    request.RuntimeEpoch = value.value("runtime_epoch", std::string{});
    request.Plan = {value.value("plan_id", std::string{}), value.value("plan_revision", std::uint64_t(0)),
        value.value("task_id", std::string{})};
    checkpoint.RetainControl = value.value("retain_control", false);
    checkpoint.Goal = value.value("goal", std::string{});
    std::string const task = value.value("task", std::string("pending"));
    bool taskRecognized = false;
    for (auto status : {TaskStatus::Pending, TaskStatus::Running, TaskStatus::Paused,
        TaskStatus::Succeeded, TaskStatus::Failed, TaskStatus::Cancelled})
        if (ToString(status) == task)
        {
            checkpoint.Task = status;
            taskRecognized = true;
        }
    if (!taskRecognized)
        throw BridgeError("invalid_journal", "Unknown task state");
    checkpoint.Receipt.Reference = {request.ActionId, request.Session, request.RuntimeEpoch};
    checkpoint.Receipt.CompletedGoals = value.value("completed", std::uint64_t(0));
    checkpoint.Receipt.TotalGoals = value.value("goals", std::uint64_t(0));
    checkpoint.Receipt.CurrentStep = value.value("step", std::uint64_t(0));
    checkpoint.Receipt.TotalSteps = value.value("steps", std::uint64_t(0));
    bool recognized = false;
    for (auto const status : {Protocol::ActionStatus::Accepted, Protocol::ActionStatus::Running,
        Protocol::ActionStatus::Succeeded, Protocol::ActionStatus::Failed, Protocol::ActionStatus::Cancelled,
        Protocol::ActionStatus::Expired, Protocol::ActionStatus::Unknown})
        if (Protocol::ToString(status) == value.at("status").get<std::string>())
        {
            checkpoint.Receipt.Status = status;
            recognized = true;
        }
    if (!recognized || request.ActionId.empty() || request.Session.WorldEpoch.empty())
        throw BridgeError("invalid_journal", "Invalid action identity or status");
    if ((checkpoint.Phase == "terminal") != Protocol::IsTerminal(checkpoint.Receipt.Status))
        throw BridgeError("invalid_journal", "Action phase and status disagree");
    checkpoint.Receipt.EvidenceJson = value.at("evidence");
    if (!value.at("failure").is_null())
        checkpoint.Receipt.Failure = Protocol::Error{
            value.at("failure").at("code"), value.at("failure").at("message")};
    return checkpoint;
}

class FileJournal final : public ITextJournal
{
public:
    explicit FileJournal(std::filesystem::path path) : _path(std::move(path))
    {
        std::filesystem::create_directories(_path.parent_path());
#ifndef _WIN32
        // Also persist newly created directory entries before any game mutation is allowed.
        auto parent = _path.parent_path();
        for (;;)
        {
            FlushDirectory(parent);
            if (parent == parent.parent_path())
                break;
            parent = parent.parent_path();
        }
#endif
        auto lockPath = _path;
        lockPath += ".lock";
#ifdef _WIN32
        _lock = CreateFileW(lockPath.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (_lock == INVALID_HANDLE_VALUE)
            throw BridgeError("journal_locked", "Cannot lock journal; another command may be running");
#else
        _lock = open(lockPath.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (_lock < 0)
            throw BridgeError("journal_locked", "Cannot open journal lock");
        if (flock(_lock, LOCK_EX | LOCK_NB) != 0)
        {
            close(_lock);
            throw BridgeError("journal_locked", "Another command owns this journal; use Ctrl+C to cancel its action");
        }
#endif
    }

    ~FileJournal() override
    {
#ifdef _WIN32
        CloseHandle(_lock);
#else
        close(_lock);
#endif
    }

    std::optional<std::string> Load() override
    {
        if (!std::filesystem::exists(_path))
            return std::nullopt;
        if (std::filesystem::file_size(_path) > 4 * 1024 * 1024)
            throw BridgeError("invalid_journal", "Journal is too large");
        std::ifstream input(_path, std::ios::binary);
        if (!input)
            throw BridgeError("journal_error", "Cannot read journal");
        try
        {
            return Json::parse(input).dump();
        }
        catch (Json::exception const&)
        {
            throw BridgeError("invalid_journal", "Journal is malformed; no operation was replayed");
        }
    }

    void Save(std::string const& text) override
    {
        std::string const data = Json::parse(text).dump(2) + "\n";
        if (data.size() > 4 * 1024 * 1024)
            throw BridgeError("journal_error", "Checkpoint exceeds journal size limit");
        auto temporary = _path;
        temporary += ".tmp";
#ifdef _WIN32
        HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            throw BridgeError("journal_error", "Cannot create journal temporary file");
        DWORD written = 0;
        bool const saved = WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
            written == data.size() && FlushFileBuffers(file);
        CloseHandle(file);
        if (!saved || !MoveFileExW(temporary.c_str(), _path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw BridgeError("journal_error", "Cannot commit journal");
#else
        int const file = open(temporary.c_str(), O_CREAT | O_TRUNC | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (file < 0)
            throw BridgeError("journal_error", "Cannot create journal temporary file");
        std::size_t offset = 0;
        while (offset < data.size())
        {
            auto const written = write(file, data.data() + offset, data.size() - offset);
            if (written <= 0)
                break;
            offset += static_cast<std::size_t>(written);
        }
        bool const saved = offset == data.size() && fsync(file) == 0;
        close(file);
        if (!saved || std::rename(temporary.c_str(), _path.c_str()) != 0)
            throw BridgeError("journal_error", "Cannot commit journal");
        FlushDirectory(_path.parent_path());
#endif
    }

private:
    std::filesystem::path _path;
#ifdef _WIN32
    HANDLE _lock = INVALID_HANDLE_VALUE;
#else
    int _lock = -1;
#endif
};
}

std::string_view ToString(TaskStatus status)
{
    switch (status)
    {
        case TaskStatus::Pending: return "pending";
        case TaskStatus::Running: return "running";
        case TaskStatus::Paused: return "paused";
        case TaskStatus::Succeeded: return "succeeded";
        case TaskStatus::Failed: return "failed";
        case TaskStatus::Cancelled: return "cancelled";
    }
    return "invalid";
}

std::string SerializeCheckpoint(ActionCheckpoint const& checkpoint) { return Encode(checkpoint).dump(); }
ActionCheckpoint DeserializeCheckpoint(std::string const& text) { return Decode(Json::parse(text)); }

std::unique_ptr<ITextJournal> OpenTextJournal(std::filesystem::path const& path)
{
    return std::make_unique<FileJournal>(std::filesystem::absolute(path));
}

std::unique_ptr<IActionJournal> OpenActionJournal(std::filesystem::path const& path)
{
    class ActionJournal final : public IActionJournal
    {
    public:
        explicit ActionJournal(std::unique_ptr<ITextJournal> journal) : _journal(std::move(journal)) { }
        std::optional<ActionCheckpoint> Load() override
        {
            auto text = _journal->Load();
            return text ? std::optional<ActionCheckpoint>(DeserializeCheckpoint(*text)) : std::nullopt;
        }
        void Save(ActionCheckpoint const& checkpoint) override { _journal->Save(SerializeCheckpoint(checkpoint)); }
    private:
        std::unique_ptr<ITextJournal> _journal;
    };
    return std::make_unique<ActionJournal>(OpenTextJournal(path));
}
}
