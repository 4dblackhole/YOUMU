#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// What a player sets out to do with a chart; the difficulty is measured for each.
enum class DifficultyGoal : std::size_t
{
    Perfect,
    FullCombo,
    Accuracy99,
    Accuracy96,
    Accuracy90,
    Accuracy85,
};
inline constexpr std::size_t DifficultyGoalCount = static_cast<std::size_t>(DifficultyGoal::Accuracy85) + 1;

// How many strokes a hand may make of one motion: the ways of playing the difficulty is the easiest of.
enum class DifficultyStrokes : std::size_t
{
    One,
    Two,
};
inline constexpr std::size_t DifficultyStrokesCount = static_cast<std::size_t>(DifficultyStrokes::Two) + 1;

// The number a difficulty is shown as.
enum class DifficultyScale : std::uint8_t
{
    // The measuring module's level.
    Level,
    // A number about the size of an osu! star rating; it is not osu!taiko's own formula.
    Stars,
};

// A chart's measured difficulty for a player on a keyboard who may use mono buzz: for each stroke count and goal the
// grade (the measuring module's own unit, 급) of the way of playing that asks the least. A grade may be infinite, for a
// goal no skill reaches. DifficultyRules turns a grade into the number shown.
struct ChartDifficulty
{
    std::array<std::array<double, DifficultyGoalCount>, DifficultyStrokesCount> grades{};

    [[nodiscard]] double GradeFor(const DifficultyStrokes strokes, const DifficultyGoal goal) const noexcept
    {
        return grades[static_cast<std::size_t>(strokes)][static_cast<std::size_t>(goal)];
    }
    friend bool operator==(const ChartDifficulty &, const ChartDifficulty &) = default;
};
