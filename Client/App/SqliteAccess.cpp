#include "App/SqliteAccess.h"
#include "App/FileAccess.h"
#include <format>
#include <system_error>
#include <utility>
#pragma comment(lib, "winsqlite3.lib")

namespace sqlite_access
{
    bool Failure::Check(sqlite3 *database, const int status)
    {
        const bool succeeded = status == SQLITE_OK || status == SQLITE_DONE || status == SQLITE_ROW;
        if (!succeeded && !problem_)
            damaged_ = status == SQLITE_CORRUPT || status == SQLITE_NOTADB;
        if (!succeeded)
            Set(database != nullptr ? sqlite3_errmsg(database) : "Could not allocate the database.");
        return !problem_;
    }

    void Failure::Set(std::string message)
    {
        if (!problem_)
            problem_ = std::move(message);
    }

    std::optional<std::string> Failure::Take() noexcept
    {
        damaged_ = false;
        return std::exchange(problem_, std::nullopt);
    }

    Statement Prepare(sqlite3 *db, const std::string &sql, Failure &failure)
    {
        sqlite3_stmt *raw{};
        if (failure.Failed())
            return Statement(nullptr, sqlite3_finalize);
        const int status = sqlite3_prepare_v2(db, sql.c_str(), -1, &raw, nullptr);
        Statement statement(raw, sqlite3_finalize);
        if (!failure.Check(db, status))
            statement.reset();
        return statement;
    }

    void Execute(sqlite3 *db, const char *sql, Failure &failure)
    {
        if (!failure.Failed())
            failure.Check(db, sqlite3_exec(db, sql, nullptr, nullptr, nullptr));
    }

    Transaction::Transaction(sqlite3 *db, Failure &failure) : db_(db), failure_(failure)
    {
        Execute(db_, "BEGIN IMMEDIATE", failure_);
        begun_ = !failure_.Failed();
    }

    Transaction::~Transaction()
    {
        if (begun_ && !committed_)
            static_cast<void>(sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr));
    }

    void Transaction::Commit()
    {
        Execute(db_, "COMMIT", failure_);
        committed_ = !failure_.Failed();
    }

    Database Connect(const std::filesystem::path &path, Failure &failure)
    {
        Database db(nullptr, sqlite3_close_v2);
        if (failure.Failed())
            return db;
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error)
        {
            failure.Set(FileSystemProblem(error, path.parent_path()));
            return db;
        }
        sqlite3 *raw{};
        const int status = sqlite3_open16(path.c_str(), &raw);
        db.reset(raw);
        failure.Check(raw, status);
        if (raw != nullptr)
            failure.Check(raw, sqlite3_busy_timeout(raw, BusyTimeoutMilliseconds));
        if (failure.Failed())
            db.reset();
        return db;
    }

    int SchemaOf(sqlite3 *db, Failure &failure)
    {
        auto version = Prepare(db, "PRAGMA user_version", failure);
        if (!version || !failure.Check(db, sqlite3_step(version.get())))
            return 0;
        return sqlite3_column_int(version.get(), 0);
    }

    void SetSchema(sqlite3 *db, const int version, Failure &failure)
    {
        Execute(db, std::format("PRAGMA user_version={}", version).c_str(), failure);
    }

    void Text(sqlite3 *db, sqlite3_stmt *statement, const int column, const std::string_view value, Failure &failure)
    {
        if (!failure.Failed())
            failure.Check(db, sqlite3_bind_text(statement, column, value.data(), static_cast<int>(value.size()),
                                                SQLITE_TRANSIENT));
    }

    void Integer(sqlite3 *db, sqlite3_stmt *statement, const int column, const std::int64_t value, Failure &failure)
    {
        if (!failure.Failed())
            failure.Check(db, sqlite3_bind_int64(statement, column, value));
    }

    void Real(sqlite3 *db, sqlite3_stmt *statement, const int column, const double value, Failure &failure)
    {
        if (!failure.Failed())
            failure.Check(db, sqlite3_bind_double(statement, column, value));
    }

    void Step(sqlite3 *db, sqlite3_stmt *statement, Failure &failure)
    {
        if (!failure.Failed())
            failure.Check(db, sqlite3_step(statement));
    }

    void Blob(sqlite3 *db, sqlite3_stmt *statement, const int column, const std::span<const std::byte> value,
              Failure &failure)
    {
        if (!failure.Failed())
            failure.Check(db, sqlite3_bind_blob(statement, column, value.data(), static_cast<int>(value.size()),
                                                SQLITE_TRANSIENT));
    }

    std::vector<std::byte> ReadBlob(sqlite3_stmt *s, const int column)
    {
        const auto *const bytes = static_cast<const std::byte *>(sqlite3_column_blob(s, column));
        const auto count = static_cast<std::size_t>(sqlite3_column_bytes(s, column));
        return bytes != nullptr ? std::vector<std::byte>(bytes, bytes + count) : std::vector<std::byte>{};
    }

    std::string ReadText(sqlite3_stmt *s, const int column)
    {
        const auto *text = sqlite3_column_text(s, column);
        return text ? std::string(reinterpret_cast<const char *>(text),
                                  static_cast<std::size_t>(sqlite3_column_bytes(s, column)))
                    : std::string{};
    }
} // namespace sqlite_access
