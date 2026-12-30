#include "RecordFilter.h"
#include "RecordCondition.h"
#include "Contract/ContractFailure.h"
#include "Mode/PlayOptions.h"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <string_view>
#include <type_traits>
#include <variant>

namespace
{
    std::optional<std::string> Ascii(std::wstring_view text)
    {
        std::string result;
        for (const auto ch : text)
        {
            if (ch > 127) return std::nullopt;
            result.push_back(static_cast<char>(ch));
        }
        return result;
    }
    // The number a field holds (nothing when it is blank), or why its text is not one.
    template<class T> std::variant<std::optional<T>, std::string> Number(std::wstring_view text)
    {
        const auto first = text.find_first_not_of(L" \t\r\n");
        if (first == text.npos) return std::optional<T>{};
        const auto value = Ascii(text.substr(first, text.find_last_not_of(L" \t\r\n") - first + 1));
        if (!value) return "Record conditions and numbers use ASCII.";
        T number{};
        const auto parsed = std::from_chars(value->data(), value->data() + value->size(), number);
        if (parsed.ec != std::errc{} || parsed.ptr != value->data() + value->size())
            return "Enter a valid number; random seed must be a uint64 integer.";
        if constexpr (std::is_floating_point_v<T>)
            if (!std::isfinite(number)) return "Filter numbers must be finite.";
        return std::optional<T>{number};
    }
    template<class T> std::wstring Text(const std::optional<T> &value)
    { return value ? std::format(L"{}", *value) : L""; }
    bool IsRejectedBound(double value, double lower, double upper, bool positive)
    {
        if (!std::isfinite(value) || value < lower || value > upper)
            return true;
        return positive && value == 0;
    }
    std::optional<std::string> RangeProblem(const std::optional<double> &minimum, const std::optional<double> &maximum,
                                            double lower, double upper, const char *error, bool positive = false)
    {
        for (const auto value : {minimum, maximum})
            if (value && IsRejectedBound(*value, lower, upper, positive))
                return error;
        if (minimum && maximum && *minimum > *maximum)
            return "Minimum must not exceed maximum.";
        return std::nullopt;
    }
    // "Max strokes must be within 1-4.": the definition's name with a capital first letter.
    std::string ModeOptionRangeProblem(const ModeOptionDefinition &definition)
    {
        auto name = definition.problemName;
        if (!name.empty())
            name.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(name.front())));
        return std::format("{} must be within {}-{}.", name, definition.minimum, definition.maximum);
    }
    // Terms of the condition text that all have to hold.
    class AllOf final
    {
      public:
        void Add(const std::string &term)
        {
            if (!text_.empty()) text_ += " AND ";
            text_ += '(' + term + ')';
        }
        void Add(const std::string_view flag, const bool on) { Add(std::format("{} = {}", flag, on)); }
        // The shortest text that reads back as the same double.
        void Add(const std::string_view field, const double value) { Add(std::format("{} = {}", field, value)); }
        [[nodiscard]] std::string Take() { return std::move(text_); }

      private:
        std::string text_;
    };
    // The multiplier a play at these options has on a chart, as its record keeps it; none for a target BPM on a chart
    // whose base BPM gives no multiplier (it cannot be played, so it has no records).
    std::optional<double> PlayedAccelerate(const PlayOptionValues &options, const double baseBpm)
    {
        const double ratio = options.accelerate / baseBpm;
        const bool representable = std::isfinite(ratio) && ratio > 0;
        if (options.accelerateUnit == PlayOptions::ScrollUnit::Bpm && !representable) return std::nullopt;
        return options.AccelerateMultiplier(baseBpm);
    }
    // The records played with the same scoring options (DATA-01.18). This is the one list of the options compared:
    // Overall Speed, the metronome and the pitch options are left out, because they do not change how a play is scored
    // or read.
    std::string SameScoringOptions(const ChosenPlayOptions &options, const double baseBpm,
                                   const std::span<const ModeOptionDefinition> definitions)
    {
        AllOf same;
        // No record has the multiplier 0, so without one nothing is listed.
        same.Add("Accelerate", PlayedAccelerate(options, baseBpm).value_or(0.0));
        // Without an override a play has its chart's level.
        same.Add("JudgeOverride", options.judgeLevel.has_value());
        if (options.judgeLevel) same.Add("JudgeLevel", options.judgeLevel->Value());
        same.Add("HpGauge", static_cast<double>(options.hpGauge));
        same.Add("Mirror", options.mirror);
        same.Add("IgnoreScrollEffects", options.ignoreScrollEffects);
        same.Add("Random", options.random.enabled);
        if (options.random.enabled)
        {
            // Stored in percent (PlayRecordStore).
            same.Add("RandomProbability", options.random.attemptProbability * 100);
            // Without a chosen seed every play drew its own, so any seed is the same choice.
            if (options.randomSeed) same.Add("RandomSeed = " + std::to_string(*options.randomSeed));
        }
        for (const auto &definition : definitions)
            same.Add(std::format("{} = {}", definition.key, ModeOptionValue(options.modeOptions, definition)));
        return same.Take();
    }
}
std::optional<std::string> RecordFilter::Problem(const std::span<const ModeOptionDefinition> definitions) const
{
    for (auto problem : {RangeProblem(minimumJudgeLevel, maximumJudgeLevel, 1, 100, "JudgeLevel must be within 1-100."),
             RangeProblem(minimumAccelerate, maximumAccelerate, .5, 2, "Playback rate must be within 0.5-2.0x."),
             RangeProblem(minimumScrollSpeed, maximumScrollSpeed, 0, HUGE_VAL, "Scroll speed must be positive.", true),
             RangeProblem(minimumRandomProbability, maximumRandomProbability, 0, 100,
                          "Random probability must be within 0-100%.")})
        if (problem) return problem;
    const bool knownUnit = !scrollUnit || *scrollUnit == PlayOptions::ScrollUnit::Multiplier ||
                           *scrollUnit == PlayOptions::ScrollUnit::Bpm;
    if (!knownUnit) return "Invalid scroll unit.";
    for (const auto &[key, value] : modeOptions.All())
    {
        const auto *definition = FindModeOption(definitions, key);
        if (definition == nullptr) return "Unknown mode option filter: " + key;
        if (!definition->Contains(value)) return ModeOptionRangeProblem(*definition);
    }
    auto condition = RecordCondition::Parse(ConditionText(), definitions);
    if (auto *problem = std::get_if<std::string>(&condition)) return std::move(*problem);
    return std::nullopt;
}
std::string RecordFilter::Query(const std::span<const ModeOptionDefinition> definitions) const
{
    if (auto problem = Problem(definitions)) FailContract(*problem); // Callers check Problem first.
    return ConditionText();
}
std::string RecordFilter::Condition(const ChosenPlayOptions &options, const double baseBpm,
                                    const std::span<const ModeOptionDefinition> definitions) const
{
    return currentOptions ? SameScoringOptions(options, baseBpm, definitions) : Query(definitions);
}
std::string RecordFilter::ConditionText() const
{
    AllOf result;
    constexpr std::array names{"Mirror", "Random", "Metronome", "IgnoreScrollEffects", "PreserveMusicPitch",
        "PreserveHitSoundPitch", "JudgeOverride", "Completed", "Cleared", "PauseMenuUsed"};
    static_assert(names.size() == RecordFilterFlagCount);
    for (std::size_t i = 0; i < flags.size(); ++i)
        if (flags[i]) result.Add(names[i], *flags[i]);
    // The stored column holds 0 for x and 1 for BPM (PlayRecordStore).
    if (scrollUnit) result.Add(*scrollUnit == PlayOptions::ScrollUnit::Bpm ? "ScrollUnit = 1" : "ScrollUnit = 0");
    // Mode option keys are fields of the condition language too (RecordCondition).
    for (const auto &[key, value] : modeOptions.All()) result.Add(key + " = " + std::to_string(value));
    const auto range = [&](std::size_t row, const char *name, const std::optional<double> &minimum,
                           const std::optional<double> &maximum)
    {
        if (switchedOff[row]) return;
        if (minimum) result.Add(std::format("{} >= {}", name, *minimum));
        if (maximum) result.Add(std::format("{} <= {}", name, *maximum));
    };
    range(0, "JudgeLevel", minimumJudgeLevel, maximumJudgeLevel);
    range(1, "Accelerate", minimumAccelerate, maximumAccelerate);
    range(2, "ScrollSpeed", minimumScrollSpeed, maximumScrollSpeed);
    range(3, "RandomProbability", minimumRandomProbability, maximumRandomProbability);
    if (randomSeed && !switchedOff[4]) result.Add("RandomSeed = " + std::to_string(*randomSeed));
    return result.Take();
}
bool RecordFilterDraft::HasValue(const std::size_t row) const noexcept
{
    const auto filled = [this](std::size_t index)
    { return values[index].find_first_not_of(L" \t\r\n") != std::wstring::npos; };
    const std::size_t first = row * 2;
    if (first >= values.size()) return false;
    // The seed row has one value; the range rows have a minimum and a maximum.
    return filled(first) || (first + 1 < values.size() && filled(first + 1));
}
void RecordFilterDraft::SetValue(const std::size_t index, std::wstring text)
{
    values.at(index) = std::move(text);
    if (!HasValue(RowOf(index))) switchedOff.at(RowOf(index)) = false;
}
bool RecordFilterDraft::ToggleRow(const std::size_t row) noexcept
{
    if (row >= switchedOff.size() || !HasValue(row)) return false;
    switchedOff[row] = !switchedOff[row];
    return true;
}
RecordFilterDraft FormatRecordFilter(const RecordFilter &filter, const std::span<const ModeOptionDefinition> definitions)
{
    RecordFilterDraft draft;
    draft.currentOptions = filter.currentOptions;
    for (std::size_t i = 0; i < filter.flags.size(); ++i)
        draft.choices[i] = !filter.flags[i] ? 0 : *filter.flags[i] ? 1 : 2;
    // The scroll unit choices are Any, x and BPM.
    const auto unitChoice = filter.scrollUnit == PlayOptions::ScrollUnit::Bpm ? 2 : 1;
    draft.choices[RecordFilterFlagCount] = filter.scrollUnit ? static_cast<std::size_t>(unitChoice) : 0;
    for (const auto &definition : definitions)
    {
        const auto value = filter.modeOptions.Find(definition.key);
        if (value && definition.Contains(*value))
            draft.modeOptions[definition.key] = static_cast<std::size_t>(*value - definition.minimum) + 1;
    }
    draft.values = {Text(filter.minimumJudgeLevel), Text(filter.maximumJudgeLevel),
        Text(filter.minimumAccelerate), Text(filter.maximumAccelerate), Text(filter.minimumScrollSpeed), Text(filter.maximumScrollSpeed),
        Text(filter.minimumRandomProbability), Text(filter.maximumRandomProbability), Text(filter.randomSeed)};
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
        draft.switchedOff[row] = filter.switchedOff[row] && draft.HasValue(row);
    return draft;
}
std::variant<RecordFilter, std::string> ParseRecordFilter(const RecordFilterDraft &draft,
                                                          const std::span<const ModeOptionDefinition> definitions)
{
    RecordFilter filter;
    filter.currentOptions = draft.currentOptions;
    for (std::size_t i = 0; i < filter.flags.size(); ++i)
    {
        if (draft.choices[i] > 2) return "Invalid filter choice.";
        if (draft.choices[i]) filter.flags[i] = draft.choices[i] == 1;
    }
    if (draft.choices[RecordFilterFlagCount] > 2) return "Invalid scroll unit.";
    if (draft.choices[RecordFilterFlagCount])
        filter.scrollUnit = draft.choices[RecordFilterFlagCount] == 2 ? PlayOptions::ScrollUnit::Bpm
                                                                      : PlayOptions::ScrollUnit::Multiplier;
    for (const auto &[key, tab] : draft.modeOptions)
    {
        if (tab == 0) continue;
        const auto *definition = FindModeOption(definitions, key);
        if (definition == nullptr) return "Invalid filter choice.";
        // A tab past the last value stands for one value past the maximum, which Problem names.
        const auto values = static_cast<std::size_t>(definition->maximum - definition->minimum) + 1;
        filter.modeOptions.Set(key, definition->minimum + static_cast<int>(std::min(tab, values + 1)) - 1);
    }
    // The value fields in order: the first that is not a number is the problem.
    const std::array<std::optional<double> *, 8> bounds{&filter.minimumJudgeLevel, &filter.maximumJudgeLevel,
        &filter.minimumAccelerate, &filter.maximumAccelerate, &filter.minimumScrollSpeed, &filter.maximumScrollSpeed,
        &filter.minimumRandomProbability, &filter.maximumRandomProbability};
    for (std::size_t i = 0; i < bounds.size(); ++i)
    {
        auto number = Number<double>(draft.values[i]);
        if (auto *problem = std::get_if<std::string>(&number)) return std::move(*problem);
        *bounds[i] = std::get<std::optional<double>>(number);
    }
    auto seed = Number<std::uint64_t>(draft.values[8]);
    if (auto *problem = std::get_if<std::string>(&seed)) return std::move(*problem);
    filter.randomSeed = std::get<std::optional<std::uint64_t>>(seed);
    for (std::size_t row = 0; row < RecordFilterValueRowCount; ++row)
        filter.switchedOff[row] = draft.switchedOff[row] && draft.HasValue(row);
    if (auto problem = filter.Problem(definitions)) return std::move(*problem);
    return filter;
}
