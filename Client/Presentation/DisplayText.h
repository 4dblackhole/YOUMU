#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// Pieces of values shown on every screen, kept in one place so a change shows everywhere. Words and units come from
// the text table (Common.*; their keys are here); the marks here are the same in every language. Free of the text
// catalog, so the song selection logic can use it too.
namespace display_text
{
    // A value that is not there: no chart length, no creator, an unbound key, no effect file.
    inline constexpr std::wstring_view NoValue = L"—";
    // The signs of signed values: an explicit plus for later or more, a typographic minus for earlier or less.
    inline constexpr std::wstring_view Plus = L"+", Minus = L"−", PlusMinus = L"±";

    // Plus above zero, Minus below it, nothing at zero.
    template <typename Number> [[nodiscard]] constexpr std::wstring_view SignOf(const Number value) noexcept
    {
        if (value > 0)
            return Plus;
        return value < 0 ? Minus : std::wstring_view{};
    }
    // "+5", "−3", "0".
    [[nodiscard]] inline std::wstring SignedInteger(const std::int64_t value)
    {
        return std::wstring(SignOf(value)) + std::to_wstring(value < 0 ? -value : value);
    }
    // The text table's keys of the units written after a number: " ms", " BPM", the "x" of a multiplier, "%".
    inline constexpr std::string_view MillisecondsSuffixKey = "Common.millisecondsSuffix";
    inline constexpr std::string_view BpmSuffixKey = "Common.bpmSuffix";
    inline constexpr std::string_view MultiplierSuffixKey = "Common.multiplierSuffix";
    inline constexpr std::string_view PercentSuffixKey = "Common.percentSuffix";
    // A unit written apart from its number (a number box's unit label): the suffix without its leading spaces.
    [[nodiscard]] inline std::wstring UnitOf(const std::wstring_view suffix)
    {
        const auto first = suffix.find_first_not_of(L' ');
        return first == std::wstring_view::npos ? std::wstring{} : std::wstring(suffix.substr(first));
    }
    // "+5 ms", "−3 ms", "0 ms"; suffix is the text table's MillisecondsSuffixKey.
    [[nodiscard]] inline std::wstring SignedMilliseconds(const std::int64_t value, const std::wstring_view suffix)
    {
        return SignedInteger(value) + std::wstring(suffix);
    }
} // namespace display_text
