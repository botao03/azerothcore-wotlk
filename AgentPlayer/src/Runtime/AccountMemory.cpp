// SPDX-License-Identifier: GPL-2.0-or-later

#include "AgentPlayer/Runtime/AccountMemory.h"
#include "AgentPlayer/Adapters/JsonRpcTransport.h"
#include <nlohmann/json.hpp>
#include <sqlite3.h>
#include <algorithm>
#include <cctype>
#include <set>
#include <utility>
#include <vector>

namespace AgentPlayer
{
namespace
{
using Json = nlohmann::json;

void Check(int code)
{
    if (code != SQLITE_OK && code != SQLITE_DONE && code != SQLITE_ROW)
        throw BridgeError("memory_error", "Account memory could not be read or saved");
}

class Statement
{
public:
    sqlite3_stmt* Value = nullptr;
    Statement(sqlite3* database, char const* sql)
    {
        Check(sqlite3_prepare_v2(database, sql, -1, &Value, nullptr));
    }
    ~Statement()
    {
        sqlite3_finalize(Value);
    }
    void Bind(int position, std::string const& value)
    {
        Check(sqlite3_bind_text(Value, position, value.c_str(), static_cast<int>(value.size()), SQLITE_TRANSIENT));
    }
};

class AccountMemory final : public IAccountMemory
{
public:
    AccountMemory(std::filesystem::path const& path, std::string account, std::string character, std::string agent)
        : _account(std::move(account)), _character(std::move(character)), _agent(std::move(agent))
    {
        if (_account.empty() || _account.size() > 128 || std::filesystem::is_symlink(path))
            throw BridgeError("memory_error", "Invalid account memory identity or path");
        std::filesystem::create_directories(path.parent_path());
        std::filesystem::permissions(path.parent_path(), std::filesystem::perms::owner_all);
        int const code = sqlite3_open_v2(path.string().c_str(), &_database,
            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);
        if (code != SQLITE_OK)
        {
            sqlite3_close(_database);
            _database = nullptr;
            Check(code);
        }
        try
        {
            std::filesystem::permissions(path,
                std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
            Check(sqlite3_busy_timeout(_database, 5000));
            Check(sqlite3_exec(_database,
                "CREATE TABLE IF NOT EXISTS accounts (account TEXT PRIMARY KEY, created_at INTEGER NOT NULL);"
                "CREATE TABLE IF NOT EXISTS interactions (id INTEGER PRIMARY KEY, account TEXT NOT NULL,"
                "event_id TEXT NOT NULL, character TEXT NOT NULL, agent TEXT NOT NULL, role TEXT NOT NULL,"
                "content TEXT NOT NULL, created_at INTEGER NOT NULL, UNIQUE(account,event_id));"
                "CREATE INDEX IF NOT EXISTS memory_account ON interactions(account,id);", nullptr, nullptr, nullptr));
            Statement statement(_database, "INSERT OR IGNORE INTO accounts VALUES (?,unixepoch())");
            statement.Bind(1, _account);
            Check(sqlite3_step(statement.Value));
        }
        catch (...)
        {
            sqlite3_close(_database);
            _database = nullptr;
            throw;
        }
    }

    ~AccountMemory() override
    {
        sqlite3_close(_database);
    }

    void Remember(std::string const& id, std::string const& role, std::string const& message) override
    {
        if (id.empty() || id.size() > 256 || message.empty() || message.size() > 4096 ||
            (role != "user" && role != "assistant" && role != "event"))
            throw BridgeError("memory_error", "Invalid memory record");
        Statement statement(_database,
            "INSERT OR IGNORE INTO interactions(account,event_id,character,agent,role,content,created_at)"
            " VALUES (?,?,?,?,?,?,unixepoch())");
        for (auto const& [position, value] : std::vector<std::pair<int, std::string>>{
            {1, _account}, {2, id}, {3, _character}, {4, _agent}, {5, role}, {6, message}})
            statement.Bind(position, value);
        Check(sqlite3_step(statement.Value));
    }

    std::string Recall(std::string const& message) override
    {
        struct Record
        {
            sqlite3_int64 Id;
            Json Data;
        };
        std::vector<Record> records;
        std::set<sqlite3_int64> seen;
        auto read = [&](Statement& statement)
        {
            int code;
            while ((code = sqlite3_step(statement.Value)) == SQLITE_ROW)
            {
                auto const id = sqlite3_column_int64(statement.Value, 0);
                if (!seen.insert(id).second)
                    continue;
                auto text = [&](int column)
                {
                    return std::string(reinterpret_cast<char const*>(sqlite3_column_text(statement.Value, column)));
                };
                records.push_back({id, {{"role", text(1)}, {"content", text(2)},
                    {"character", text(3)}, {"agent", text(4)}}});
            }
            Check(code);
        };
        Statement recent(_database,
            "SELECT id,role,content,character,agent FROM interactions WHERE account=? ORDER BY id DESC LIMIT 16");
        recent.Bind(1, _account);
        read(recent);
        // Search the full retained history as well as recent turns, including Chinese substrings.
        std::vector<std::string> terms;
        std::string ascii;
        for (std::size_t i = 0; i < message.size() && terms.size() < 12;)
        {
            unsigned char const byte = message[i];
            if (byte >= 0xE0 && byte < 0xF0 && i + 6 <= message.size() &&
                static_cast<unsigned char>(message[i + 3]) >= 0xE0)
                terms.push_back(message.substr(i, 6));
            if (byte < 128 && std::isalnum(byte))
                ascii += static_cast<char>(byte);
            else if (!ascii.empty())
            {
                if (ascii.size() >= 3)
                    terms.push_back(ascii);
                ascii.clear();
            }
            i += byte < 128 ? 1 : byte < 0xE0 ? 2 : byte < 0xF0 ? 3 : 4;
        }
        if (ascii.size() >= 3 && terms.size() < 12)
            terms.push_back(ascii);
        if (terms.size() > 12)
            terms.resize(12);
        std::sort(terms.begin(), terms.end());
        terms.erase(std::unique(terms.begin(), terms.end()), terms.end());
        for (auto const& term : terms)
        {
            Statement matching(_database,
                "SELECT id,role,content,character,agent FROM interactions"
                " WHERE account=? AND instr(content,?)>0 ORDER BY id DESC LIMIT 2");
            matching.Bind(1, _account);
            matching.Bind(2, term);
            read(matching);
        }
        std::sort(records.begin(), records.end(), [](auto const& left, auto const& right)
        {
            return left.Id < right.Id;
        });
        Json result = Json::array();
        for (auto const& record : records)
            result.push_back(record.Data);
        return result.dump();
    }
private:
    sqlite3* _database = nullptr;
    std::string _account;
    std::string _character;
    std::string _agent;
};
}

std::unique_ptr<IAccountMemory> OpenAccountMemory(std::filesystem::path const& path,
    std::string const& account, std::string const& character, std::string const& agent)
{
    return std::make_unique<AccountMemory>(path, account, character, agent);
}
}
