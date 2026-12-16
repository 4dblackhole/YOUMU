#pragma once
#include "Mode/Results/IPlayResult.h"
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// A record's replay as the database keeps it.
struct RecordedReplay
{
    // The chart file that was played (TryChartFileHash). Another file at the same path cannot play the replay.
    std::string chartHash;
    std::vector<std::byte> data; // EncodeReplay's bytes.
};
struct PlayRecord
{
    std::int64_t id{}, playedAtMilliseconds{};
    std::filesystem::path patternPath;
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
    // None for a play that cannot be played again (AttemptReplay) and for records of earlier builds. Query leaves it
    // empty; PlayRecordStore::LoadReplay reads it for one record.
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
    // Schema 6 keeps the score, maximum combo, HP gauge and the mode's result detail of plays judged by the
    // BAD-recovery rules (GAME-05) in Plays, each play's mode options (ModeOptionDefinition, such as Taiko's
    // max strokes) as key/value rows in PlayModeOptions, and its replay in Replays. A schema 4 database (Max strokes
    // as a Plays column) or 5 (no Replays) is migrated in place on open, each step in one transaction that keeps
    // every record; the plays recorded before schema 6 have no replay. A schema 1..3 database holds records
    // of earlier rules: it is deleted on open with its -journal/-wal/-shm files and the store starts empty (user
    // decision: drop them all). Databases earlier builds set aside beside it, named exactly
    // `<name>.v<digits>[ (<digits>)].sqlite3` (and their -journal/-wal/-shm files), are deleted as well.
    // A failed deletion leaves the files and throws. Per-pattern offsets live in their own file and are not touched.
    static constexpr int SchemaVersion = 6;
    explicit PlayRecordStore(std::filesystem::path database) : path_(std::move(database))
    {
    }
    // Stores the record with its mode options and replay; an option the record's mode declares but the record lacks is
    // saved at its default.
    void Save(const PlayRecord &record) const;
    // Supported conditions: named option comparisons, AND/OR/NOT, parentheses. The option keys `mode` declares
    // (case-insensitive, e.g. maxstrokes for Taiko) compare like numbers.
    // Unknown fields, arbitrary SQL and ill-typed values are rejected: this says why, and Query throws
    // std::invalid_argument with the same message.
    [[nodiscard]] static std::optional<std::string> ValidateQuery(std::string_view condition,
                                                                  std::string_view mode = {});
    std::vector<PlayRecord> Query(const std::filesystem::path &pattern, std::string_view mode,
                                  std::string_view condition, std::size_t offset, std::size_t limit) const;
    // The saved result detail of record `id`; empty when the record keeps none or is gone.
    [[nodiscard]] std::string LoadDetail(std::int64_t id) const;
    // The replay of record `id`; none when the record keeps none or is gone.
    [[nodiscard]] std::optional<RecordedReplay> LoadReplay(std::int64_t id) const;
    // Removes record `id`, its mode option rows and its replay for good (there is no recycle bin); false when it was
    // already gone. Throws on a database error, leaving the record where it was.
    bool Delete(std::int64_t id) const;

  private:
    std::filesystem::path path_;
};
