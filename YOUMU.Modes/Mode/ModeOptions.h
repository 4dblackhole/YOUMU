#pragma once
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// One integer play option that a game mode declares for itself (IPlayGameMode::OptionDefinitions), such as
// Taiko's max strokes. The common PlayOptions carry its value by key, records keep it in their PlayModeOptions
// table, and the option, record filter and record views draw their rows from these definitions.
struct ModeOptionDefinition
{
    // Stable key in PlayOptions::modeOptions, in records and in record queries (matched case-insensitively there).
    std::string key;
    // PlayOptions.<textKey> names the option; PlayOptions.<textKey>Range describes what its values mean.
    std::string textKey;
    // The text key a record row's tooltip names it with (Records.stroke).
    std::string recordTextKey;
    // The Result skin image shown beside its value on record rows (Options.MaxStrokes).
    std::wstring iconKey;
    // How validation messages name it, in lower case: "max strokes".
    std::string problemName;
    int minimum{}, maximum{}, defaultValue{};

    [[nodiscard]] bool Contains(int value) const noexcept
    {
        return value >= minimum && value <= maximum;
    }
    [[nodiscard]] bool operator==(const ModeOptionDefinition &) const = default;
};

// The chosen values of mode options by key, sorted so that records and comparisons are stable. A value type: a
// copy owns its own entries. Keys of every mode may sit side by side here (the song selection keeps one PlayOptions
// for all modes); a mode keeps only its own keys when it prepares its options (PrepareModeOptions).
class ModeOptionValues
{
  public:
    using Entries = std::map<std::string, int, std::less<>>;
    [[nodiscard]] std::optional<int> Find(std::string_view key) const;
    void Set(std::string_view key, int value);
    [[nodiscard]] const Entries &All() const noexcept
    {
        return values_;
    }
    [[nodiscard]] bool Empty() const noexcept
    {
        return values_.empty();
    }
    [[nodiscard]] bool operator==(const ModeOptionValues &) const = default;

  private:
    Entries values_;
};

// The definition with `key` (exact match), or null; borrowed from `definitions`.
[[nodiscard]] const ModeOptionDefinition *FindModeOption(std::span<const ModeOptionDefinition> definitions,
                                                         std::string_view key) noexcept;
// The value `definition` takes in `values`: the chosen one, or its default when none was chosen.
[[nodiscard]] int ModeOptionValue(const ModeOptionValues &values, const ModeOptionDefinition &definition);
// Why a chosen value lies outside its definition's range ("Invalid play options: max strokes 1..4 required."), or
// nothing. Keys without a definition are not checked.
[[nodiscard]] std::optional<std::string> ModeOptionProblem(const ModeOptionValues &values,
                                                           std::span<const ModeOptionDefinition> definitions);
// The key with its first letter in capitals (maxStrokes -> MaxStrokes): views name the nodes that show an option
// after it, like their other nodes.
[[nodiscard]] std::string ModeOptionNodeName(std::string_view key);
// Gives each definition that `values` lacks its default.
void FillModeOptionDefaults(ModeOptionValues &values, std::span<const ModeOptionDefinition> definitions);
// The options one mode plays with: its own keys only, a missing one at its default. `values` is replaced only when
// every value is in range; otherwise it is left as it was and the problem is returned.
[[nodiscard]] std::optional<std::string> PrepareModeOptions(ModeOptionValues &values,
                                                            std::span<const ModeOptionDefinition> definitions);
