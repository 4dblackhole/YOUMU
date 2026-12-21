#pragma once
#include "Mode/Results/IPlayResult.h"
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// A record's replay as the database keeps it. It belongs to its record's chart version.
struct RecordedReplay
{
    std::vector<std::byte> data; // EncodeReplay's bytes.
};
// A record's saved result detail as the database keeps it; empty when the record keeps none.
struct RecordDetail
{
    std::string text;
};
// One judgement count a record keeps beside its detail, named as the play's result named it
// (IPlayResult::JudgementCounts: the mode decides the names and their order).
struct RecordJudgement
{
    std::string key;
    std::size_t count{};
    friend bool operator==(const RecordJudgement &, const RecordJudgement &) = default;
};
struct PlayRecord
{
    std::int64_t id{}, playedAtMilliseconds{};
    std::filesystem::path patternPath;
    // The chart version (ChartVersionOf) of the pattern and effect files played. Only records of the pattern's current
    // version are read back (DATA-01.15).
    std::string chartVersion;
    std::string mode;
    AccuracyScore accuracy;
    std::uint32_t score{};
    std::size_t totalNotes{}, processedNotes{}, maximumCombo{};
    bool completed{}, cleared{}, pauseMenuUsed{};
    JudgeLevel judgeLevel;
    PlayOptions options;
    RhythmDuration globalOffset{};
    // The mode's saved result detail (judgement counts, timing samples, HP curve and so on).
    // Query leaves it empty; PlayRecordStore::LoadDetail reads it for one record.
    std::string detail;
    // The judgement counts the record list shows, kept apart from the detail so a page reads them without it. Empty
    // when the play's counts could not be read (a record moved from schema 6 whose detail is damaged or whose mode is
    // not installed).
    std::vector<RecordJudgement> judgements;
    // None for a play that cannot be played again (AttemptReplay) and for records of earlier builds. Query leaves it
    // empty; PlayRecordStore::LoadReplay reads it for one record.
    std::optional<RecordedReplay> replay;
    static PlayRecord From(const IPlayResult &result);
    // The result screen's data again: these columns plus the mode's detail, with the chart's
    // pattern name the caller knows. No result and no problem when the record keeps no detail (none was saved, the
    // record is gone, or its mode is not installed); the problem when the detail is damaged.
    [[nodiscard]] PlayResultLoad LoadKeptResult(std::string patternName = {}) const;
};
// A pattern's files as someone just read them: its path and their chart version (ChartVersionOf).
struct ChartSighting
{
    std::filesystem::path pattern;
    std::string version;
};
class PlayRecordStore final
{
  public:
    // Each record keeps the chart version it was played on, and only the records of a pattern's current version are
    // read back (VisiblePlays); the records of one previous version stay hidden so that going back to it shows them
    // again, and older ones are deleted (DATA-01.15). PatternVersions keeps each pattern's current and previous
    // version; a pattern gets a row with its first record.
    // Schema 8 keeps the score, maximum combo, HP gauge, the mode's result detail and the chart version of plays
    // judged by the BAD-recovery rules (GAME-05) in Plays, each play's mode options (ModeOptionDefinition, such as
    // Taiko's max strokes) as key/value rows in PlayModeOptions, its judgement counts as ordered key/count rows in
    // PlayJudgements, its replay in Replays and each pattern's versions in PatternVersions. A schema 4 database (Max
    // strokes as a Plays column), 5 (no Replays), 6 (no PlayJudgements) or 7 (no chart versions) is migrated in place
    // on open, one version at a time, each step in one transaction that keeps every record; the plays recorded before
    // schema 6 have no replay, step 6 -> 7 reads each play's counts from its detail once (none for a damaged detail or
    // a mode this build lacks), and the plays recorded before schema 8 get their version when their pattern is first
    // seen (UpdateChartVersions). A schema 1..3 database holds records of earlier rules: it is deleted on open with its
    // -journal/-wal/-shm files and the store starts empty (user decision: drop them all). Databases earlier builds set
    // aside beside it, named exactly
    // `<name>.v<digits>[ (<digits>)].sqlite3` (and their -journal/-wal/-shm files), are deleted as well.
    // A failed deletion leaves the files and fails the call. Per-pattern offsets live in their own file and are not
    // touched. Every call returns its failure (a SQLite or file error, a damaged record; UTF-8, shown to the player)
    // instead of throwing.
    static constexpr int SchemaVersion = 8;
    explicit PlayRecordStore(std::filesystem::path database) : path_(std::move(database))
    {
    }
    // Stores the record with its mode options, judgement counts and replay; an option the record's mode declares but
    // the record lacks is saved at its default. The record's version becomes its pattern's current one first, as
    // UpdateChartVersions would make it, in the same transaction. Why it was not stored (an inconsistent record, a
    // database error), or
    // nothing.
    [[nodiscard]] std::optional<std::string> Save(const PlayRecord &record) const;
    // Supported conditions: named option comparisons, AND/OR/NOT, parentheses. The option keys `mode` declares
    // (case-insensitive, e.g. maxstrokes for Taiko) compare like numbers.
    // Unknown fields, arbitrary SQL and ill-typed values are rejected: this says why, and Query returns the same
    // message.
    [[nodiscard]] static std::optional<std::string> ValidateQuery(std::string_view condition,
                                                                  std::string_view mode = {});
    // One page (limit 1..100) of the pattern's records of `mode` on its current version, newest first, with their mode
    // options and judgement counts but no detail or replay, or why it cannot be read.
    [[nodiscard]] std::variant<std::vector<PlayRecord>, std::string> Query(const std::filesystem::path &pattern,
                                                                           std::string_view mode,
                                                                           std::string_view condition,
                                                                           std::size_t offset, std::size_t limit) const;
    // The saved result detail of record `id` (empty when the record keeps none, is gone or is hidden), or why it cannot
    // be read.
    [[nodiscard]] std::variant<RecordDetail, std::string> LoadDetail(std::int64_t id) const;
    // The replay of record `id` (none when the record keeps none, is gone or is hidden), or why it cannot be read.
    [[nodiscard]] std::variant<std::optional<RecordedReplay>, std::string> LoadReplay(std::int64_t id) const;
    // The patterns' files were read as these versions (a scan of the Songs folder, an editor save). Each pattern that
    // has records and a new version moves to it: the version it had becomes the previous one when it has records (a
    // version nobody played does not), going back to the previous version shows its records again, and the records of
    // any other version are deleted with their option rows and replays. Records from before schema 8 get their version
    // here the first time: the current one when their replay was played on the same pattern bytes or they have no
    // replay, otherwise one that stays hidden as the previous version. One transaction; a path whose key cannot be made
    // is left as it is. Why it failed, or nothing.
    [[nodiscard]] std::optional<std::string> UpdateChartVersions(std::span<const ChartSighting> sightings) const;
    // How many records UpdateChartVersions would delete for this one sighting (the editor asks before it saves), or
    // why that cannot be read.
    [[nodiscard]] std::variant<std::size_t, std::string> CountDeletedBy(const ChartSighting &sighting) const;
    // Removes record `id`, its mode option rows and its replay for good (there is no recycle bin): false when it was
    // already gone, or why it could not, leaving the record where it was.
    [[nodiscard]] std::variant<bool, std::string> Delete(std::int64_t id) const;

  private:
    std::filesystem::path path_;
};
