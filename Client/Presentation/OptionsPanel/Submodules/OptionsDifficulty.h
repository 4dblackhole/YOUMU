#pragma once
#include "OptionsGroup.h"
#include "OptionsHeading.h"

#include <cstddef>
#include <vector>

// Visual's difficulty: the scale, goal and type of every shown chart difficulty (App/DifficultyDisplay.h). What only one
// game mode has (Taiko's way of playing) is that mode's own group under this one (OptionsModes).
class OptionsDifficulty final : public OptionsGroup
{
  public:
    using OptionsGroup::OptionsGroup;

    [[nodiscard]] std::vector<float> FieldHeights() const override;
    void Create() override;
    void Refresh() override;
    void Update(double elapsedSeconds) override;
    void Shutdown() noexcept override;
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action) override;
    void AppendCombos(std::vector<PhantomCore::Visual2DNode *> &combos) const override;

  private:
    // Saves the choice at index as option's value.
    template <class Choices, class Value>
    void Choose(const Choices &choices, Value OptionValues::*option, std::size_t index);

    OptionsHeading heading_;
    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> scaleLabel_, scaleCombo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> goalLabel_, goalCombo_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> typeLabel_, typeCombo_;
};
