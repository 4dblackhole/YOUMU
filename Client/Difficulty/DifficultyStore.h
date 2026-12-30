#pragma once
#include "ChartDifficulty.h"
#include "DifficultyRules.h"
#include "DifficultyTable.h"
#include <compare>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <variant>
#include <vector>

// What a measured difficulty belongs to, beside the rules it was measured by: the pattern file's bytes (ChartBytesHash;
// a chart's notes and JudgeLevel are in its YMP, so its effect file does not count) and the judgement windows.
struct DifficultyKey
{
    std::string chartHash;
    DifficultyWindows windows;
    auto operator<=>(const DifficultyKey &) const = default;
};

// What a list of charts keeps of a chart: the part of its table it shows (ListedStylesOf), and the rate that was measured at.
struct StoredDifficulty
{
    DifficultyKey key;
    ListedStyles styles;
    DifficultyRate rate{};
};

// One measurement of a chart, to store.
struct DifficultyRecord
{
    DifficultyKey key;
    DifficultyValues values;
    DifficultyRate rate{};
};

// A chart whose value at `wanted` is asked for; `known` is the rate of the one the asker has, which it needs no second time.
struct DifficultyRequest
{
    DifficultyKey key;
    DifficultyRate wanted{};
    std::optional<DifficultyRate> known;
};

// The measured difficulties on disk, so a chart is measured once. Everything in it can be measured again: a file that is
// damaged or of an older schema is deleted and started over. The values of other rules (another version of the game or
// of the measuring module, other numbers) stay beside this one's and are not read. Every call returns its failure (a
// SQLite or file error, UTF-8) instead of throwing; it opens the file for itself, so another running game may use it too.
// The values at other rates than 1.00 have a table of their own beside the one every build of this schema knows, so an
// older build goes on using the file and never takes one of them for a chart's own.
class DifficultyStore final
{
  public:
    static constexpr int SchemaVersion = 2;
    // `rules` is DifficultyRules::Text.
    DifficultyStore(std::filesystem::path database, const std::string &rules);

    using Loaded = std::variant<std::vector<StoredDifficulty>, std::string>;
    // Every stored chart of these rules at 1.00; none when there is no file yet. A chart whose table is not one of the ways
    // of playing measured now is left out, so it is measured again.
    [[nodiscard]] Loaded Load() const;
    // For each chart asked for the stored value nearest to the wanted rate (DifficultyRate::IsNearer), where that is not the
    // known one. `stop` ends it early with what it has read.
    [[nodiscard]] Loaded LoadNearest(const std::vector<DifficultyRequest> &requests, const std::stop_token &stop) const;
    // The table of one chart at one rate; none when the chart has no such value of these rules.
    [[nodiscard]] std::variant<std::optional<DifficultyTable>, std::string> LoadTable(const DifficultyKey &key,
                                                                                      DifficultyRate rate) const;
    // Stores the records, over older ones of the same keys, or says why none of them was stored.
    [[nodiscard]] std::optional<std::string> Save(const std::vector<DifficultyRecord> &records) const;

  private:
    std::filesystem::path path_;
    // The hash of the rules' text, which names them in the file.
    std::string rules_;
};
