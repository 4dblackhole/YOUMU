#pragma once
#include <cmath>
#include <cstdint>
#include <string>

// Levels held as exact hundredths of 1.00..100.00: the judgement level and the HP level share these rules.
namespace level_hundredths
{
inline constexpr double Minimum = 1.0, Maximum = 100.0, Scale = 100.0;
// Below this the scaled value counts as a whole number of hundredths (a double cannot hold 0.01 exactly).
inline constexpr double GridTolerance = 1e-8;

// Whether a value is a level: finite, within 1.00..100.00 and on the 0.01 grid.
[[nodiscard]] inline bool IsLevel(const double value) noexcept
{
    if (!std::isfinite(value) || value < Minimum || value > Maximum)
        return false;
    return std::abs(value * Scale - std::round(value * Scale)) < GridTolerance;
}
// The hundredths of a value IsLevel accepted.
[[nodiscard]] inline std::uint16_t Of(const double value) noexcept
{
    return static_cast<std::uint16_t>(std::lround(value * Scale));
}
// Declared and never defined: a constant evaluation that reaches it does not compile.
void NotALevel();
// The hundredths of a level written in code. A value that is not a level makes the program fail to compile.
consteval std::uint16_t Constant(const double value)
{
    if (!(value >= Minimum && value <= Maximum))
        NotALevel();
    const double scaled = value * Scale;
    const auto rounded = static_cast<std::int64_t>(scaled + 0.5);
    const double error = scaled - static_cast<double>(rounded);
    if (error >= GridTolerance || error <= -GridTolerance)
        NotALevel();
    return static_cast<std::uint16_t>(rounded);
}
// "12.34" for 1234 hundredths.
[[nodiscard]] inline std::string Format(const std::uint16_t hundredths)
{
    const int whole = hundredths / 100, fraction = hundredths % 100;
    return std::to_string(whole) + "." + (fraction < 10 ? "0" : "") + std::to_string(fraction);
}
} // namespace level_hundredths
