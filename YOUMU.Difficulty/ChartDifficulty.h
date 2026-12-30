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

// What a chart is played with: two keys under two fingers of each hand, or a stick (or one finger) in each.
enum class DifficultyTool : std::size_t
{
    Keyboard,
    Drum,
};
inline constexpr std::size_t DifficultyToolCount = static_cast<std::size_t>(DifficultyTool::Drum) + 1;

// Which difficulty of a way of playing is shown (StyleGrade): all it asks, or what its strokes alone ask.
enum class DifficultyType : std::uint8_t
{
    Total,
    Physical,
};

// The number a difficulty is shown as.
enum class DifficultyScale : std::uint8_t
{
    // The measuring module's level.
    Level,
    // A number about the size of an osu! star rating; it is not osu!taiko's own formula.
    Stars,
};

// The grade (the measuring module's own unit, 급) of each goal, in the order of DifficultyGoal. A grade may be infinite,
// for a goal no skill reaches. DifficultyRules turns a grade into the number shown.
using GoalGrades = std::array<double, DifficultyGoalCount>;

// A chart's measured difficulty for a player on a keyboard who may use mono buzz: for each stroke count and goal the
// grade of the way of playing that asks the least. It is the total GradesFor (DifficultyRules.h) picks from the chart's
// table for a basis nobody chose.
struct ChartDifficulty
{
    std::array<GoalGrades, DifficultyStrokesCount> grades{};

    [[nodiscard]] double GradeFor(const DifficultyStrokes strokes, const DifficultyGoal goal) const noexcept
    {
        return grades[static_cast<std::size_t>(strokes)][static_cast<std::size_t>(goal)];
    }
    friend bool operator==(const ChartDifficulty &, const ChartDifficulty &) = default;
};
