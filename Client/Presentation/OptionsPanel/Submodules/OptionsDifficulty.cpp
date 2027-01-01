#include "OptionsDifficulty.h"
#include "App/DifficultyDisplay.h"
#include "OptionsPanelStyle.h"
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    // A list of one of the options with the saved value chosen.
    template <class Choices, class Value>
    void ShowChoices(Visual2DNode &combo, const TextCatalog &texts, const Choices &choices, const Value saved)
    {
        std::vector<std::wstring> items;
        for (const auto &choice : choices)
            items.emplace_back(texts.Get(choice.textKey));
        auto &list = ui_kit::DropdownOf(combo);
        list.SetItems(std::move(items));
        list.SetSelectedIndex(static_cast<std::size_t>(&DifficultyChoiceOf(choices, saved) - choices.data()));
    }
} // namespace

std::vector<float> OptionsDifficulty::FieldHeights() const
{
    constexpr float control = FieldHeight(ControlHeight);
    return {BareFieldHeight(HeadingHeight), control, control, control};
}

void OptionsDifficulty::Create()
{
    heading_.Create(*context_, "Difficulty");
    scaleCombo_ = CreateComboField("DifficultyScale", scaleLabel_);
    goalCombo_ = CreateComboField("DifficultyGoal", goalLabel_);
    typeCombo_ = CreateComboField("DifficultyType", typeLabel_);
}

void OptionsDifficulty::Refresh()
{
    const auto &texts = context_->Texts();
    const auto &saved = context_->Settings().Values();
    heading_.Refresh(*context_, "Difficulty.title");
    SetCaption(context_->Fonts(), *scaleLabel_, std::wstring(texts.Get("Difficulty.scale")));
    ShowChoices(*scaleCombo_, texts, DifficultyScaleChoices, saved.difficultyScale);
    SetCaption(context_->Fonts(), *goalLabel_, std::wstring(texts.Get("Difficulty.goal")));
    ShowChoices(*goalCombo_, texts, DifficultyGoalChoices, saved.difficultyGoal);
    SetCaption(context_->Fonts(), *typeLabel_, std::wstring(texts.Get("Difficulty.type")));
    ShowChoices(*typeCombo_, texts, DifficultyTypeChoices, saved.difficultyType);
}

void OptionsDifficulty::Update(double)
{
    heading_.Update();
}

bool OptionsDifficulty::ProcessAction(const Action &action)
{
    const auto selected = action.SelectedIndex();
    if (!selected)
        return false;
    if (action.source == scaleCombo_->Id())
        Choose(DifficultyScaleChoices, &OptionValues::difficultyScale, *selected);
    else if (action.source == goalCombo_->Id())
        Choose(DifficultyGoalChoices, &OptionValues::difficultyGoal, *selected);
    else if (action.source == typeCombo_->Id())
        Choose(DifficultyTypeChoices, &OptionValues::difficultyType, *selected);
    else
        return false;
    return true;
}

template <class Choices, class Value>
void OptionsDifficulty::Choose(const Choices &choices, Value OptionValues::*const option, const std::size_t index)
{
    // A number being typed ends, and is saved, before the values are read.
    context_->CancelKeyboardEdit();
    if (index >= choices.size())
        return;
    auto candidate = context_->Settings().Values();
    candidate.*option = choices[index].value;
    // Song select reads the saved value on its next update; nothing is measured again.
    static_cast<void>(context_->Save(candidate));
    Refresh();
    context_->RefreshStatus();
}

void OptionsDifficulty::AppendCombos(std::vector<Visual2DNode *> &combos) const
{
    combos.insert(combos.end(), {scaleCombo_.Get(), goalCombo_.Get(), typeCombo_.Get()});
}

void OptionsDifficulty::Shutdown() noexcept
{
    heading_.Shutdown();
    scaleLabel_.Reset();
    scaleCombo_.Reset();
    goalLabel_.Reset();
    goalCombo_.Reset();
    typeLabel_.Reset();
    typeCombo_.Reset();
}
