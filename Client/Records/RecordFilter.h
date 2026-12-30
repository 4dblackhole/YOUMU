#pragma once
#include "Mode/ModeOptions.h"
#include "Mode/PlayOptions.h"
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <variant>

// Mirror, Random, Metronome, IgnoreScrollEffects, music pitch, hit pitch, JudgeOverride; then the play results
// Completed, Cleared and PauseMenuUsed.
inline constexpr std::size_t RecordFilterFlagCount = 10;
// Value rows with a switch: JudgeLevel, Accelerate, ScrollSpeed and probability ranges, then the seed.
inline constexpr std::size_t RecordFilterValueRowCount = 5;
struct RecordFilter
{
    // On: only records played with the options chosen now, as far as they bear on the score (Condition). The rows below
    // keep their values and limit nothing.
    bool currentOptions{};
    std::array<std::optional<bool>, RecordFilterFlagCount> flags;
    std::optional<PlayOptions::ScrollUnit> scrollUnit; // Empty: all units.
    // The records' mode's options (ModeOptionDefinition) the filter limits, by key: only records played with that
    // value. A key left out keeps every value.
    ModeOptionValues modeOptions;
    std::optional<double> minimumJudgeLevel, maximumJudgeLevel;
    std::optional<double> minimumAccelerate, maximumAccelerate;
    std::optional<double> minimumScrollSpeed, maximumScrollSpeed;
    std::optional<double> minimumRandomProbability, maximumRandomProbability;
    std::optional<std::uint64_t> randomSeed;
    // A switched-off value row keeps its values but does not limit the records.
    std::array<bool, RecordFilterValueRowCount> switchedOff{};
    // Why the filter cannot become a record condition (a bound out of range, a minimum above its maximum, a mode
    // option the records' mode does not declare or a value outside its range), or nothing for a filter Query
    // accepts. `definitions` are the records' mode's option definitions.
    [[nodiscard]] std::optional<std::string> Problem(std::span<const ModeOptionDefinition> definitions = {}) const;
    // The restricted condition text (RecordCondition) that PlayRecordStore binds as SQL parameters. Only for a
    // filter without a Problem; otherwise it ends the process with that problem (FailContract).
    [[nodiscard]] std::string Query(std::span<const ModeOptionDefinition> definitions = {}) const;
    // The condition the record list reads with: Query, or with currentOptions the records whose play had the same
    // scoring options (DATA-01.18) as `options` have on a chart of this base BPM; without a chosen seed, any seed.
    // Same rule about a Problem.
    [[nodiscard]] std::string Condition(const ChosenPlayOptions &options, double baseBpm,
                                        std::span<const ModeOptionDefinition> definitions = {}) const;
    // Whether Condition limits the records at all.
    [[nodiscard]] bool Limits() const { return currentOptions || !ConditionText().empty(); }

  private:
    [[nodiscard]] std::string ConditionText() const;
};
struct RecordFilterDraft
{
    bool currentOptions{};
    // The drop-downs' indices: each flag is Any, On or Off; the last entry is the scroll unit, Any, x or BPM.
    std::array<std::size_t, RecordFilterFlagCount + 1> choices{};
    // Each mode option's tab by key: 0 (or a key left out) is Any, i the value minimum + i - 1 of its definition.
    std::map<std::string, std::size_t, std::less<>> modeOptions;
    // Minimum/maximum pairs: JudgeLevel, Accelerate, ScrollSpeed, probability; then seed.
    std::array<std::wstring, 9> values;
    std::array<bool, RecordFilterValueRowCount> switchedOff{};

    [[nodiscard]] bool HasValue(std::size_t row) const noexcept;
    [[nodiscard]] bool IsRowOn(std::size_t row) const noexcept
    {
        return HasValue(row) && row < switchedOff.size() && !switchedOff[row];
    }
    // Same switch rule as the song filter: editing keeps a switched-off row off, and a row that loses its
    // last value is reset so its next first value turns the switch on by itself.
    void SetValue(std::size_t index, std::wstring text);
    bool ToggleRow(std::size_t row) noexcept;
    [[nodiscard]] static std::size_t RowOf(std::size_t valueIndex) noexcept { return valueIndex / 2; }
};
// `definitions` (here and below): the records' mode's option definitions, which give the tabs their values.
[[nodiscard]] RecordFilterDraft FormatRecordFilter(const RecordFilter &filter,
                                                   std::span<const ModeOptionDefinition> definitions = {});
// Builds a candidate atomically: the filter, or why the draft is not one (the first field that is wrong).
[[nodiscard]] std::variant<RecordFilter, std::string> ParseRecordFilter(
    const RecordFilterDraft &draft, std::span<const ModeOptionDefinition> definitions = {});
