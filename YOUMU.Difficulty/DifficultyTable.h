#pragma once
#include "ChartDifficulty.h"
#include "Common/RhythmTypes.h"
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A way of playing (타법) the measuring module knows. `name` is the module's and lives as long as the program.
struct DifficultyStyle
{
    std::string_view name;
    DifficultyTool tool{};
    // The strokes a hand makes of one motion there.
    DifficultyStrokes strokes{};
};

// The loosest hitting a value was reached with: how far the hits are mashed (the measuring module's own number for it)
// and whether they are buzzed. A graph is measured the same way (DifficultyRules::MeasureGraph).
struct DifficultyWay
{
    std::size_t mash{};
    bool buzzes{};
    friend bool operator==(const DifficultyWay &, const DifficultyWay &) = default;
};

// What one goal asks of one way of playing, as grades (ChartDifficulty). `physical` and `reading` are what the goal
// would ask if the other side asked nothing, so all three are on one scale; they are close to that and never over
// `total`. Infinite for a goal no skill reaches.
struct StyleGrade
{
    double physical{};
    double reading{};
    double total{};
    DifficultyWay way;
    friend bool operator==(const StyleGrade &, const StyleGrade &) = default;
};
// In the order of DifficultyGoal.
using StyleGrades = std::array<StyleGrade, DifficultyGoalCount>;

// Every value of a chart. Both lists have one entry per way of playing, in the order of DifficultyRules::Styles().
struct DifficultyTable
{
    // The player never buzzes, and the player may (each value is then the lower of buzzing and not).
    std::vector<StyleGrades> plain, buzzing;

    [[nodiscard]] const std::vector<StyleGrades> &For(const bool monoBuzz) const noexcept
    {
        return monoBuzz ? buzzing : plain;
    }
    friend bool operator==(const DifficultyTable &, const DifficultyTable &) = default;
};

// What a list of charts keeps of one way of playing: the grades of every goal it may show, of a player who may buzz
// (StyleGrade in DifficultyTable::buzzing).
struct ListedStyle
{
    GoalGrades total{}, physical{};

    [[nodiscard]] const GoalGrades &For(const DifficultyType type) const noexcept
    {
        return type == DifficultyType::Physical ? physical : total;
    }
    friend bool operator==(const ListedStyle &, const ListedStyle &) = default;
};
// Of each table, in the order of DifficultyRules::Styles().
using ListedStyles = std::vector<ListedStyle>;
[[nodiscard]] ListedStyles ListedStylesOf(const DifficultyTable &table);

// The way of playing a chart's shown difficulty is of.
struct DifficultyBasis
{
    DifficultyTool tool{DifficultyTool::Keyboard};
    // One way of playing of the tool, an index of DifficultyRules::Styles(); none is the easiest of the tool's.
    std::optional<std::size_t> style;
    friend bool operator==(const DifficultyBasis &, const DifficultyBasis &) = default;
};

// One way of playing over the whole chart: the grades of every hit on the scale of StyleGrade, in time order.
struct DifficultyGraph
{
    struct Hit
    {
        RhythmTime time{};
        double physical{};
        double reading{};
        double total{};
    };
    std::vector<Hit> hits;
};

// One of the numbers a chart is measured by, spelled as a parameter file spells it.
struct DifficultyParameter
{
    std::string_view name;
    std::string text;
};
