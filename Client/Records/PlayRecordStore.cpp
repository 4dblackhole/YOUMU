#include "PlayRecordStore.h"
#include "App/FileAccess.h"
#include "App/SqliteAccess.h"
#include "RecordCondition.h"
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
#include <set>
#include <string_view>
#include <utility>

using namespace sqlite_access;

namespace
{
    constexpr std::size_t MaximumPageSize = 100;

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
    // Every schema before KeptSchemaVersion holds records judged by earlier rules, whose accuracy and score cannot be
    // compared with today's (user decision: drop them all). The file is deleted and a fresh one starts.
    [[nodiscard]] bool IsOldSchema(int schema) noexcept
    {
        return schema > 0 && schema < PlayRecordStore::KeptSchemaVersion;
    }
    // ChartVersion is the version a play was played on (DATA-01.15).
    constexpr const char *CreatePlaysTable =
        "CREATE TABLE IF NOT EXISTS Plays (Id INTEGER PRIMARY KEY, PlayedAt INTEGER NOT NULL, Pattern TEXT NOT NULL, "
        "Mode TEXT NOT NULL, Accuracy INTEGER NOT NULL, TotalNotes INTEGER NOT NULL, ProcessedNotes INTEGER NOT NULL, "
        "Completed INTEGER NOT NULL, Cleared INTEGER NOT NULL, PauseMenuUsed INTEGER NOT NULL, JudgeLevel REAL NOT "
        "NULL, ScrollSpeed REAL NOT NULL, ScrollUnit INTEGER NOT NULL, IgnoreScrollEffects INTEGER NOT NULL, Metronome "
        "INTEGER NOT NULL, Mirror INTEGER NOT NULL, Random INTEGER NOT NULL, RandomSeed TEXT NOT NULL, "
        "RandomProbability REAL NOT NULL, Accelerate REAL NOT NULL, PreserveMusicPitch INTEGER NOT NULL, "
        "PreserveHitSoundPitch INTEGER NOT NULL, JudgeOverride INTEGER NOT NULL, GlobalOffset INTEGER NOT NULL, "
        "Score INTEGER NOT NULL, MaximumCombo INTEGER NOT NULL, HpGauge INTEGER NOT NULL, Detail TEXT NOT NULL, "
        "ChartVersion TEXT NOT NULL, JudgedHpGauge INTEGER NOT NULL DEFAULT 0)";
    // Schema 10 added the gauge that decided a play (HpGaugeKind), last as a new table has it. The plays of schema 9
    // were played with the gauge before today's: 0, HpGaugeKind::Legacy.
    constexpr const char *AddJudgedHpGauge = "ALTER TABLE Plays ADD COLUMN JudgedHpGauge INTEGER NOT NULL DEFAULT 0";
    // One row per option a play's mode declares. The store never turns foreign keys on, so the cascade is not
    // relied on: Delete removes a play's rows itself.
    constexpr const char *CreatePlayModeOptionsTable =
        "CREATE TABLE IF NOT EXISTS PlayModeOptions (PlayId INTEGER NOT NULL REFERENCES Plays(Id) ON DELETE CASCADE, "
        "Key TEXT NOT NULL, Value INTEGER NOT NULL, PRIMARY KEY(PlayId, Key))";
    // At most one replay per play, with the chart version it was played on (ChartHash) and EncodeReplay's bytes. As with
    // the option rows, Delete removes it itself.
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
    // DATA-01.15: a pattern path's row names its current version and the one previous version whose records are kept
    // hidden (none when there is none).
    constexpr const char *CreatePatternVersionsTable =
        "CREATE TABLE IF NOT EXISTS PatternVersions (Pattern TEXT PRIMARY KEY, CurrentVersion TEXT NOT NULL, "
        "PreviousVersion TEXT)";
    // Only builds that find records by path read this index and the view; without them those builds could not open a
    // database made here, which has the same schema.
    constexpr const char *CreatePlayVersionsIndex =
        "CREATE INDEX IF NOT EXISTS PlayVersions ON Plays(Pattern, ChartVersion)";
    constexpr const char *CreateVisiblePlaysView =
        "CREATE VIEW IF NOT EXISTS VisiblePlays AS SELECT Plays.* FROM Plays JOIN PatternVersions ON "
        "PatternVersions.Pattern = Plays.Pattern AND PatternVersions.CurrentVersion = Plays.ChartVersion";
    // Records are found by their chart's version.
    constexpr const char *CreateChartPlaysIndex =
        "CREATE INDEX IF NOT EXISTS ChartPlays ON Plays(ChartVersion, Mode)";
    void CreateChartVersions(sqlite3 *db, Failure &failure)
    {
        Execute(db, CreatePatternVersionsTable, failure);
        Execute(db, CreatePlayVersionsIndex, failure);
        Execute(db, CreateVisiblePlaysView, failure);
        Execute(db, CreateChartPlaysIndex, failure);
    }
    void CreateSchema(sqlite3 *db, Failure &failure)
    {
        Transaction transaction(db, failure);
        // Another connection may have created it while this one waited for the write lock.
        if (SchemaOf(db, failure) != 0 || failure.Failed())
            return;
        Execute(db, CreatePlaysTable, failure);
        Execute(db, CreatePlayModeOptionsTable, failure);
        Execute(db, CreateReplaysTable, failure);
        Execute(db, CreatePlayJudgementsTable, failure);
        CreateChartVersions(db, failure);
        SetSchema(db, PlayRecordStore::SchemaVersion, failure);
        transaction.Commit();
    }
    // Brings a database of KeptSchemaVersion to today's schema with every record as it is. One transaction: when a
    // step fails nothing has changed and the database is still of that version.
    void UpgradeSchema(sqlite3 *db, Failure &failure)
    {
        Transaction transaction(db, failure);
        // Another connection may have upgraded it while this one waited for the write lock.
        if (SchemaOf(db, failure) != PlayRecordStore::KeptSchemaVersion || failure.Failed())
            return;
        Execute(db, AddJudgedHpGauge, failure);
        SetSchema(db, PlayRecordStore::SchemaVersion, failure);
        transaction.Commit();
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
    // A database made by a build that found records by path lacks the index. It only makes reading faster, so a
    // database that cannot be written is read without it.
    void AddChartPlaysIndex(sqlite3 *db)
    {
        Failure unwritable;
        if (!Exists(db, "SELECT EXISTS(SELECT 1 FROM sqlite_master WHERE type='index' AND name='ChartPlays')", {},
                    unwritable))
            Execute(db, CreateChartPlaysIndex, unwritable);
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
        if (schema == PlayRecordStore::KeptSchemaVersion)
        {
            UpgradeSchema(db.get(), failure);
            schema = SchemaOf(db.get(), failure);
        }
        if (schema != 0 && schema != PlayRecordStore::SchemaVersion)
            failure.Set("Unsupported local record database version. Existing records were preserved.");
        DeleteSetAsideDatabases(path, failure);
        if (schema == 0)
            CreateSchema(db.get(), failure);
        if (failure.Failed())
            db.reset();
        else
            AddChartPlaysIndex(db.get());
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
    // Deletes the rows `sql` (DELETE ... WHERE <id column>=?) names; true when there were any.
    bool DeleteRows(sqlite3 *db, const char *sql, const std::int64_t id, Failure &failure)
    {
        auto statement = Prepare(db, sql, failure);
        Integer(db, statement.get(), 1, id, failure);
        Step(db, statement.get(), failure);
        return !failure.Failed() && sqlite3_changes(db) > 0;
    }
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
    // A pattern's row in PatternVersions.
    struct PatternVersions
    {
        std::string current;
        std::optional<std::string> previous;
    };
    // The binding of an optional text: NULL when there is none.
    void OptionalText(sqlite3 *db, sqlite3_stmt *statement, int column, const std::optional<std::string> &value,
                      Failure &failure)
    {
        if (value)
            Text(db, statement, column, *value, failure);
        else if (!failure.Failed())
            failure.Check(db, sqlite3_bind_null(statement, column));
    }
    // The pattern's row, none without one (the pattern has had no record).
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
    bool HasRecords(sqlite3 *db, const std::string_view version, Failure &failure)
    {
        return Exists(db, "SELECT EXISTS(SELECT 1 FROM Plays WHERE ChartVersion=?)", {version}, failure);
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
    // The versions a path's row lets go when it goes from `now` to `kept` and no other path keeps: only their records are
    // deleted. A copy of the chart in another folder, or one whose file is away, still has its row.
    std::vector<std::string> DroppedVersions(sqlite3 *db, const std::string &pattern, const PatternVersions &now,
                                             const PatternVersions &kept, Failure &failure)
    {
        std::vector<std::string> dropped{now.current};
        if (now.previous)
            dropped.push_back(*now.previous);
        std::erase_if(dropped, [&](const std::string &version) {
            const bool stays = version == kept.current || version == kept.previous;
            return stays || Exists(db, "SELECT EXISTS(SELECT 1 FROM PatternVersions WHERE Pattern<>?1 AND "
                                       "?2 IN (CurrentVersion, PreviousVersion))", {pattern, version}, failure);
        });
        return dropped;
    }
    std::size_t CountRecords(sqlite3 *db, const std::string &version, Failure &failure)
    {
        auto s = Prepare(db, "SELECT COUNT(*) FROM Plays WHERE ChartVersion=?", failure);
        Text(db, s.get(), 1, version, failure);
        Step(db, s.get(), failure);
        return failure.Failed() ? 0 : static_cast<std::size_t>(sqlite3_column_int64(s.get(), 0));
    }
    // Deletes the version's plays with their option rows and replays; the store does not rely on the schema's cascade.
    void DeleteRecords(sqlite3 *db, const std::string &version, Failure &failure)
    {
        const auto run = [&](const std::string &sql) {
            auto s = Prepare(db, sql, failure);
            Text(db, s.get(), 1, version, failure);
            Step(db, s.get(), failure);
        };
        for (const auto *table : {"PlayModeOptions", "Replays", "PlayJudgements"})
            run(std::format("DELETE FROM {} WHERE PlayId IN (SELECT Id FROM Plays WHERE ChartVersion=?)", table));
        run("DELETE FROM Plays WHERE ChartVersion=?");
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
    // One sighting of the path `pattern` inside the caller's transaction (UpdateChartVersions, Save).
    void SeeVersion(sqlite3 *db, const std::string &pattern, const std::string &version, Failure &failure)
    {
        const auto known = ReadVersions(db, pattern, failure);
        if (known && known->current == version)
            return;
        if (!known)
        {
            WriteVersions(db, pattern, {version, std::nullopt}, failure);
            return;
        }
        const auto kept = NextVersions(*known, version, HasRecords(db, known->current, failure));
        for (const auto &dropped : DroppedVersions(db, pattern, *known, kept, failure))
            DeleteRecords(db, dropped, failure);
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
    if (const HpGaugeState *const judged = s.JudgedHp())
        r.judgedGauge = judged->kind;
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
    s.judgedHpGauge = judgedGauge;
    return reader->LoadResult(std::move(s), detail);
}
std::variant<std::int64_t, std::string> PlayRecordStore::Save(const PlayRecord &r) const
{
    if (auto problem = r.options.Problem())
        return std::move(*problem);
    // Without the version nothing could tell later whether the record still fits the chart.
    if (r.patternPath.empty() || r.mode.empty() || r.chartVersion.empty())
        return std::string("A record requires a real pattern, its chart version and mode.");
    const bool judgeOverrideMismatch = r.options.judgeLevel && *r.options.judgeLevel != r.judgeLevel;
    constexpr auto largest = static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max());
    const bool judgementsFit = std::ranges::all_of(r.judgements, [](const auto &j) { return j.count <= largest; });
    const bool countsFit = r.totalNotes <= largest && r.maximumCombo <= largest && judgementsFit;
    if (r.processedNotes > r.totalNotes || !countsFit || judgeOverrideMismatch)
        return std::string("Inconsistent play record summary.");
    // The record's mode's options, a missing one at its default, so that every record of a mode answers queries on
    // each of its options.
    auto modeOptions = r.options.modeOptions;
    const auto definitions = ModeOptionDefinitions(r.mode);
    FillModeOptionDefaults(modeOptions, definitions);
    if (auto problem = ModeOptionProblem(modeOptions, definitions))
        return std::move(*problem);
    Failure failure;
    auto db = Open(path_, failure);
    const auto pattern = PathKey(r.patternPath, failure);
    const auto d = db.get();
    std::int64_t playId{};
    {
        // The pattern's versions (its first record makes its row), the play, its option rows and its replay are written
        // together or not at all.
        Transaction transaction(d, failure);
        SeeVersion(d, pattern, r.chartVersion, failure);
        auto s = Prepare(d, "INSERT INTO Plays VALUES(NULL,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                         failure);
        const auto integer = [&](int index, std::int64_t value) { Integer(d, s.get(), index, value, failure); };
        const auto number = [&](int index, double value) { Real(d, s.get(), index, value, failure); };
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
        Text(d, s.get(), 17, std::to_string(o.randomSeed), failure);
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
        integer(29, static_cast<std::int64_t>(r.judgedGauge));
        Step(d, s.get(), failure);
        playId = failure.Failed() ? std::int64_t{} : sqlite3_last_insert_rowid(d);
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
    if (auto problem = failure.Take())
        return std::move(*problem);
    return playId;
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
    // A stored gauge number as its kind; a number no kind has becomes one past the last, which PlayOptions::Problem
    // refuses.
    [[nodiscard]] HpGaugeKind StoredHpGauge(const std::int64_t stored) noexcept
    {
        const auto unknown = static_cast<std::int64_t>(HpGaugeDescriptions.size());
        return static_cast<HpGaugeKind>(std::clamp<std::int64_t>(stored, 0, unknown));
    }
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
        const auto parsed = std::from_chars(seed.data(), seed.data() + seed.size(), o.randomSeed);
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
        o.hpGauge = StoredHpGauge(integer(26));
        return r;
    }
    // The one comparison of two records (GAME-02.15): the higher record first. ?1 is the key of the judgement that
    // ranks equal scores (TieBreakJudgement); a play without that count comes after those with one.
    constexpr const char *HighestFirst =
        "Score DESC, (SELECT Count FROM PlayJudgements WHERE PlayId=Plays.Id AND Key=?1) DESC, Id DESC";
    // One value of a condition (RecordCondition::Value).
    void Bind(sqlite3 *db, sqlite3_stmt *statement, const int column, const std::string &value, Failure &failure)
    {
        Text(db, statement, column, value, failure);
    }
    void Bind(sqlite3 *db, sqlite3_stmt *statement, const int column, const double value, Failure &failure)
    {
        Real(db, statement, column, value, failure);
    }
    // The records a list shows: those of a chart's version (?2) in a mode (?3) that the condition lets through.
    std::string ListedRecords(const RecordCondition &condition)
    {
        return " FROM Plays WHERE ChartVersion=?2 AND Mode=?3 AND (" + condition.sql + ")";
    }
    // Binds what HighestFirst and ListedRecords name; returns the index of the statement's next value.
    int BindList(sqlite3 *db, sqlite3_stmt *statement, const std::string &version, const std::string_view mode,
                 const RecordCondition &condition, Failure &failure)
    {
        Text(db, statement, 1, TieBreakJudgement(mode), failure);
        Text(db, statement, 2, version, failure);
        Text(db, statement, 3, mode, failure);
        int index = 4;
        for (const auto &value : condition.values)
            std::visit([&](const auto &bound) { Bind(db, statement, index++, bound, failure); }, value);
        return index;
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
std::variant<std::vector<PlayRecord>, std::string> PlayRecordStore::Query(const ChartSighting &chart,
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
    const auto d = db.get();
    // Every column but the detail, which LoadDetail reads for one record.
    auto s = Prepare(d,
                     "SELECT Id, PlayedAt, Pattern, Mode, Accuracy, TotalNotes, ProcessedNotes, Completed, Cleared, "
                     "PauseMenuUsed, JudgeLevel, ScrollSpeed, ScrollUnit, IgnoreScrollEffects, Metronome, Mirror, Random, "
                     "RandomSeed, RandomProbability, Accelerate, PreserveMusicPitch, PreserveHitSoundPitch, JudgeOverride, "
                     "GlobalOffset, Score, MaximumCombo, HpGauge, ChartVersion, JudgedHpGauge" +
                         ListedRecords(expression) + " ORDER BY " + HighestFirst + " LIMIT ? OFFSET ?",
                     failure);
    const int next = BindList(d, s.get(), chart.version, mode, expression, failure);
    Integer(d, s.get(), next, static_cast<std::int64_t>(limit), failure);
    Integer(d, s.get(), next + 1, static_cast<std::int64_t>(offset), failure);
    auto options = Prepare(d, "SELECT Key, Value FROM PlayModeOptions WHERE PlayId=?", failure);
    auto judgements = Prepare(d, "SELECT Key, Count FROM PlayJudgements WHERE PlayId=? ORDER BY Position", failure);
    std::vector<PlayRecord> records;
    int status{};
    while (!failure.Failed() && (status = sqlite3_step(s.get())) == SQLITE_ROW)
    {
        auto r = ReadRecord(s.get(), failure);
        if (!r)
            break;
        r->patternPath = chart.pattern;
        r->chartVersion = ReadText(s.get(), 27); // After the Plays columns ReadRecord reads.
        r->judgedGauge = StoredHpGauge(sqlite3_column_int64(s.get(), 28));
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
std::variant<std::optional<std::size_t>, std::string> PlayRecordStore::PositionOf(const ChartSighting &chart,
                                                                                  const std::string_view mode,
                                                                                  const std::string_view conditionText,
                                                                                  const std::int64_t id) const
{
    auto condition = RecordCondition::Parse(conditionText, ModeOptionDefinitions(mode));
    if (auto *problem = std::get_if<std::string>(&condition))
        return std::move(*problem);
    const auto &expression = std::get<RecordCondition>(condition);
    Failure failure;
    std::optional<std::size_t> position;
    if (DatabaseExists(path_, failure) == false)
        return position;
    auto db = Open(path_, failure);
    const auto d = db.get();
    auto s = Prepare(d,
                     std::string("SELECT Position FROM (SELECT Id, ROW_NUMBER() OVER (ORDER BY ") + HighestFirst +
                         ") - 1 AS Position" + ListedRecords(expression) + ") WHERE Id=?",
                     failure);
    Integer(d, s.get(), BindList(d, s.get(), chart.version, mode, expression, failure), id, failure);
    const int status = failure.Failed() ? SQLITE_DONE : sqlite3_step(s.get());
    if (status == SQLITE_ROW)
        position = static_cast<std::size_t>(sqlite3_column_int64(s.get(), 0));
    failure.Check(d, status);
    if (auto problem = failure.Take())
        return std::move(*problem);
    return position;
}
namespace
{
    // The versions that have records.
    std::set<std::string> PlayedVersions(sqlite3 *db, Failure &failure)
    {
        std::set<std::string> versions;
        auto s = Prepare(db, "SELECT DISTINCT ChartVersion FROM Plays", failure);
        int status{};
        while (!failure.Failed() && (status = sqlite3_step(s.get())) == SQLITE_ROW)
            versions.insert(ReadText(s.get(), 0));
        if (!failure.Failed())
            failure.Check(db, status);
        return versions;
    }
    // The pattern paths with a row, each with its current version.
    std::map<std::string, std::string> KeptPatterns(sqlite3 *db, Failure &failure)
    {
        std::map<std::string, std::string> patterns;
        auto s = Prepare(db, "SELECT Pattern, CurrentVersion FROM PatternVersions", failure);
        int status{};
        while (!failure.Failed() && (status = sqlite3_step(s.get())) == SQLITE_ROW)
            patterns.try_emplace(ReadText(s.get(), 0), ReadText(s.get(), 1));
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
    // The keys are made before the write lock is taken (each asks the file system), and only when there are records to
    // keep: a scan sees every pattern of the Songs folder. A pattern still at its version needs no write, so a scan of
    // unchanged files takes no write lock.
    const auto kept = KeptPatterns(d, failure);
    const auto played = PlayedVersions(d, failure);
    std::vector<std::pair<const ChartSighting *, std::string>> seen;
    for (const auto &sighting : sightings)
    {
        const bool nothingKept = kept.empty() && played.empty();
        Failure keyFailure;
        auto key = nothingKept || sighting.version.empty() ? std::string{} : PathKey(sighting.pattern, keyFailure);
        if (key.empty() || keyFailure.Failed())
            continue;
        const auto found = kept.find(key);
        const bool moves = found == kept.end() ? played.contains(sighting.version) : found->second != sighting.version;
        if (moves)
            seen.emplace_back(&sighting, std::move(key));
    }
    if (!seen.empty())
    {
        Transaction transaction(d, failure);
        // The new paths first: a chart moved or copied there keeps its records when its old path changes in this scan.
        std::ranges::stable_partition(seen, [&kept](const auto &path) { return !kept.contains(path.second); });
        for (const auto &[sighting, key] : seen)
            SeeVersion(d, key, sighting->version, failure);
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
    if (known && known->current != sighting.version)
    {
        const auto next = NextVersions(*known, sighting.version, HasRecords(d, known->current, failure));
        for (const auto &dropped : DroppedVersions(d, key, *known, next, failure))
            count += CountRecords(d, dropped, failure);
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

namespace
{
    // Whether a play (of Plays) is one a chart's list shows now: some path has its version as the current one.
    constexpr std::string_view IsShown =
        "EXISTS(SELECT 1 FROM PatternVersions WHERE CurrentVersion=Plays.ChartVersion)";
} // namespace

std::variant<RecordDetail, std::string> PlayRecordStore::LoadDetail(std::int64_t id) const
{
    Failure failure;
    const auto exists = DatabaseExists(path_, failure);
    if (exists == false)
        return RecordDetail{};
    auto db = Open(path_, failure);
    const auto d = db.get();
    auto s = Prepare(d, std::format("SELECT Detail FROM Plays WHERE Id=? AND {}", IsShown), failure);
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
    auto s = Prepare(d, std::format("SELECT Data FROM Replays JOIN Plays ON Plays.Id=PlayId WHERE PlayId=? AND {}", IsShown),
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
