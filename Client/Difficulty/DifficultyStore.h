#pragma once
#include "ChartDifficulty.h"
#include "DifficultyRules.h"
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

struct StoredDifficulty
{
    DifficultyKey key;
    ChartDifficulty difficulty;
};

// The measured difficulties on disk, so a chart is measured once. Everything in it can be measured again: a file that is
// damaged or of an older schema is deleted and started over. The values of other rules (another version of the game or
// of the measuring module, other numbers) stay beside this one's and are not read. Every call returns its failure (a
// SQLite or file error, UTF-8) instead of throwing; it opens the file for itself, so another running game may use it too.
class DifficultyStore final
{
  public:
    static constexpr int SchemaVersion = 1;
    // `rules` is DifficultyRules::Text.
    DifficultyStore(std::filesystem::path database, const std::string &rules);

    // Every stored value of these rules; none when there is no file yet.
    [[nodiscard]] std::variant<std::vector<StoredDifficulty>, std::string> Load() const;
    // Stores the values, over older ones of the same keys, or says why none of them was stored.
    [[nodiscard]] std::optional<std::string> Save(const std::vector<StoredDifficulty> &values) const;

  private:
    std::filesystem::path path_;
    // The hash of the rules' text, which names them in the file.
    std::string rules_;
};
