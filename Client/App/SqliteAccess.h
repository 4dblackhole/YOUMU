#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <winsqlite/winsqlite3.h>

// What the game's SQLite stores (PlayRecordStore, DifficultyStore) share: a connection, statements and the first failure
// of one store call as a value. Each store keeps its own schema and queries. Only their source files include this.
namespace sqlite_access
{
    using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)>;
    using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

    // The first failure of one store call: a SQLite error's message or the store's own text. Once it is set, the
    // helpers below do nothing, so a call runs its statements in order and reports once at the end; an open
    // Transaction then rolls back instead of committing.
    class Failure final
    {
      public:
        // True while nothing failed; a SQLite status other than OK, DONE or ROW becomes the failure.
        bool Check(sqlite3 *database, int status);
        void Set(std::string message);
        [[nodiscard]] bool Failed() const noexcept
        {
            return problem_.has_value();
        }
        // The file is not a database or its pages are damaged; no later call can read it.
        [[nodiscard]] bool Damaged() const noexcept
        {
            return damaged_;
        }
        [[nodiscard]] std::optional<std::string> Take() noexcept;

      private:
        std::optional<std::string> problem_;
        bool damaged_{};
    };
    // Null after a failure; SQLite treats a null statement as a misuse and does nothing with it.
    [[nodiscard]] Statement Prepare(sqlite3 *db, const std::string &sql, Failure &failure);
    void Execute(sqlite3 *db, const char *sql, Failure &failure);
    // BEGIN IMMEDIATE until Commit; a failure in between rolls the transaction back here instead of leaving it to
    // the connection's close.
    class Transaction final
    {
      public:
        Transaction(sqlite3 *db, Failure &failure);
        ~Transaction();
        Transaction(const Transaction &) = delete;
        Transaction &operator=(const Transaction &) = delete;
        // Commits unless something failed since BEGIN.
        void Commit();

      private:
        // style-allow(raw-pointer-member): one call
        sqlite3 *db_; // Borrowed for one scope; the function that opened the connection owns it.
        Failure &failure_; // style-allow(reference-member): one call: the caller's, declared before this guard
        bool begun_{}, committed_{};
    };
    // Opens the database file, making it and its folder when missing. A statement waits this long for another
    // connection's lock. Null after a failure.
    inline constexpr int BusyTimeoutMilliseconds = 2000;
    [[nodiscard]] Database Connect(const std::filesystem::path &path, Failure &failure);
    // The database's schema version; 0 after a failure.
    [[nodiscard]] int SchemaOf(sqlite3 *db, Failure &failure);
    void SetSchema(sqlite3 *db, int version, Failure &failure);
    // A database file and the SQLite files that can sit beside it.
    inline constexpr std::array<std::wstring_view, 4> DatabaseFileSuffixes{L"", L"-journal", L"-wal", L"-shm"};

    void Text(sqlite3 *db, sqlite3_stmt *statement, int column, std::string_view value, Failure &failure);
    void Integer(sqlite3 *db, sqlite3_stmt *statement, int column, std::int64_t value, Failure &failure);
    void Real(sqlite3 *db, sqlite3_stmt *statement, int column, double value, Failure &failure);
    void Blob(sqlite3 *db, sqlite3_stmt *statement, int column, std::span<const std::byte> value, Failure &failure);
    void Step(sqlite3 *db, sqlite3_stmt *statement, Failure &failure);
    [[nodiscard]] std::string ReadText(sqlite3_stmt *s, int column);
    [[nodiscard]] std::vector<std::byte> ReadBlob(sqlite3_stmt *s, int column);
} // namespace sqlite_access
