#include "SongFilter.h"
#include "SongSelectionText.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <string_view>
#include <type_traits>
#include <utility>

using namespace song_select;

namespace
{
    constexpr std::wstring_view Blank = L" \t\r\n";

    [[nodiscard]] std::size_t Index(const SongFilterRow row) noexcept
    {
        return static_cast<std::size_t>(row);
    }
    [[nodiscard]] std::wstring_view Trim(std::wstring_view text) noexcept
    {
        const auto first = text.find_first_not_of(Blank);
        if (first == text.npos)
            return {};
        return text.substr(first, text.find_last_not_of(Blank) - first + 1);
    }
    // An unknown or non-finite value never satisfies a bound (an uncalculated difficulty, a chart without notes).
    bool InOptionalRange(const std::optional<double> &value, const SongFilterRange<double> &range)
    {
        if (!value || !std::isfinite(*value))
            return false;
        return range.Contains(*value);
    }
    template <class T> bool Read(std::wstring_view text, std::optional<T> &result)
    {
        text = Trim(text);
        if (text.empty())
        {
            result.reset();
            return true;
        }
        std::string ascii;
        for (const auto character : text)
        {
            if (character > 127)
                return false;
            ascii.push_back(static_cast<char>(character));
        }
        T value{};
        const auto parsed = std::from_chars(ascii.data(), ascii.data() + ascii.size(), value);
        if (parsed.ec != std::errc{} || parsed.ptr != ascii.data() + ascii.size())
            return false;
        if constexpr (std::is_floating_point_v<T>)
            if (!std::isfinite(value))
                return false;
        result = value;
        return true;
    }
    // The row's minimum and maximum fields; the maximum is not read when the minimum fails.
    template <class T> bool ReadRange(const SongFilterDraft &draft, const SongFilterRow row, SongFilterRange<T> &range)
    {
        const auto first = Index(row) * 2;
        return Read(draft.values[first], range.minimum) && Read(draft.values[first + 1], range.maximum);
    }
    bool IsNegative(const std::optional<double> &value)
    {
        return value && *value < 0;
    }
    bool HasNegative(const SongFilterRange<double> &range)
    {
        return IsNegative(range.minimum) || IsNegative(range.maximum);
    }
    bool IsOutside(const std::optional<double> &value, double minimum, double maximum)
    {
        return value && (*value < minimum || *value > maximum);
    }
    // A bound outside 1-100, the scale JudgeLevel and HP use.
    bool IsOutsideLevelScale(const SongFilterRange<double> &range)
    {
        return IsOutside(range.minimum, 1.0, 100.0) || IsOutside(range.maximum, 1.0, 100.0);
    }
    template <class T> std::wstring Text(const std::optional<T> &value)
    {
        return value ? std::format(L"{}", *value) : L"";
    }
    [[nodiscard]] bool SameTag(const std::string &candidate, const std::wstring &folded)
    {
        return FoldSearchText(DecodeDisplayText(candidate)) == folded;
    }
    [[nodiscard]] bool HasTag(const SongCatalogEntry &song, const SongCatalogPattern &pattern, const std::wstring &tag)
    {
        const auto folded = FoldSearchText(tag);
        const auto matches = [&folded](const std::string &candidate) { return SameTag(candidate, folded); };
        return std::ranges::any_of(song.music.tags, matches) || std::ranges::any_of(pattern.pattern.tags, matches);
    }
    SongFilterError ParseRanges(const SongFilterDraft &draft, SongFilter &parsed)
    {
        if (!ReadRange(draft, SongFilterRow::Notes, parsed.notes))
            return SongFilterError::Notes;
        if (!ReadRange(draft, SongFilterRow::Bpm, parsed.bpm) || HasNegative(parsed.bpm))
            return SongFilterError::Bpm;
        if (!ReadRange(draft, SongFilterRow::JudgeLevel, parsed.judgeLevel) || IsOutsideLevelScale(parsed.judgeLevel))
            return SongFilterError::JudgeLevel;
        if (!ReadRange(draft, SongFilterRow::Difficulty, parsed.difficulty))
            return SongFilterError::Difficulty;
        if (!ReadRange(draft, SongFilterRow::Hp, parsed.hp) || IsOutsideLevelScale(parsed.hp))
            return SongFilterError::Hp;
        if (!ReadRange(draft, SongFilterRow::Length, parsed.length) || HasNegative(parsed.length))
            return SongFilterError::Length;
        return SongFilterError::None;
    }
    bool AnyReversed(const SongFilter &parsed)
    {
        const bool counts = parsed.notes.IsReversed() || parsed.bpm.IsReversed();
        const bool levels = parsed.judgeLevel.IsReversed() || parsed.difficulty.IsReversed();
        const bool rest = parsed.hp.IsReversed() || parsed.length.IsReversed();
        return counts || levels || rest;
    }
} // namespace

