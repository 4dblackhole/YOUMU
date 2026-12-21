#include "PlayRecordStore.h"
#include "App/FileAccess.h"
#include "Catalog/ChartHash.h"
#include "RecordCondition.h"
#include "RecordJudgements.h"
#include "Mode/Replay/ReplayFormat.h"
#include "Mode/PlayGameModeFactory.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cwctype>
#include <format>
#include <initializer_list>
#include <limits>
#include <memory>
#include <map>
#include <ranges>
#include <string_view>
#include <utility>
#include <winsqlite/winsqlite3.h>
#pragma comment(lib, "winsqlite3.lib")

namespace
{
    using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)>;
    using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
    constexpr int BusyTimeoutMilliseconds = 2000;
    constexpr std::size_t MaximumPageSize = 100;

    // The first failure of one store call: a SQLite error's message or the store's own text. Once it is set, the
    // helpers below do nothing, so a call runs its statements in order and reports once at the end; an open
    // Transaction then rolls back instead of committing.
    class Failure final
    {
      public:
        // True while nothing failed; a SQLite status other than OK, DONE or ROW becomes the failure.
        bool Check(sqlite3 *database, const int status)
        {
            const bool succeeded = status == SQLITE_OK || status == SQLITE_DONE || status == SQLITE_ROW;
            if (!succeeded)
                Set(database != nullptr ? sqlite3_errmsg(database) : "Could not allocate the record database.");
            return !problem_;
        }
        void Set(std::string message)
        {
            if (!problem_)
                problem_ = std::move(message);
        }
        [[nodiscard]] bool Failed() const noexcept
        {
            return problem_.has_value();
        }
        [[nodiscard]] std::optional<std::string> Take() noexcept
        {
            return std::exchange(problem_, std::nullopt);
        }

      private:
        std::optional<std::string> problem_;
    };
    // Null after a failure; SQLite treats a null statement as a misuse and does nothing with it.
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
    // BEGIN IMMEDIATE until Commit; a failure in between rolls the transaction back here instead of leaving it to
    // the connection's close.
    class Transaction final
    {
      public:
        Transaction(sqlite3 *db, Failure &failure) : db_(db), failure_(failure)
        {
            Execute(db_, "BEGIN IMMEDIATE", failure_);
            begun_ = !failure_.Failed();
        }
        ~Transaction()
        {
            if (begun_ && !committed_)
                static_cast<void>(sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr));
        }
        Transaction(const Transaction &) = delete;
        Transaction &operator=(const Transaction &) = delete;
        // Commits unless something failed since BEGIN.
        void Commit()
        {
            Execute(db_, "COMMIT", failure_);
            committed_ = !failure_.Failed();
        }

      private:
        // style-allow(raw-pointer-member): one call
        sqlite3 *db_; // Borrowed for one scope; the function that opened the connection owns it.
        Failure &failure_; // The call's, declared before this guard.
        bool begun_{}, committed_{};
    };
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
    // The database's schema version; 0 after a failure.
    int SchemaOf(sqlite3 *db, Failure &failure)
    {
        auto version = Prepare(db, "PRAGMA user_version", failure);
        if (!version || !failure.Check(db, sqlite3_step(version.get())))
            return 0;
        return sqlite3_column_int(version.get(), 0);
    }
    // A database file and the SQLite files that can sit beside it.
    constexpr std::array<std::wstring_view, 4> DatabaseFileSuffixes{L"", L"-journal", L"-wal", L"-shm"};
    bool TakePrefix(std::wstring_view &text, std::wstring_view prefix)
    {
        if (!text.starts_with(prefix))
            return false;
        text.remove_prefix(prefix.size());
        return true;
    }
    bool TakeDigits(std::wstring_view &text)
    {
        const auto digits = std::ranges::find_if_not(text, [](wchar_t ch) { return ch >= L'0' && ch <= L'9'; });
        const auto count = static_cast<std::size_t>(digits - text.begin());
        text.remove_prefix(count);
        return count != 0;
    }
    // The copy number ` (<digits>)` is optional.
    bool TakeCopyNumber(std::wstring_view &text)
    {
        if (!TakePrefix(text, L" ("))
            return true;
        return TakeDigits(text) && TakePrefix(text, L")");
    }
    // Earlier builds set old databases aside as `<stem>.v<digits>[ (<digits>)]<extension>` with their
    // `-journal`/`-wal`/`-shm` files. Only names of exactly this form match.
    [[nodiscard]] bool IsSetAsideName(std::wstring_view name, std::wstring_view stem, std::wstring_view extension)
    {
        const bool numbered = TakePrefix(name, stem) && TakePrefix(name, L".v") && TakeDigits(name);
        if (!numbered || !TakeCopyNumber(name) || !TakePrefix(name, extension))
            return false;
        return std::ranges::find(DatabaseFileSuffixes, name) != DatabaseFileSuffixes.end();
    }
    constexpr std::string_view InvalidStoredModeOption = "Invalid stored mode option. Records were preserved.";
    constexpr std::string_view OldDatabaseNotDeleted =
        "Could not delete an old record database. Existing records were preserved.";
    void RemoveFile(const std::filesystem::path &file, Failure &failure)
    {
        if (failure.Failed())
            return;
        std::error_code error;
        std::filesystem::remove(file, error);
        if (error)
            failure.Set(std::string(OldDatabaseNotDeleted));
    }
    // Deletes an older-schema database. The files beside it go first, so a failure on the database itself
    // leaves it in place and no journal stays behind for the new database.
    void DeleteOldDatabase(const std::filesystem::path &path, Failure &failure)
    {
        for (const auto suffix : DatabaseFileSuffixes | std::views::drop(1))
        {
            auto beside = path;
            beside += suffix;
            RemoveFile(beside, failure);
        }
        RemoveFile(path, failure);
    }
    // Deletes the databases earlier builds set aside in the database's folder, and nothing else.
    void DeleteSetAsideDatabases(const std::filesystem::path &path, Failure &failure)
    {
        const auto stem = path.stem().wstring(), extension = path.extension().wstring();
        std::vector<std::filesystem::path> found;
        std::error_code error;
        const auto folder = path.parent_path();
        for (std::filesystem::directory_iterator entry(folder, error), end; !error && entry != end; entry.increment(error))
        {
            std::error_code unknown;
            if (entry->is_regular_file(unknown) && IsSetAsideName(entry->path().filename().wstring(), stem, extension))
                found.push_back(entry->path());
        }
        if (error)
        {
            failure.Set(FileSystemProblem(error, folder));
            return;
        }
        for (const auto &file : found)
            RemoveFile(file, failure);
    }
    // Schemas 1..3 hold records judged by earlier rules; the user dropped them all (schema 1: no score,
    // schema 2/3: before BAD recovery). The file is deleted and a fresh one starts. Schema 4 is migrated instead.
    constexpr int MaxStrokesColumnSchema = 4, ModeOptionsSchema = 5, ReplaysSchema = 6, JudgementsSchema = 7;
    [[nodiscard]] bool IsOldSchema(int schema) noexcept
    {
        return schema > 0 && schema < MaxStrokesColumnSchema;
    }
    // The Plays columns since schema 5, in table order. Schema 4 had the same ones plus MaxStrokes at the end.
    constexpr const char *PlaysColumns =
        "Id, PlayedAt, Pattern, Mode, Accuracy, TotalNotes, ProcessedNotes, Completed, Cleared, PauseMenuUsed, "
        "JudgeLevel, ScrollSpeed, ScrollUnit, IgnoreScrollEffects, Metronome, Mirror, Random, RandomSeed, "
        "RandomProbability, Accelerate, PreserveMusicPitch, PreserveHitSoundPitch, JudgeOverride, GlobalOffset, "
        "Score, MaximumCombo, HpGauge, Detail";
    // CREATE TABLE <name> with the Plays columns since schema 5; `name` may start with IF NOT EXISTS.
    [[nodiscard]] std::string CreatePlaysTable(std::string_view name)
    {
        return std::format(
            "CREATE TABLE {} (Id INTEGER PRIMARY KEY, PlayedAt INTEGER NOT NULL, Pattern TEXT NOT NULL, Mode TEXT NOT "
            "NULL, Accuracy INTEGER NOT NULL, TotalNotes INTEGER NOT NULL, ProcessedNotes INTEGER NOT NULL, Completed "
            "INTEGER NOT NULL, Cleared INTEGER NOT NULL, PauseMenuUsed INTEGER NOT NULL, JudgeLevel REAL NOT NULL, "
            "ScrollSpeed REAL NOT NULL, ScrollUnit INTEGER NOT NULL, IgnoreScrollEffects INTEGER NOT NULL, Metronome "
            "INTEGER NOT NULL, Mirror INTEGER NOT NULL, Random INTEGER NOT NULL, RandomSeed TEXT NOT NULL, "
            "RandomProbability REAL NOT NULL, Accelerate REAL NOT NULL, PreserveMusicPitch INTEGER NOT NULL, "
            "PreserveHitSoundPitch INTEGER NOT NULL, JudgeOverride INTEGER NOT NULL, GlobalOffset INTEGER NOT NULL, "
            "Score INTEGER NOT NULL, MaximumCombo INTEGER NOT NULL, HpGauge INTEGER NOT NULL, Detail TEXT NOT NULL)",
            name);
    }
    // One row per option a play's mode declares. The store never turns foreign keys on, so the cascade is not
    // relied on: Delete removes a play's rows itself.
    constexpr const char *CreatePlayModeOptionsTable =
        "CREATE TABLE IF NOT EXISTS PlayModeOptions (PlayId INTEGER NOT NULL REFERENCES Plays(Id) ON DELETE CASCADE, "
        "Key TEXT NOT NULL, Value INTEGER NOT NULL, PRIMARY KEY(PlayId, Key))";
    // At most one replay per play, with the hash of the chart it was played on and EncodeReplay's bytes. As with the
    // option rows, Delete removes it itself.
    constexpr const char *CreateReplaysTable =
        "CREATE TABLE IF NOT EXISTS Replays (PlayId INTEGER PRIMARY KEY REFERENCES Plays(Id) ON DELETE CASCADE, "
        "ChartHash TEXT NOT NULL, Data BLOB NOT NULL)";
    // A play's judgement counts as its result named them (IPlayResult::JudgementCounts), one row each in the result's
    // order, so a page of records shows them without reading the detail. Key/count rows like PlayModeOptions, because
    // each mode names its own judgements and how many it has; a play whose counts could not be read has no rows. As
    // with the option rows, Delete removes them itself.
    constexpr const char *CreatePlayJudgementsTable =
        "CREATE TABLE IF NOT EXISTS PlayJudgements (PlayId INTEGER NOT NULL REFERENCES Plays(Id) ON DELETE CASCADE, "
        "Position INTEGER NOT NULL, Key TEXT NOT NULL, Count INTEGER NOT NULL, PRIMARY KEY(PlayId, Position))";
    constexpr const char *CreatePatternHistoryIndex =
        "CREATE INDEX IF NOT EXISTS PatternHistory ON Plays(Pattern, Mode, Id DESC)";
    // Since schema 8 (DATA-01.15). Plays.ChartVersion is the version a play was played on; it is empty only for plays
    // from before schema 8 whose pattern has not been seen since. A pattern's row names its current version and the
    // one previous version whose records are kept hidden (none when there is none). Every read of records goes through
    // VisiblePlays, the plays of their pattern's current version.
    constexpr const char *AddChartVersionColumn = "ALTER TABLE Plays ADD COLUMN ChartVersion TEXT";
    constexpr const char *CreatePatternVersionsTable =
        "CREATE TABLE IF NOT EXISTS PatternVersions (Pattern TEXT PRIMARY KEY, CurrentVersion TEXT NOT NULL, "
        "PreviousVersion TEXT)";
    constexpr const char *CreatePlayVersionsIndex =
        "CREATE INDEX IF NOT EXISTS PlayVersions ON Plays(Pattern, ChartVersion)";
    constexpr const char *CreateVisiblePlaysView =
        "CREATE VIEW IF NOT EXISTS VisiblePlays AS SELECT Plays.* FROM Plays JOIN PatternVersions ON "
        "PatternVersions.Pattern = Plays.Pattern AND PatternVersions.CurrentVersion = Plays.ChartVersion";
    void CreateChartVersions(sqlite3 *db, Failure &failure)
    {
        Execute(db, AddChartVersionColumn, failure);
        Execute(db, CreatePatternVersionsTable, failure);
        Execute(db, CreatePlayVersionsIndex, failure);
        Execute(db, CreateVisiblePlaysView, failure);
    }
    void SetSchema(sqlite3 *db, const int version, Failure &failure)
    {
        Execute(db, std::format("PRAGMA user_version={}", version).c_str(), failure);
    }
    // Schema 4 -> 5 in one transaction, keeping every record: Plays is rebuilt without MaxStrokes (copy into a new
    // table, drop the old one, rename; no ALTER TABLE DROP COLUMN, which older SQLite lacks), and each Taiko play's
    // stroke count becomes its maxStrokes option row. Another connection may have migrated first while this one
    // waited for the write lock; the version is read again inside the transaction.
    void MigrateMaxStrokesColumn(sqlite3 *db, Failure &failure)
    {
        // Foreign keys stay off (SQLite's default, set again here in case a build turns them on): dropping the old
        // Plays must not cascade into the option rows just copied. The pragma has no effect inside a transaction.
        Execute(db, "PRAGMA foreign_keys=OFF", failure);
        Transaction transaction(db, failure);
        if (SchemaOf(db, failure) != MaxStrokesColumnSchema)
            return;
        Execute(db, CreatePlaysTable("PlaysNew").c_str(), failure);
        Execute(db, std::format("INSERT INTO PlaysNew ({0}) SELECT {0} FROM Plays", PlaysColumns).c_str(), failure);
        Execute(db, CreatePlayModeOptionsTable, failure);
        Execute(db,
                "INSERT INTO PlayModeOptions (PlayId, Key, Value) SELECT Id, 'maxStrokes', MaxStrokes FROM Plays "
                "WHERE Mode = 'Taiko'",
                failure);
        Execute(db, "DROP TABLE Plays", failure); // Drops PatternHistory with it.
        Execute(db, "ALTER TABLE PlaysNew RENAME TO Plays", failure);
        Execute(db, CreatePatternHistoryIndex, failure);
        SetSchema(db, ModeOptionsSchema, failure);
        transaction.Commit();
    }
    // Schema 5 -> 6 in one transaction: the empty Replays table is added and nothing else changes.
    void AddReplaysTable(sqlite3 *db, Failure &failure)
    {
        Transaction transaction(db, failure);
        // Another connection may have added it while this one waited for the write lock.
        if (SchemaOf(db, failure) != ModeOptionsSchema)
            return;
        Execute(db, CreateReplaysTable, failure);
        SetSchema(db, ReplaysSchema, failure);
        transaction.Commit();
    }
    // Schema 6 -> 7 (below, after the row helpers it uses).
    void AddJudgementsTable(sqlite3 *db, Failure &failure);
    // Schema 7 -> 8 in one transaction: the chart versions are added; every play keeps an empty version until its
    // pattern is seen (UpdateChartVersions).
    void AddChartVersions(sqlite3 *db, Failure &failure)
    {
        Transaction transaction(db, failure);
        // Another connection may have added them while this one waited for the write lock.
        if (SchemaOf(db, failure) != JudgementsSchema)
            return;
        CreateChartVersions(db, failure);
        SetSchema(db, PlayRecordStore::SchemaVersion, failure);
        transaction.Commit();
    }
    void CreateSchema(sqlite3 *db, Failure &failure)
    {
        Transaction transaction(db, failure);
        // Another connection may have created it while this one waited for the write lock.
        if (SchemaOf(db, failure) != 0 || failure.Failed())
            return;
        Execute(db, CreatePlaysTable("IF NOT EXISTS Plays").c_str(), failure);
        Execute(db, CreatePlayModeOptionsTable, failure);
        Execute(db, CreateReplaysTable, failure);
        Execute(db, CreatePlayJudgementsTable, failure);
        Execute(db, CreatePatternHistoryIndex, failure);
        // The same steps as a migration, so a new and a migrated database have the same Plays columns in one order.
        CreateChartVersions(db, failure);
        SetSchema(db, PlayRecordStore::SchemaVersion, failure);
        transaction.Commit();
    }
    // The open database at the current schema; null after a failure.
    Database Open(const std::filesystem::path &path, Failure &failure)
    {
        auto db = Connect(path, failure);
        if (failure.Failed())
            return db;
        int schema = SchemaOf(db.get(), failure);
        if (IsOldSchema(schema))
        {
            db.reset();
            DeleteOldDatabase(path, failure);
            db = Connect(path, failure);
            schema = SchemaOf(db.get(), failure);
        }
        if (schema == MaxStrokesColumnSchema)
        {
            MigrateMaxStrokesColumn(db.get(), failure);
            schema = SchemaOf(db.get(), failure);
        }
        if (schema == ModeOptionsSchema)
        {
            AddReplaysTable(db.get(), failure);
            schema = SchemaOf(db.get(), failure);
        }
        if (schema == ReplaysSchema)
        {
            AddJudgementsTable(db.get(), failure);
            schema = SchemaOf(db.get(), failure);
        }
        if (schema == JudgementsSchema)
        {
            AddChartVersions(db.get(), failure);
            schema = SchemaOf(db.get(), failure);
        }
        if (schema != 0 && schema != PlayRecordStore::SchemaVersion)
            failure.Set("Unsupported local record database version. Existing records were preserved.");
        DeleteSetAsideDatabases(path, failure);
        if (schema == 0)
            CreateSchema(db.get(), failure);
        if (failure.Failed())
            db.reset();
        return db;
    }
    // How a pattern path is stored: weakly canonical, lower case (Windows chart identity is case-insensitive),
    // UTF-8. Empty after a failure.
    std::string PathKey(const std::filesystem::path &path, Failure &failure)
    {
        std::error_code error;
        const auto canonical = std::filesystem::weakly_canonical(path, error);
        if (error)
        {
            failure.Set(FileSystemProblem(error, path));
            return {};
        }
        auto normalized = canonical.lexically_normal().generic_wstring();
        for (auto &ch : normalized)
            ch = static_cast<wchar_t>(std::towlower(ch));
        return utf8::ToUtf8Lossy(normalized);
    }
    void Text(sqlite3 *db, sqlite3_stmt *statement, int column, std::string_view value, Failure &failure)
    {
        if (!failure.Failed())
            failure.Check(db, sqlite3_bind_text(statement, column, value.data(), static_cast<int>(value.size()),
                                                SQLITE_TRANSIENT));
    }
    void Integer(sqlite3 *db, sqlite3_stmt *statement, int column, std::int64_t value, Failure &failure)
    {
        if (!failure.Failed())
            failure.Check(db, sqlite3_bind_int64(statement, column, value));
    }
    void Step(sqlite3 *db, sqlite3_stmt *statement, Failure &failure)
    {
        if (!failure.Failed())
            failure.Check(db, sqlite3_step(statement));
    }
    // Deletes the rows `sql` (DELETE ... WHERE <id column>=?) names; true when there were any.
    bool DeleteRows(sqlite3 *db, const char *sql, const std::int64_t id, Failure &failure)
    {
        auto statement = Prepare(db, sql, failure);
        Integer(db, statement.get(), 1, id, failure);
        Step(db, statement.get(), failure);
        return !failure.Failed() && sqlite3_changes(db) > 0;
    }
    // Replays.ChartHash keeps the play's chart version; before schema 8 it was the pattern file's hash
    // (TryChartFileHash), which UpdateChartVersions compares once.
    void SaveReplay(sqlite3 *db, const std::int64_t playId, const std::string &chartVersion,
                    const RecordedReplay &replay, Failure &failure)
    {
        auto s = Prepare(db, "INSERT INTO Replays (PlayId, ChartHash, Data) VALUES (?, ?, ?)", failure);
        Integer(db, s.get(), 1, playId, failure);
        Text(db, s.get(), 2, chartVersion, failure);
        // The record outlives the statement, so SQLite needs no copy of the bytes.
        if (!failure.Failed())
            failure.Check(db, sqlite3_bind_blob64(s.get(), 3, replay.data.data(), replay.data.size(), SQLITE_STATIC));
        Step(db, s.get(), failure);
    }
    // The counts of play `playId`, in order, through one statement.
    void SaveJudgements(sqlite3 *db, const std::int64_t playId, const std::vector<RecordJudgement> &judgements,
                        Failure &failure)
    {
        auto s = Prepare(db, "INSERT INTO PlayJudgements (PlayId, Position, Key, Count) VALUES (?, ?, ?, ?)", failure);
        for (std::size_t position = 0; position < judgements.size(); ++position)
        {
            if (!failure.Failed())
                failure.Check(db, sqlite3_reset(s.get()));
            Integer(db, s.get(), 1, playId, failure);
            Integer(db, s.get(), 2, static_cast<std::int64_t>(position), failure);
            Text(db, s.get(), 3, judgements[position].key, failure);
            Integer(db, s.get(), 4, static_cast<std::int64_t>(judgements[position].count), failure);
            Step(db, s.get(), failure);
        }
    }
    std::vector<RecordJudgement> ToRecordJudgements(const std::vector<JudgementCount> &counts)
    {
        std::vector<RecordJudgement> judgements;
        judgements.reserve(counts.size());
        for (const auto &count : counts)
            judgements.push_back({std::string(count.key), count.count});
        return judgements;
    }
    std::string ReadText(sqlite3_stmt *s, int column)
    {
        const auto *text = sqlite3_column_text(s, column);
        return text ? std::string(reinterpret_cast<const char *>(text),
                                  static_cast<std::size_t>(sqlite3_column_bytes(s, column)))
                    : std::string{};
    }
    // Play `id`'s option rows through `statement` (SELECT Key, Value ... WHERE PlayId=?), which is reset and reused
    // for each play of a page.
    ModeOptionValues ReadModeOptions(sqlite3 *db, sqlite3_stmt *statement, const std::int64_t id, Failure &failure)
    {
        ModeOptionValues values;
        if (failure.Failed() || !failure.Check(db, sqlite3_reset(statement)))
            return values;
        Integer(db, statement, 1, id, failure);
        int status{};
        while (!failure.Failed() && (status = sqlite3_step(statement)) == SQLITE_ROW)
        {
            const auto value = sqlite3_column_int64(statement, 1);
            const bool fits = value >= std::numeric_limits<int>::min() && value <= std::numeric_limits<int>::max();
            if (!fits)
                failure.Set(std::string(InvalidStoredModeOption));
            else
                values.Set(ReadText(statement, 0), static_cast<int>(value));
        }
        if (!failure.Failed())
            failure.Check(db, status);
        return values;
    }
    // Play `id`'s judgement counts in order through `statement` (SELECT Key, Count ... WHERE PlayId=? ORDER BY
    // Position), which is reset and reused for each play of a page.
    std::vector<RecordJudgement> ReadJudgements(sqlite3 *db, sqlite3_stmt *statement, const std::int64_t id,
                                                Failure &failure)
    {
        std::vector<RecordJudgement> judgements;
        if (failure.Failed() || !failure.Check(db, sqlite3_reset(statement)))
            return judgements;
        Integer(db, statement, 1, id, failure);
        int status{};
        while (!failure.Failed() && (status = sqlite3_step(statement)) == SQLITE_ROW)
        {
            const auto count = sqlite3_column_int64(statement, 1);
            if (count < 0)
                failure.Set("Invalid stored judgement count. Records were preserved.");
            else
                judgements.push_back({ReadText(statement, 0), static_cast<std::size_t>(count)});
        }
        if (!failure.Failed())
            failure.Check(db, status);
        return judgements;
    }
    // The record of the current row of a query over the Plays columns (defined with Query).
    std::optional<PlayRecord> ReadRecord(sqlite3_stmt *s, Failure &failure);
    // Schema 6 -> 7 in one transaction: PlayJudgements is added and each play's counts are read from its detail once
    // (RecordJudgementCounts). A play whose detail is damaged, whose columns do not read or whose mode this build lacks
    // keeps its row without counts.
    void AddJudgementsTable(sqlite3 *db, Failure &failure)
    {
        Transaction transaction(db, failure);
        // Another connection may have added it while this one waited for the write lock.
        if (SchemaOf(db, failure) != ReplaysSchema)
            return;
        Execute(db, CreatePlayJudgementsTable, failure);
        auto plays = Prepare(db, std::format("SELECT {} FROM Plays", PlaysColumns), failure);
        int status{};
        while (!failure.Failed() && (status = sqlite3_step(plays.get())) == SQLITE_ROW)
        {
            Failure row;
            auto record = ReadRecord(plays.get(), row);
            if (!record)
                continue;
            record->mode = ReadText(plays.get(), 3);
            record->detail = ReadText(plays.get(), 27);
            SaveJudgements(db, record->id, ToRecordJudgements(RecordJudgementCounts(*record)), failure);
        }
        if (!failure.Failed())
            failure.Check(db, status);
        plays.reset();
        SetSchema(db, JudgementsSchema, failure);
        transaction.Commit();
    }
    // A pattern's row in PatternVersions.
    struct PatternVersions
    {
        std::string current;
        std::optional<std::string> previous;
    };
    // The version kept hidden for plays from before schema 8 that were played on other pattern bytes than the ones
    // seen first. No chart version (64 hex digits) is this text, so no file can bring their records back.
    constexpr std::string_view EarlierVersion = "earlier";
    // The binding of an optional text: NULL when there is none.
    void OptionalText(sqlite3 *db, sqlite3_stmt *statement, int column, const std::optional<std::string> &value,
                      Failure &failure)
    {
        if (value)
            Text(db, statement, column, *value, failure);
        else if (!failure.Failed())
            failure.Check(db, sqlite3_bind_null(statement, column));
    }
    // The pattern's row, none without one (the pattern has had no record since schema 8).
    std::optional<PatternVersions> ReadVersions(sqlite3 *db, const std::string &pattern, Failure &failure)
    {
        auto s = Prepare(db, "SELECT CurrentVersion, PreviousVersion FROM PatternVersions WHERE Pattern=?", failure);
        Text(db, s.get(), 1, pattern, failure);
        const int status = failure.Failed() ? SQLITE_ERROR : sqlite3_step(s.get());
        if (failure.Failed() || !failure.Check(db, status) || status != SQLITE_ROW)
            return std::nullopt;
        PatternVersions versions{ReadText(s.get(), 0), std::nullopt};
        if (sqlite3_column_type(s.get(), 1) != SQLITE_NULL)
            versions.previous = ReadText(s.get(), 1);
        return versions;
    }
    // Whether `sql` (SELECT EXISTS(...) with `values` bound in order) answers yes.
    bool Exists(sqlite3 *db, const char *sql, const std::initializer_list<std::string_view> values, Failure &failure)
    {
        auto s = Prepare(db, sql, failure);
        int column = 1;
        for (const auto value : values)
            Text(db, s.get(), column++, value, failure);
        Step(db, s.get(), failure);
        return !failure.Failed() && sqlite3_column_int64(s.get(), 0) != 0;
    }
    bool HasRecords(sqlite3 *db, const std::string &pattern, const std::string_view version, Failure &failure)
    {
        return Exists(db, "SELECT EXISTS(SELECT 1 FROM Plays WHERE Pattern=? AND ChartVersion=?)", {pattern, version},
                      failure);
    }
    // Plays from before schema 8 whose pattern has not been seen since.
    bool HasUnversionedPlays(sqlite3 *db, const std::string &pattern, Failure &failure)
    {
        return Exists(db, "SELECT EXISTS(SELECT 1 FROM Plays WHERE Pattern=? AND ChartVersion IS NULL)", {pattern},
                      failure);
    }
    // What the pattern keeps once `version` is seen: it becomes current; the version it replaces becomes the previous
    // one when it has records; going back to the previous version leaves none unless the replaced one has records;
    // otherwise the previous version stays (DATA-01.15).
    PatternVersions NextVersions(const PatternVersions &now, const std::string &version, const bool currentHasRecords)
    {
        if (currentHasRecords)
            return {version, now.current};
        if (now.previous == version)
            return {version, std::nullopt};
        return {version, now.previous};
    }
    // The plays of the pattern that `kept` does not keep: a version of their own, neither the current nor the previous
    // one. Bound: the pattern, the current version, the previous one (NULL for none).
    constexpr std::string_view DroppedPlays =
        "Pattern=?1 AND ChartVersion IS NOT NULL AND ChartVersion<>?2 AND ChartVersion IS NOT ?3";
    Statement PrepareDropped(sqlite3 *db, const std::string &sql, const std::string &pattern,
                             const PatternVersions &kept, Failure &failure)
    {
        auto s = Prepare(db, sql, failure);
        Text(db, s.get(), 1, pattern, failure);
        Text(db, s.get(), 2, kept.current, failure);
        OptionalText(db, s.get(), 3, kept.previous, failure);
        return s;
    }
    std::size_t CountDropped(sqlite3 *db, const std::string &pattern, const PatternVersions &kept, Failure &failure)
    {
        auto s = PrepareDropped(db, std::format("SELECT COUNT(*) FROM Plays WHERE {}", DroppedPlays), pattern, kept,
                                failure);
        Step(db, s.get(), failure);
        return failure.Failed() ? 0 : static_cast<std::size_t>(sqlite3_column_int64(s.get(), 0));
    }
    // Deletes those plays with their option rows and replays; the store does not rely on the schema's cascade.
    void DeleteDropped(sqlite3 *db, const std::string &pattern, const PatternVersions &kept, Failure &failure)
    {
        for (const auto *table : {"PlayModeOptions", "Replays", "PlayJudgements"})
        {
            auto s = PrepareDropped(
                db, std::format("DELETE FROM {} WHERE PlayId IN (SELECT Id FROM Plays WHERE {})", table, DroppedPlays),
                pattern, kept, failure);
            Step(db, s.get(), failure);
        }
        auto s = PrepareDropped(db, std::format("DELETE FROM Plays WHERE {}", DroppedPlays), pattern, kept, failure);
        Step(db, s.get(), failure);
    }
    void WriteVersions(sqlite3 *db, const std::string &pattern, const PatternVersions &versions, Failure &failure)
    {
        auto s = Prepare(db, "INSERT OR REPLACE INTO PatternVersions (Pattern, CurrentVersion, PreviousVersion) "
                             "VALUES (?, ?, ?)", failure);
        Text(db, s.get(), 1, pattern, failure);
        Text(db, s.get(), 2, versions.current, failure);
        OptionalText(db, s.get(), 3, versions.previous, failure);
        Step(db, s.get(), failure);
    }
    // The first sighting of a pattern whose plays are from before schema 8: each gets `version`, unless its replay was
    // played on other pattern bytes than the file has now; those get EarlierVersion, which stays the hidden previous
    // version. The pattern file is hashed here once (TryChartFileHash, as replays kept it); when it cannot be, a play
    // with a replay cannot be shown to fit and is hidden the same way. Plays without a replay cannot be checked at all
    // and take the version (their YME was never known either).
    void AdoptEarlierPlays(sqlite3 *db, const ChartSighting &sighting, const std::string &pattern, Failure &failure)
    {
        const auto bytes = TryChartFileHash(sighting.pattern);
        auto s = Prepare(db,
                         "UPDATE Plays SET ChartVersion = CASE WHEN Id IN (SELECT PlayId FROM Replays WHERE ?2 IS NULL "
                         "OR ChartHash<>?2) THEN ?3 ELSE ?4 END WHERE Pattern=?1 AND ChartVersion IS NULL",
                         failure);
        Text(db, s.get(), 1, pattern, failure);
        OptionalText(db, s.get(), 2, bytes, failure);
        Text(db, s.get(), 3, EarlierVersion, failure);
        Text(db, s.get(), 4, sighting.version, failure);
        Step(db, s.get(), failure);
        PatternVersions versions{sighting.version, std::nullopt};
        if (HasRecords(db, pattern, EarlierVersion, failure))
            versions.previous = std::string(EarlierVersion);
        WriteVersions(db, pattern, versions, failure);
    }
    // One sighting inside the caller's transaction (UpdateChartVersions). `known` is the pattern's row; a pattern
    // without one and without plays from before schema 8 has nothing to keep.
    void SeeVersion(sqlite3 *db, const ChartSighting &sighting, const std::string &pattern,
                    const std::optional<PatternVersions> &known, Failure &failure)
    {
        if (!known)
        {
            if (HasUnversionedPlays(db, pattern, failure))
                AdoptEarlierPlays(db, sighting, pattern, failure);
            return;
        }
        if (known->current == sighting.version)
            return;
        const auto kept = NextVersions(*known, sighting.version, HasRecords(db, pattern, known->current, failure));
        DeleteDropped(db, pattern, kept, failure);
        WriteVersions(db, pattern, kept, failure);
    }
} // namespace
PlayRecord PlayRecord::From(const IPlayResult &result)
{
    const auto &s = result.Summary();
    PlayRecord r;
    r.playedAtMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    r.patternPath = s.patternPath;
    r.chartVersion = s.chartVersion.value_or(std::string{});
    r.mode = result.ModeId();
    r.accuracy = s.accuracy;
    r.score = s.score;
    r.totalNotes = s.totalNotes;
    r.processedNotes = s.processedNotes;
    r.maximumCombo = s.maximumCombo;
    r.completed = s.endReason == PlayEndReason::Completed;
    r.cleared = s.IsCleared();
    r.pauseMenuUsed = s.pauseMenuUsed;
    r.judgeLevel = s.judgementLevel;
    r.options = s.playOptions;
    r.globalOffset = s.globalOffset;
    // The result writes its own detail; the record's mode reads it back in LoadResult. Its counts, named by the
    // result, are kept apart for the record list.
    r.detail = result.SaveDetail();
    r.judgements = ToRecordJudgements(result.JudgementCounts());
    // Without the version nothing could tell later whether the replay still fits the chart.
    if (s.replay && s.chartVersion)
        r.replay = RecordedReplay{EncodeReplay(*s.replay)};
    return r;
}
PlayResultLoad PlayRecord::LoadKeptResult(std::string patternName) const
{
    if (detail.empty())
        return {};
    const auto reader = TryCreatePlayGameMode(mode);
    if (!reader)
        return {};
    PlayResultSummary s;
    s.patternPath = patternPath;
    s.patternName = std::move(patternName);
    s.accuracy = accuracy;
    s.score = score;
    s.totalNotes = totalNotes;
    s.processedNotes = processedNotes;
    s.maximumCombo = maximumCombo;
    s.judgementLevel = judgeLevel;
    s.playOptions = options;
    s.globalOffset = globalOffset;
    s.pauseMenuUsed = pauseMenuUsed;
    return reader->LoadResult(std::move(s), detail);
}
std::optional<std::string> PlayRecordStore::Save(const PlayRecord &r) const
{
    if (auto problem = r.options.Problem())
        return problem;
    // Without the version nothing could tell later whether the record still fits the chart.
    if (r.patternPath.empty() || r.mode.empty() || r.chartVersion.empty())
        return "A record requires a real pattern, its chart version and mode.";
    const bool judgeOverrideMismatch = r.options.judgeLevel && *r.options.judgeLevel != r.judgeLevel;
    constexpr auto largest = static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max());
    const bool judgementsFit = std::ranges::all_of(r.judgements, [](const auto &j) { return j.count <= largest; });
    const bool countsFit = r.totalNotes <= largest && r.maximumCombo <= largest && judgementsFit;
    if (r.processedNotes > r.totalNotes || !countsFit || judgeOverrideMismatch)
        return "Inconsistent play record summary.";
    // The record's mode's options, a missing one at its default, so that every record of a mode answers queries on
    // each of its options.
    auto modeOptions = r.options.modeOptions;
    const auto definitions = ModeOptionDefinitions(r.mode);
    FillModeOptionDefaults(modeOptions, definitions);
    if (auto problem = ModeOptionProblem(modeOptions, definitions))
        return problem;
    Failure failure;
    auto db = Open(path_, failure);
    const auto pattern = PathKey(r.patternPath, failure);
    const auto d = db.get();
    {
        // The pattern's versions, the play, its option rows and its replay are written together or not at all.
        Transaction transaction(d, failure);
        SeeVersion(d, {r.patternPath, r.chartVersion}, pattern, ReadVersions(d, pattern, failure), failure);
        // The pattern's first record since schema 8 makes its row.
        {
            auto first = Prepare(d, "INSERT OR IGNORE INTO PatternVersions (Pattern, CurrentVersion) VALUES (?, ?)",
                                 failure);
            Text(d, first.get(), 1, pattern, failure);
            Text(d, first.get(), 2, r.chartVersion, failure);
            Step(d, first.get(), failure);
        }
        auto s = Prepare(d, "INSERT INTO Plays VALUES(NULL,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                         failure);
        const auto integer = [&](int index, std::int64_t value) { Integer(d, s.get(), index, value, failure); };
        const auto number = [&](int index, double value) {
            if (!failure.Failed())
                failure.Check(d, sqlite3_bind_double(s.get(), index, value));
        };
        integer(1, r.playedAtMilliseconds);
        Text(d, s.get(), 2, pattern, failure);
        Text(d, s.get(), 3, r.mode, failure);
        integer(4, r.accuracy.Units());
        integer(5, static_cast<std::int64_t>(r.totalNotes));
        integer(6, static_cast<std::int64_t>(r.processedNotes));
        integer(7, r.completed);
        integer(8, r.cleared);
        integer(9, r.pauseMenuUsed);
        number(10, r.judgeLevel.Value());
        const auto &o = r.options;
        number(11, o.scrollSpeed);
        integer(12, o.scrollUnit == PlayOptions::ScrollUnit::Bpm);
        integer(13, o.ignoreScrollEffects);
        integer(14, o.metronome);
        integer(15, o.mirror);
        integer(16, o.random.enabled);
        Text(d, s.get(), 17, std::to_string(o.random.seed), failure);
        number(18, o.random.attemptProbability * 100);
        number(19, o.accelerate);
        integer(20, o.preserveMusicPitch);
        integer(21, o.preserveHitSoundPitch);
        integer(22, o.judgeLevel.has_value());
        integer(23, r.globalOffset.count());
        integer(24, r.score);
        integer(25, static_cast<std::int64_t>(r.maximumCombo));
        integer(26, static_cast<std::int64_t>(o.hpGauge));
        Text(d, s.get(), 27, r.detail, failure);
        Text(d, s.get(), 28, r.chartVersion, failure);
        Step(d, s.get(), failure);
        const auto playId = failure.Failed() ? std::int64_t{} : sqlite3_last_insert_rowid(d);
        auto option = Prepare(d, "INSERT INTO PlayModeOptions (PlayId, Key, Value) VALUES (?, ?, ?)", failure);
        for (const auto &[key, value] : modeOptions.All())
        {
            if (!failure.Failed())
                failure.Check(d, sqlite3_reset(option.get()));
            Integer(d, option.get(), 1, playId, failure);
            Text(d, option.get(), 2, key, failure);
            Integer(d, option.get(), 3, value, failure);
            Step(d, option.get(), failure);
        }
        SaveJudgements(d, playId, r.judgements, failure);
        if (r.replay)
            SaveReplay(d, playId, r.chartVersion, *r.replay, failure);
        // Finalized before COMMIT, so that no statement keeps the write open.
        option.reset();
        s.reset();
        transaction.Commit();
    }
    return failure.Take();
}
std::optional<std::string> PlayRecordStore::ValidateQuery(std::string_view condition, std::string_view mode)
{
    const auto definitions = ModeOptionDefinitions(mode);
    auto parsed = RecordCondition::Parse(condition, definitions);
    if (auto *problem = std::get_if<std::string>(&parsed))
        return std::move(*problem);
    return std::nullopt;
}
namespace
{
    // The record of the current row of a page query (every Plays column but the detail), or nothing when a stored
    // value is out of range (failure says which).
    std::optional<PlayRecord> ReadRecord(sqlite3_stmt *s, Failure &failure)
    {
        PlayRecord r;
        const auto integer = [&](int c) { return sqlite3_column_int64(s, c); };
        const auto number = [&](int c) { return sqlite3_column_double(s, c); };
        r.id = integer(0);
        r.playedAtMilliseconds = integer(1);
        const bool accuracyInRange = integer(4) >= 0 && integer(4) <= AccuracyScore::MaximumUnits;
        const bool noteCountsValid = integer(5) >= 0 && integer(6) >= 0 && integer(6) <= integer(5);
        const bool scoreValid = integer(24) >= 0 && integer(24) <= std::numeric_limits<std::uint32_t>::max();
        const bool comboValid = integer(25) >= 0 && integer(26) >= 0;
        const auto judgeLevel = JudgeLevel::From(number(10));
        if (!accuracyInRange || !noteCountsValid)
            failure.Set("Invalid stored accuracy or note count. Records were preserved.");
        if (!scoreValid || !comboValid || !judgeLevel)
            failure.Set("Invalid stored score, combo, HP gauge or judge level. Records were preserved.");
        for (const int column : {7, 8, 9, 12, 13, 14, 15, 16, 20, 21, 22})
            if (integer(column) != 0 && integer(column) != 1)
                failure.Set("Invalid stored option flag. Records were preserved.");
        if (failure.Failed())
            return std::nullopt;
        r.accuracy = AccuracyScore::FromUnits(static_cast<std::uint32_t>(integer(4)));
        r.totalNotes = static_cast<std::size_t>(integer(5));
        r.processedNotes = static_cast<std::size_t>(integer(6));
        r.completed = integer(7) != 0;
        r.cleared = integer(8) != 0;
        r.pauseMenuUsed = integer(9) != 0;
        r.judgeLevel = *judgeLevel;
        auto &o = r.options;
        o.scrollSpeed = number(11);
        o.scrollUnit = integer(12) ? PlayOptions::ScrollUnit::Bpm : PlayOptions::ScrollUnit::Multiplier;
        o.ignoreScrollEffects = integer(13) != 0;
        o.metronome = integer(14) != 0;
        o.mirror = integer(15) != 0;
        o.random.enabled = integer(16) != 0;
        const auto seed = ReadText(s, 17);
        const auto parsed = std::from_chars(seed.data(), seed.data() + seed.size(), o.random.seed);
        if (parsed.ec != std::errc{} || parsed.ptr != seed.data() + seed.size())
        {
            failure.Set("Invalid record seed.");
            return std::nullopt;
        }
        o.random.attemptProbability = number(18) / 100;
        o.accelerate = number(19);
        o.preserveMusicPitch = integer(20) != 0;
        o.preserveHitSoundPitch = integer(21) != 0;
        if (integer(22))
            o.judgeLevel = r.judgeLevel;
        r.globalOffset = RhythmDuration{integer(23)};
        r.score = static_cast<std::uint32_t>(integer(24));
        r.maximumCombo = static_cast<std::size_t>(integer(25));
        o.hpGauge = static_cast<HpGaugeKind>(std::min<std::int64_t>(integer(26), 255));
        return r;
    }
    // Whether the database file is there; a store call on a database that was never written reads nothing.
    std::optional<bool> DatabaseExists(const std::filesystem::path &path, Failure &failure)
    {
        std::error_code error;
        const bool exists = std::filesystem::exists(path, error);
        if (error)
        {
            failure.Set(FileSystemProblem(error, path));
            return std::nullopt;
        }
        return exists;
    }
} // namespace
std::variant<std::vector<PlayRecord>, std::string> PlayRecordStore::Query(const std::filesystem::path &pattern,
                                                                          std::string_view mode,
                                                                          std::string_view conditionText,
                                                                          std::size_t offset, std::size_t limit) const
{
    if (!limit || limit > MaximumPageSize || offset > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return std::string("Invalid record page.");
    // Records are read per mode, so the condition may name that mode's own options.
    const auto definitions = ModeOptionDefinitions(mode);
    auto condition = RecordCondition::Parse(conditionText, definitions);
    if (auto *problem = std::get_if<std::string>(&condition))
        return std::move(*problem);
    const auto &expression = std::get<RecordCondition>(condition);
    Failure failure;
    const auto exists = DatabaseExists(path_, failure);
    if (exists == false)
        return std::vector<PlayRecord>{};
    auto db = Open(path_, failure);
    const auto key = PathKey(pattern, failure);
    const auto d = db.get();
    // Every column but the detail, which LoadDetail reads for one record.
    auto s = Prepare(d,
                     "SELECT Id, PlayedAt, Pattern, Mode, Accuracy, TotalNotes, ProcessedNotes, Completed, Cleared, "
                     "PauseMenuUsed, JudgeLevel, ScrollSpeed, ScrollUnit, IgnoreScrollEffects, Metronome, Mirror, Random, "
                     "RandomSeed, RandomProbability, Accelerate, PreserveMusicPitch, PreserveHitSoundPitch, JudgeOverride, "
                     "GlobalOffset, Score, MaximumCombo, HpGauge, ChartVersion FROM VisiblePlays WHERE Pattern=? AND "
                     "Mode=? AND (" +
                         expression.sql + ") ORDER BY Id DESC LIMIT ? OFFSET ?",
                     failure);
    Text(d, s.get(), 1, key, failure);
    Text(d, s.get(), 2, mode, failure);
    int index = 3;
    for (const auto &v : expression.values)
        Text(d, s.get(), index++, v, failure);
    Integer(d, s.get(), index++, static_cast<std::int64_t>(limit), failure);
    Integer(d, s.get(), index, static_cast<std::int64_t>(offset), failure);
    auto options = Prepare(d, "SELECT Key, Value FROM PlayModeOptions WHERE PlayId=?", failure);
    auto judgements = Prepare(d, "SELECT Key, Count FROM PlayJudgements WHERE PlayId=? ORDER BY Position", failure);
    std::vector<PlayRecord> records;
    int status{};
    while (!failure.Failed() && (status = sqlite3_step(s.get())) == SQLITE_ROW)
    {
        auto r = ReadRecord(s.get(), failure);
        if (!r)
            break;
        r->patternPath = pattern;
        r->chartVersion = ReadText(s.get(), 27); // After the Plays columns ReadRecord reads.
        r->mode = mode;
        auto &o = r->options;
        o.modeOptions = ReadModeOptions(d, options.get(), r->id, failure);
        r->judgements = ReadJudgements(d, judgements.get(), r->id, failure);
        // A record of the mode before it declared an option has none stored; it played at the default.
        FillModeOptionDefaults(o.modeOptions, definitions);
        if (!failure.Failed() && ModeOptionProblem(o.modeOptions, definitions))
            failure.Set(std::string(InvalidStoredModeOption));
        if (auto problem = failure.Failed() ? std::nullopt : o.Problem())
            failure.Set(std::move(*problem));
        if (failure.Failed())
            break;
        records.push_back(std::move(*r));
    }
    if (!failure.Failed())
        failure.Check(d, status);
    if (auto problem = failure.Take())
        return std::move(*problem);
    return records;
}
namespace
{
    // The patterns that have something to keep, with their current version: a row in PatternVersions, or (none) only
    // plays from before schema 8.
    std::map<std::string, std::optional<std::string>> KeptPatterns(sqlite3 *db, Failure &failure)
    {
        std::map<std::string, std::optional<std::string>> patterns;
        auto s = Prepare(db, "SELECT Pattern, CurrentVersion FROM PatternVersions UNION ALL SELECT DISTINCT Pattern, "
                             "NULL FROM Plays WHERE ChartVersion IS NULL", failure);
        int status{};
        while (!failure.Failed() && (status = sqlite3_step(s.get())) == SQLITE_ROW)
        {
            // A row comes first and names the current version.
            const bool listed = sqlite3_column_type(s.get(), 1) != SQLITE_NULL;
            patterns.try_emplace(ReadText(s.get(), 0), listed ? std::optional{ReadText(s.get(), 1)} : std::nullopt);
        }
        if (!failure.Failed())
            failure.Check(db, status);
        return patterns;
    }
} // namespace
std::optional<std::string> PlayRecordStore::UpdateChartVersions(const std::span<const ChartSighting> sightings) const
{
    Failure failure;
    const auto exists = DatabaseExists(path_, failure);
    if (exists == false)
        return std::nullopt;
    auto db = Open(path_, failure);
    const auto d = db.get();
    // The keys are made before the write lock is taken (each asks the file system), and only for patterns with
    // something to keep: a scan sees every pattern of the Songs folder. A pattern still at its version needs no write,
    // so a scan of unchanged files takes no write lock.
    const auto kept = KeptPatterns(d, failure);
    std::vector<std::pair<const ChartSighting *, std::string>> seen;
    for (const auto &sighting : sightings)
    {
        Failure keyFailure;
        auto key = kept.empty() || sighting.version.empty() ? std::string{} : PathKey(sighting.pattern, keyFailure);
        const auto found = keyFailure.Failed() ? kept.end() : kept.find(key);
        if (found != kept.end() && found->second != sighting.version)
            seen.emplace_back(&sighting, std::move(key));
    }
    if (!seen.empty())
    {
        Transaction transaction(d, failure);
        for (const auto &[sighting, key] : seen)
            SeeVersion(d, *sighting, key, ReadVersions(d, key, failure), failure);
        transaction.Commit();
    }
    return failure.Take();
}
std::variant<std::size_t, std::string> PlayRecordStore::CountDeletedBy(const ChartSighting &sighting) const
{
    Failure failure;
    const auto exists = DatabaseExists(path_, failure);
    if (exists == false)
        return std::size_t{};
    auto db = Open(path_, failure);
    const auto d = db.get();
    const auto key = PathKey(sighting.pattern, failure);
    const auto known = ReadVersions(d, key, failure);
    std::size_t count{};
    // Without a row nothing is deleted: plays from before schema 8 only get a version.
    if (known && known->current != sighting.version)
    {
        const bool currentHasRecords = HasRecords(d, key, known->current, failure);
        count = CountDropped(d, key, NextVersions(*known, sighting.version, currentHasRecords), failure);
    }
    if (auto problem = failure.Take())
        return std::move(*problem);
    return count;
}
std::variant<bool, std::string> PlayRecordStore::Delete(const std::int64_t id) const
{
    Failure failure;
    const auto exists = DatabaseExists(path_, failure);
    if (exists == false)
        return false;
    auto db = Open(path_, failure);
    const auto d = db.get();
    bool deleted{};
    {
        // The option rows and the replay go with the play, in the same transaction: the store does not turn foreign
        // keys on, so the schema's cascade is not relied on, and a later play could reuse the id.
        Transaction transaction(d, failure);
        static_cast<void>(DeleteRows(d, "DELETE FROM PlayModeOptions WHERE PlayId=?", id, failure));
        static_cast<void>(DeleteRows(d, "DELETE FROM PlayJudgements WHERE PlayId=?", id, failure));
        static_cast<void>(DeleteRows(d, "DELETE FROM Replays WHERE PlayId=?", id, failure));
        deleted = DeleteRows(d, "DELETE FROM Plays WHERE Id=?", id, failure);
        transaction.Commit();
    }
    if (auto problem = failure.Take())
        return std::move(*problem);
    return deleted;
}

std::variant<RecordDetail, std::string> PlayRecordStore::LoadDetail(std::int64_t id) const
{
    Failure failure;
    const auto exists = DatabaseExists(path_, failure);
    if (exists == false)
        return RecordDetail{};
    auto db = Open(path_, failure);
    const auto d = db.get();
    auto s = Prepare(d, "SELECT Detail FROM VisiblePlays WHERE Id=?", failure);
    Integer(d, s.get(), 1, id, failure);
    const int status = failure.Failed() ? SQLITE_ERROR : sqlite3_step(s.get());
    if (!failure.Failed())
        failure.Check(d, status);
    if (auto problem = failure.Take())
        return std::move(*problem);
    return RecordDetail{status == SQLITE_ROW ? ReadText(s.get(), 0) : std::string{}};
}

std::variant<std::optional<RecordedReplay>, std::string> PlayRecordStore::LoadReplay(const std::int64_t id) const
{
    Failure failure;
    const auto exists = DatabaseExists(path_, failure);
    if (exists == false)
        return std::nullopt;
    auto db = Open(path_, failure);
    const auto d = db.get();
    auto s = Prepare(d, "SELECT Data FROM Replays WHERE PlayId=?1 AND EXISTS(SELECT 1 FROM VisiblePlays WHERE Id=?1)",
                     failure);
    Integer(d, s.get(), 1, id, failure);
    const int status = failure.Failed() ? SQLITE_ERROR : sqlite3_step(s.get());
    if (!failure.Failed())
        failure.Check(d, status);
    if (auto problem = failure.Take())
        return std::move(*problem);
    if (status != SQLITE_ROW)
        return std::nullopt;
    RecordedReplay replay;
    // The pointer is null for an empty blob.
    const auto *data = static_cast<const std::byte *>(sqlite3_column_blob(s.get(), 0));
    const auto size = static_cast<std::size_t>(sqlite3_column_bytes(s.get(), 0));
    if (data != nullptr)
        replay.data.assign(data, data + size);
    return replay;
}
