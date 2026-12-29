#pragma once
#include "OptionsCategory.h"
#include <cstddef>
#include <vector>

// Taiko: the way of playing every shown chart difficulty is of (App/TaikoSettings.h), as the tool's tabs and under them
// the list of the easiest and each way of playing of that tool.
class OptionsTaiko final : public OptionsCategory
{
  public:
    using OptionsCategory::OptionsCategory;

    [[nodiscard]] OptionsCategoryTitle Title() const override;
    [[nodiscard]] std::vector<float> FieldHeights() const override;
    void Create() override;
    void Refresh() override;
    void Shutdown() noexcept override;
    [[nodiscard]] bool ProcessAction(const PhantomCore::Action &action) override;
    void AppendCombos(std::vector<PhantomCore::Visual2DNode *> &combos) const override;

  private:
    // Another tool starts from its easiest way of playing.
    void SelectTool(std::size_t index);
    // The list's first row is the easiest; the others are styles_ in order.
    void SelectStyle(std::size_t index);

    // The ways of playing the list shows: those of the saved tool, as indices of DifficultyRules::Styles(), in its
    // order.
    std::vector<std::size_t> styles_;
    // Nodes of the options panel's Canvas, which owns them; Shutdown forgets them before the Canvas goes.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> styleLabel_, toolTabs_, styleCombo_;
};
