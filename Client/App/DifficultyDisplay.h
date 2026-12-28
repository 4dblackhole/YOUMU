#pragma once
#include "ChartDifficulty.h"
#include <algorithm>
#include <array>
#include <string_view>

// The difficulty options' choices in their lists' order: what Option.ini calls each, and the text it is shown with.
template <class Value> struct DifficultyChoice
{
    Value value;
    std::string_view name;
    std::string_view textKey;
};
inline constexpr std::array<DifficultyChoice<DifficultyScale>, 2> DifficultyScaleChoices{{
    {DifficultyScale::Level, "level", "Difficulty.scaleLevel"},
    {DifficultyScale::Stars, "sr", "Difficulty.scaleStars"},
}};
inline constexpr std::array<DifficultyChoice<DifficultyGoal>, DifficultyGoalCount> DifficultyGoalChoices{{
    {DifficultyGoal::Perfect, "perfect", "Difficulty.goalPerfect"},
    {DifficultyGoal::FullCombo, "fullcombo", "Difficulty.goalFullCombo"},
    {DifficultyGoal::Accuracy99, "99", "Difficulty.goal99"},
    {DifficultyGoal::Accuracy96, "96", "Difficulty.goal96"},
    {DifficultyGoal::Accuracy90, "90", "Difficulty.goal90"},
    {DifficultyGoal::Accuracy85, "85", "Difficulty.goal85"},
}};

// The choice of `value` in one of the lists above; every value has one.
template <class Choices, class Value>
[[nodiscard]] constexpr const auto &DifficultyChoiceOf(const Choices &choices, const Value value)
{
    return *std::ranges::find(choices, value, &Choices::value_type::value);
}
