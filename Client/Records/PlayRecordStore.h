#pragma once
#include "Mode/Results/IPlayResult.h"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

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
    static PlayRecord From(const IPlayResult &result);
    // The result screen's data again: these columns plus the mode's detail, with the chart's
    // pattern name the caller knows. Null when the record keeps no detail (none was saved, the record is
    // gone, or its mode is not installed); throws when the detail is damaged.
    [[nodiscard]] std::unique_ptr<IPlayResult> LoadKeptResult(std::string patternName = {}) const;
    // The same, throwing std::runtime_error when there is no detail as well. Kept for MusicSelectScene until
    // it moves to LoadKeptResult.
    [[nodiscard]] std::unique_ptr<IPlayResult> LoadResult(std::string patternName = {}) const;
};
class PlayRecordStore final
{
  public:
    // Schema 5 keeps the score, maximum combo, HP gauge and the mode's result detail of plays judged by the
    // BAD-recovery rules (GAME-05) in Plays, and each play's mode options (ModeOptionDefinition, such as Taiko's
    // max strokes) as key/value rows in PlayModeOptions. A schema 4 database (Max strokes as a Plays column) is
    // migrated in place on open, in one transaction that keeps every record. A schema 1..3 database holds records
    // of earlier rules: it is deleted on open with its -journal/-wal/-shm files and the store starts empty (user
    // decision: drop them all). Databases earlier builds set aside beside it, named exactly
    // `<name>.v<digits>[ (<digits>)].sqlite3` (and their -journal/-wal/-shm files), are deleted as well.
    // A failed deletion leaves the files and throws. Per-pattern offsets live in their own file and are not touched.
    static constexpr int SchemaVersion = 5;
    explicit PlayRecordStore(std::filesystem::path database) : path_(std::move(database))
    {
    }
    // Stores the record with its mode options; an option the record's mode declares but the record lacks is saved
    // at its default.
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
    // Removes record `id` and its mode option rows for good (there is no recycle bin); false when it was already
    // gone. Throws on a database error, leaving the record where it was.
    bool Delete(std::int64_t id) const;

  private:
    std::filesystem::path path_;
};
