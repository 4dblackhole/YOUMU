#pragma once
#include "Parsing/ChartParser.h"
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <variant>

inline std::string Fraction(Rational beat)
{
    return std::to_string(beat.Numerator()) + "/" + std::to_string(beat.Denominator());
}
// A measure length in quarter notes when it is whole (3/4, 4/4, 7/4), else in whole notes (7/8).
inline std::string MeasureLengthText(Rational length)
{
    const Rational quarters = length * 4;
    return quarters.Denominator() == 1 ? std::to_string(quarters.Numerator()) + "/4" : Fraction(length);
}
// Typed values are parsed as values, never by throwing: a typo is normal while typing.
// A whole finite number (std::strtod as std::stod reads it): none for no number, out of range, trailing text or not
// finite. For drafts read on every build, where a half-typed value is normal.
[[nodiscard]] inline std::optional<double> TryNumber(const std::string &value) noexcept
{
    const char *const begin = value.c_str();
    char *end = nullptr;
    errno = 0;
    const double result = std::strtod(begin, &end);
    const bool converted = end != begin && errno != ERANGE;
    if (!converted || static_cast<std::size_t>(end - begin) != value.size() || !std::isfinite(result))
        return std::nullopt;
    return result;
}
// A whole base-10 integer (std::strtoll as std::stoll reads it): none where ParseInteger refuses.
[[nodiscard]] inline std::optional<std::int64_t> TryInteger(const std::string &value) noexcept
{
    const char *const begin = value.c_str();
    char *end = nullptr;
    errno = 0;
    const long long result = std::strtoll(begin, &end, 10);
    const bool converted = end != begin && errno != ERANGE;
    if (!converted || static_cast<std::size_t>(end - begin) != value.size())
        return std::nullopt;
    return result;
}
// A value typed into a field, or the message the editor shows for the text.
template <class T> using Parsed = std::variant<T, std::string>;
// A number's checks in order, with std::stod's own words for text strtod cannot read or that is out of range.
[[nodiscard]] inline Parsed<double> ParseNumber(const std::string &value)
{
    const char *const begin = value.c_str();
    char *end = nullptr;
    errno = 0;
    const double result = std::strtod(begin, &end);
    if (end == begin)
        return std::string("invalid stod argument");
    if (errno == ERANGE)
        return std::string("stod argument out of range");
    if (static_cast<std::size_t>(end - begin) != value.size() || !std::isfinite(result))
        return std::string("Invalid number.");
    return result;
}
// An integer's checks in order, with std::stoll's own words.
[[nodiscard]] inline Parsed<std::int64_t> ParseInteger(const std::string &value)
{
    const char *const begin = value.c_str();
    char *end = nullptr;
    errno = 0;
    const long long result = std::strtoll(begin, &end, 10);
    if (end == begin)
        return std::string("invalid stoll argument");
    if (errno == ERANGE)
        return std::string("stoll argument out of range");
    if (static_cast<std::size_t>(end - begin) != value.size())
        return std::string("Invalid integer.");
    return std::int64_t{result};
}
// A position's checks in order: ParseInteger's words for the measure, then the position's own.
[[nodiscard]] inline Parsed<MusicalPosition> ParsePosition(const std::string &measure, const std::string &fraction)
{
    const auto oneBased = ParseInteger(measure);
    if (const auto *rejected = std::get_if<std::string>(&oneBased))
        return *rejected;
    const auto value = std::get<std::int64_t>(oneBased);
    const auto result = value < 1 ? std::nullopt : ParseMusicalPosition(fraction, value - 1);
    if (!result)
        return std::string("Use a one-based measure and N/D without internal spaces.");
    return *result;
}
