#include "Records/RecordOptionText.h"
#include <algorithm>
#include <cmath>
#include <format>

namespace
{
    // A whole BPM, rounded half away from zero.
    [[nodiscard]] std::wstring WholeBpm(const double bpm)
    {
        return std::to_wstring(std::llround(bpm));
    }
} // namespace

std::wstring OptionNumber(const double value)
{
    auto text = std::format(L"{:.2f}", value);
    while (text.ends_with(L'0'))
        text.pop_back();
    if (text.ends_with(L'.'))
        text.pop_back();
    return text;
}

std::wstring FormatMultiplier(const double value, const PlayOptionUnits &units)
{
    return OptionNumber(value) + units.multiplier;
}

std::wstring FormatBpm(const double bpm, const PlayOptionUnits &units)
{
    return WholeBpm(bpm) + units.bpm;
}

std::wstring FormatPercent(const double percent, const PlayOptionUnits &units)
{
    return OptionNumber(percent) + units.percent;
}

std::wstring FormatJudgeLevel(const double level)
{
    return std::format(L"{:.2f}", level);
}

std::wstring FormatOverallSpeed(const PlayOptions &options, const PlayOptionUnits &units)
{
    if (options.scrollUnit == PlayOptions::ScrollUnit::Bpm)
        return FormatBpm(options.scrollSpeed, units);
    return FormatMultiplier(options.scrollSpeed, units);
}

std::vector<std::wstring> RecordOptionTokens(const PlayOptions &options, const RecordOptionMarks &marks,
                                             const std::optional<double> baseBpm)
{
    std::vector<std::wstring> tokens;
    if (options.accelerate != 1.0)
        tokens.push_back(marks.accelerate + FormatMultiplier(options.accelerate, marks.units));
    if (options.judgeLevel)
        tokens.push_back(marks.judgeLevel + FormatJudgeLevel(options.judgeLevel->Value()));
    if (options.mirror)
        tokens.push_back(marks.mirror);
    if (options.random.enabled)
        tokens.push_back(marks.random);
    if (options.ignoreScrollEffects)
        tokens.push_back(marks.ignoreScroll);
    // The Overall Speed as the BPM it played at: a BPM as it was chosen, a multiplier times the chart's base BPM;
    // a multiplier on a chart without a usable base BPM stays a multiplier.
    const bool bpmScroll = options.scrollUnit == PlayOptions::ScrollUnit::Bpm;
    if (!bpmScroll && options.scrollSpeed == 1.0)
        return tokens;
    const bool knownBase = baseBpm && std::isfinite(*baseBpm) && *baseBpm > 0;
    if (bpmScroll)
        tokens.push_back(marks.scrollSpeed + WholeBpm(options.scrollSpeed));
    else if (knownBase)
        tokens.push_back(marks.scrollSpeed + WholeBpm(options.scrollSpeed * *baseBpm));
    else
        tokens.push_back(marks.scrollSpeed + FormatMultiplier(options.scrollSpeed, marks.units));
    return tokens;
}

std::wstring JoinRecordOptions(const std::vector<std::wstring> &tokens, const std::size_t shown)
{
    const auto count = std::min(shown, tokens.size());
    std::wstring text;
    for (std::size_t i = 0; i < count; ++i)
        text += (i == 0 ? L"" : L",") + tokens[i];
    if (count < tokens.size())
        text += count == 0 ? L"…" : L",…";
    return text;
}
