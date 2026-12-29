#pragma once
#include "Mode/Results/IPlayResult.h"
#include "Records/ChartSighting.h"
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
    // The chart version (ChartVersionOf) of the pattern and effect files played. A chart's records are the ones of its
    // version, wherever its files are (DATA-01.15).
    std::string chartVersion;
    std::string mode;
    AccuracyScore accuracy;
    std::uint32_t score{};
    std::size_t totalNotes{}, processedNotes{}, maximumCombo{};
    bool completed{}, cleared{}, pauseMenuUsed{};
    // The gauge that decided the play (PlayResultSummary::JudgedHp): with Floating the highest that passed. Legacy
    // for a play before today's gauges and for one that counted none.
    HpGaugeKind judgedGauge{HpGaugeKind::Legacy};
    JudgeLevel judgeLevel;
    PlayOptions options;
    RhythmDuration globalOffset{};
    // The mode's saved result detail (judgement counts, timing samples, HP curve and so on).
    // Query leaves it empty; PlayRecordStore::LoadDetail reads it for one record.
    std::string detail;
    // The judgement counts the record list shows, kept apart from the detail so a page reads them without it.
    std::vector<RecordJudgement> judgements;
    // None for a play that cannot be played again (AttemptReplay). Query leaves it empty;
    // PlayRecordStore::LoadReplay reads it for one record.
    std::optional<RecordedReplay> replay;
    static PlayRecord From(const IPlayResult &result);
    // The result screen's data again: these columns plus the mode's detail, with the chart's
    // pattern name the caller knows. No result and no problem when the record keeps no detail (none was saved, the
    // record is gone, or its mode is not installed); the problem when the detail is damaged.
    [[nodiscard]] PlayResultLoad LoadKeptResult(std::string patternName = {}) const;
};
class PlayRecordStore final
{
  public:
    // Each record keeps the chart version it was played on. A chart's records are those of the version its files have
    // now, whatever folder they were played in, so a moved or copied chart keeps them; the records of one previous
    // version stay hidden so that going back to it shows them again, and older ones are deleted (DATA-01.15).
    // PatternVersions keeps each pattern path's current and previous version. A path gets a row with its first record
    // or when a chart with records is seen there, and keeps it while its file is away. Records are deleted only when no
    // path has their version as its current or previous one.
    // Plays.Pattern is where a record was played. Builds before this one find records by it (through the view
    // VisiblePlays) in the same schema, so both read and write one database.
    // Schema 10 keeps the score, maximum combo, HP gauge, the gauge that decided the play, the mode's result detail and
    // the chart version of plays judged by today's rules (GAME-02, GAME-05) in Plays, each play's mode options (ModeOptionDefinition, such as
    // Taiko's max strokes) as key/value rows in PlayModeOptions, its judgement counts as ordered key/count rows in
    // PlayJudgements, its replay in Replays and each pattern's versions in PatternVersions. A schema 9 database
    // has the same plays without the deciding gauge and is upgraded on open with every record kept. An earlier schema
    // holds records of earlier rules: the database is deleted on open with its -journal/-wal/-shm files and the store starts
    // empty (user decision: drop them all). Databases earlier builds set aside beside it, named exactly
    // `<name>.v<digits>[ (<digits>)].sqlite3` (and their -journal/-wal/-shm files), are deleted as well.
    // A failed deletion leaves the files and fails the call. Per-pattern offsets live in their own file and are not
    // touched. Every call returns its failure (a SQLite or file error, a damaged record; UTF-8, shown to the player)
    // instead of throwing.
    // A database of KeptSchemaVersion is brought to SchemaVersion on open with every record as it is, in one
    // transaction (schema 10 added the gauge that decided a play).
    static constexpr int SchemaVersion = 10, KeptSchemaVersion = 9;
    explicit PlayRecordStore(std::filesystem::path database) : path_(std::move(database))
    {
    }
    // Stores the record with its mode options, judgement counts and replay; an option the record's mode declares but
    // the record lacks is saved at its default. The record's version becomes its pattern's current one first, as
    // UpdateChartVersions would make it, in the same transaction. The id it is stored under, or why it was not stored
    // (an inconsistent record, a database error).
    [[nodiscard]] std::variant<std::int64_t, std::string> Save(const PlayRecord &record) const;
    // Supported conditions: named option comparisons, AND/OR/NOT, parentheses. The option keys `mode` declares
    // (case-insensitive, e.g. maxstrokes for Taiko) compare like numbers.
    // Unknown fields, arbitrary SQL and ill-typed values are rejected: this says why, and Query returns the same
    // message.
    [[nodiscard]] static std::optional<std::string> ValidateQuery(std::string_view condition,
                                                                  std::string_view mode = {});
    // One page (limit 1..100) of the chart's records of `mode`, the highest first, with their mode options and judgement
    // counts but no detail or replay, or why it cannot be read. They are the records of chart.version (none for an
    // empty one) and carry chart.pattern as their path. The order (GAME-02.15) is
    // the score, then the count of the mode's TieBreakJudgement, then the later play; no two records are equal in it,
    // so pages neither skip nor repeat one.
    [[nodiscard]] std::variant<std::vector<PlayRecord>, std::string> Query(const ChartSighting &chart,
                                                                           std::string_view mode,
                                                                           std::string_view condition,
                                                                           std::size_t offset, std::size_t limit) const;
    // How many records come before record `id` in the list Query pages through with the same chart, mode and
    // condition: its place in it, from 0. Nothing when that list does not have it (the condition leaves it out, it is
    // gone or hidden), or why it cannot be read.
    [[nodiscard]] std::variant<std::optional<std::size_t>, std::string> PositionOf(const ChartSighting &chart,
                                                                                   std::string_view mode,
                                                                                   std::string_view condition,
                                                                                   std::int64_t id) const;
    // The saved result detail of record `id` (empty when the record keeps none, is gone or is hidden), or why it cannot
    // be read.
    [[nodiscard]] std::variant<RecordDetail, std::string> LoadDetail(std::int64_t id) const;
    // The replay of record `id` (none when the record keeps none, is gone or is hidden), or why it cannot be read.
    [[nodiscard]] std::variant<std::optional<RecordedReplay>, std::string> LoadReplay(std::int64_t id) const;
    // The patterns' files were read as these versions (a scan of the Songs folder, an editor save). A path without a row
    // whose version has records gets one. A path with a row and a new version moves to it: the version it had becomes
    // the previous one when it has records (a version nobody played does not) and going back to the previous version
    // shows its records again. The records of a version that no path keeps any more are deleted with their option rows
    // and replays. One transaction; a path whose key cannot be made is left as it is. Why it failed, or nothing.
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