bool SongFilter::IsRowActive(const SongFilterRow row) const noexcept
{
    if (switchedOff[Index(row)])
        return false;
    if (row == SongFilterRow::Tag)
        return !tag.empty();
    // In SongFilterRow order.
    const std::array<bool, SongFilterRangeCount> bounded{notes.HasBound(),      bpm.HasBound(), judgeLevel.HasBound(),
                                                         difficulty.HasBound(), hp.HasBound(),  length.HasBound()};
    const auto index = Index(row);
    return index < bounded.size() && bounded[index];
}

bool SongFilter::IsActive() const noexcept
{
    if (mode)
        return true;
    for (std::size_t row = 0; row < SongFilterRowCount; ++row)
        if (IsRowActive(static_cast<SongFilterRow>(row)))
            return true;
    return false;
}

bool SongFilter::Matches(const SongCatalogEntry &song, const SongCatalogPattern &entry) const
{
    const auto &pattern = entry.pattern;
    if (mode && *mode != pattern.mode)
        return false;
    if (IsRowActive(SongFilterRow::Notes) && (!entry.noteCount || !notes.Contains(*entry.noteCount)))
        return false;
    if (IsRowActive(SongFilterRow::Bpm) && !InOptionalRange(pattern.baseBpm, bpm))
        return false;
    if (IsRowActive(SongFilterRow::JudgeLevel) && !judgeLevel.Contains(pattern.judgementLevel.Value()))
        return false;
    if (IsRowActive(SongFilterRow::Difficulty) && !InOptionalRange(entry.calculatedDifficulty, difficulty))
        return false;
    if (IsRowActive(SongFilterRow::Hp) && !hp.Contains(pattern.hpLevel.Value()))
        return false;
    if (IsRowActive(SongFilterRow::Length) && !InOptionalRange(entry.chartLengthSeconds, length))
        return false;
    return !IsRowActive(SongFilterRow::Tag) || HasTag(song, entry, tag);
}

bool SongFilterDraft::HasValue(const SongFilterRow row) const noexcept
{
    if (row == SongFilterRow::Tag)
        return !Trim(tag).empty();
    const auto first = Index(row) * 2;
    return !Trim(values[first]).empty() || !Trim(values[first + 1]).empty();
}

void SongFilterDraft::ResetEmptyRow(const SongFilterRow row) noexcept
{
    if (!HasValue(row))
        switchedOff[Index(row)] = false;
}

void SongFilterDraft::SetValue(const std::size_t index, std::wstring text)
{
    values.at(index) = std::move(text);
    ResetEmptyRow(static_cast<SongFilterRow>(index / 2));
}

void SongFilterDraft::SetTag(std::wstring text)
{
    tag = std::move(text);
    ResetEmptyRow(SongFilterRow::Tag);
}

bool SongFilterDraft::ToggleRow(const SongFilterRow row) noexcept
{
    if (!HasValue(row))
        return false;
    switchedOff[Index(row)] = !switchedOff[Index(row)];
    return true;
}

SongFilterDraft FormatSongFilter(const SongFilter &filter)
{
    SongFilterDraft draft;
    draft.mode = filter.mode;
    draft.values = {Text(filter.notes.minimum),      Text(filter.notes.maximum),      Text(filter.bpm.minimum),
                    Text(filter.bpm.maximum),        Text(filter.judgeLevel.minimum), Text(filter.judgeLevel.maximum),
                    Text(filter.difficulty.minimum), Text(filter.difficulty.maximum), Text(filter.hp.minimum),
                    Text(filter.hp.maximum),         Text(filter.length.minimum),     Text(filter.length.maximum)};
    draft.tag = filter.tag;
    for (std::size_t row = 0; row < SongFilterRowCount; ++row)
        draft.switchedOff[row] = filter.switchedOff[row] && draft.HasValue(static_cast<SongFilterRow>(row));
    return draft;
}

SongFilterError ParseSongFilter(const SongFilterDraft &draft, SongFilter &result)
{
    SongFilter parsed;
    parsed.mode = draft.mode;
    if (const auto error = ParseRanges(draft, parsed); error != SongFilterError::None)
        return error;
    if (AnyReversed(parsed))
        return SongFilterError::ReversedRange;
    parsed.tag = std::wstring(Trim(draft.tag));
    for (std::size_t row = 0; row < SongFilterRowCount; ++row)
        parsed.switchedOff[row] = draft.switchedOff[row] && draft.HasValue(static_cast<SongFilterRow>(row));
    result = std::move(parsed);
    return SongFilterError::None;
}
