#pragma once
#include "ChartDifficulty.h"
#include "Texts/TextCatalog.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <array>
#include <string>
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
// Named as the columns of the difficulty panel that hold them.
inline constexpr std::array<DifficultyChoice<DifficultyType>, 2> DifficultyTypeChoices{{
    {DifficultyType::Total, "total", "Difficulty.total"},
    {DifficultyType::Physical, "physical", "Difficulty.physical"},
}};

// In the order of DifficultyTool.
inline constexpr std::array<DifficultyChoice<DifficultyTool>, DifficultyToolCount> DifficultyToolChoices{{
    {DifficultyTool::Keyboard, "keyboard", "Difficulty.keyboard"},
    {DifficultyTool::Drum, "drum", "Difficulty.drum"},
}};

// The choice of `value` in one of the lists above; every value has one.
template <class Choices, class Value>
[[nodiscard]] constexpr const auto &DifficultyChoiceOf(const Choices &choices, const Value value)
{
    return *std::ranges::find(choices, value, &Choices::value_type::value);
}

// The text table's key of each way of playing (타법), by the measuring module's own name for it.
struct DifficultyStyleText
{
    std::string_view style;
    std::string_view textKey;
};
inline constexpr std::array DifficultyStyleTexts{
    DifficultyStyleText{"원핸드", "DifficultyStyles.oneHand"},
    DifficultyStyleText{"분업원핸드", "DifficultyStyles.bunupOneHand"},
    DifficultyStyleText{"롤링1", "DifficultyStyles.rolling1"},
    DifficultyStyleText{"분업롤링1", "DifficultyStyles.bunupRolling1"},
    DifficultyStyleText{"kkdd1", "DifficultyStyles.kkdd1"},
    DifficultyStyleText{"롤링2", "DifficultyStyles.rolling2"},
    DifficultyStyleText{"분업롤링2", "DifficultyStyles.bunupRolling2"},
    DifficultyStyleText{"kkdd2", "DifficultyStyles.kkdd2"},
    DifficultyStyleText{"한손혹사1", "DifficultyStyles.hansonHoksa1"},
    DifficultyStyleText{"분업혹사1", "DifficultyStyles.bunupHoksa1"},
    DifficultyStyleText{"이복역단혹사1", "DifficultyStyles.ibokyeokdanHoksa1"},
    DifficultyStyleText{"한손혹사2", "DifficultyStyles.hansonHoksa2"},
    DifficultyStyleText{"분업혹사2", "DifficultyStyles.bunupHoksa2"},
    DifficultyStyleText{"이복역단혹사2", "DifficultyStyles.ibokyeokdanHoksa2"},
    DifficultyStyleText{"부분양타", "DifficultyStyles.bubunYangta"},
    DifficultyStyleText{"분업부분양타", "DifficultyStyles.bunupBubunYangta"},
    DifficultyStyleText{"이복역단부분양타", "DifficultyStyles.ibokyeokdanBubunYangta"},
    DifficultyStyleText{"완전양타", "DifficultyStyles.wanjeonYangta"},
    DifficultyStyleText{"롤처리", "DifficultyStyles.rollcheori"},
    DifficultyStyleText{"마이바찌한손혹사1", "DifficultyStyles.maibachiHansonHoksa1"},
    DifficultyStyleText{"마이바찌분업혹사1", "DifficultyStyles.maibachiBunupHoksa1"},
    DifficultyStyleText{"마이바찌이복역단혹사1", "DifficultyStyles.maibachiIbokyeokdanHoksa1"},
    DifficultyStyleText{"마이바찌부분양타", "DifficultyStyles.maibachiBubunYangta"},
    DifficultyStyleText{"마이바찌분업부분양타", "DifficultyStyles.maibachiBunupBubunYangta"},
    DifficultyStyleText{"마이바찌이복역단부분양타", "DifficultyStyles.maibachiIbokyeokdanBubunYangta"},
    DifficultyStyleText{"마이바찌롤처리", "DifficultyStyles.maibachiRollcheori"},
};
// What a way of playing is called on the screen; the module's name for one the table does not know yet.
[[nodiscard]] inline std::wstring DifficultyStyleName(const TextCatalog &texts, const std::string_view style)
{
    const auto found = std::ranges::find(DifficultyStyleTexts, style, &DifficultyStyleText::style);
    const auto text = found != DifficultyStyleTexts.end() ? texts.Get(found->textKey) : std::wstring_view{};
    return text.empty() ? utf8::ToWide(style).value_or(std::wstring{}) : std::wstring(text);
}
