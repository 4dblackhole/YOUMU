#pragma once
#include "ChartDifficulty.h"
#include "DifficultyRules.h"
#include "DifficultyTable.h"
#include <compare>
#include <filesystem>
#include <optional>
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

// What is read of every stored chart: the part of its table a list of charts shows (ListedStylesOf).
struct StoredDifficulty
{
    DifficultyKey key;
    ListedStyles styles;
};

// One measurement of a chart, to store.
struct DifficultyRecord
{
    DifficultyKey key;
    DifficultyValues values;
};

// The measured difficulties on disk, so a chart is measured once. Everything in it can be measured again: a file that is
// damaged or of an older schema is deleted and started over. The values of other rules (another version of the game or
// of the measuring module, other numbers) stay beside this one's and are not read. Every call returns its failure (a
// SQLite or file error, UTF-8) instead of throwing; it opens the file for itself, so another running game may use it too.
class DifficultyStore final
{
  public:
    static constexpr int SchemaVersion = 2;
    // `rules` is DifficultyRules::Text.
    DifficultyStore(std::filesystem::path database, const std::string &rules);

    // Every stored chart of these rules; none when there is no file yet. A chart whose table is not one of the ways of
    // playing measured now is left out, so it is measured again.
    [[nodiscard]] std::variant<std::vector<StoredDifficulty>, std::string> Load() const;
    // The table of one chart; none when the chart has no value of these rules.
    [[nodiscard]] std::variant<std::optional<DifficultyTable>, std::string> LoadTable(const DifficultyKey &key) const;
    // Stores the records, over older ones of the same keys, or says why none of them was stored.
    [[nodiscard]] std::optional<std::string> Save(const std::vector<DifficultyRecord> &records) const;

  private:
    std::filesystem::path path_;
    // The hash of the rules' text, which names them in the file.
    std::string rules_;
};
