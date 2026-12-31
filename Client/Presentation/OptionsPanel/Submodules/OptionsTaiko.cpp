#include "OptionsTaiko.h"
#include "App/DifficultyDisplay.h"
#include "App/TaikoSettings.h"
#include "DifficultyRules.h"
#include "OptionsPanelStyle.h"
#include "Presentation/ModePresentation.h"
#include <algorithm>
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    // The tool's tabs, the gap, then the list of its ways of playing.
    constexpr float StyleControlHeight = ControlHeight + ControlRowGap + ControlHeight;
    // The list's rows before the ways of playing: the easiest.
    constexpr std::size_t RowsBeforeStyles = 1;
} // namespace

OptionsCategoryTitle OptionsTaiko::Title() const
{
    return {std::string(TaikoModeId), "Icons.drum", ModeNameTextKey(TaikoModeId)};
}

std::vector<float> OptionsTaiko::FieldHeights() const
{
    return {FieldHeight(StyleControlHeight)};
}

void OptionsTaiko::Create()
{
    const float top = context_->NextField(StyleControlHeight);
    styleLabel_ = CreateFieldLabel(context_->Fonts(), context_->Content(), top, "Options.DifficultyStyle.Label");
    toolTabs_ = CreateTabs("DifficultyStyle", top + ControlOffset);
    styleCombo_ = CreateCombo("DifficultyStyle", top + ControlOffset + ControlHeight + ControlRowGap);
}

void OptionsTaiko::Refresh()
{
    const auto &texts = context_->Texts();
    const auto basis = TaikoDifficultyBasis(context_->Settings().Values());
    SetCaption(context_->Fonts(), *styleLabel_, std::wstring(texts.Get("Difficulty.style")));
    std::vector<std::wstring> tools;
    for (const auto &tool : DifficultyToolChoices)
        tools.emplace_back(texts.Get(tool.textKey));
    auto &toolTabs = ui_kit::TabsOf(*toolTabs_);
    ShowSegmentTabs(toolTabs, std::move(tools));
    toolTabs.SetChosen(static_cast<std::size_t>(basis.tool));

    styles_.clear();
    std::vector<std::wstring> rows{std::wstring(texts.Get("Difficulty.styleEasiest"))};
    const auto styles = DifficultyRules::Styles();
    for (std::size_t style = 0; style < styles.size(); ++style)
    {
        if (styles[style].tool != basis.tool)
            continue;
        styles_.push_back(style);
        rows.push_back(DifficultyStyleName(texts, styles[style].name));
    }
    const auto chosen = basis.style ? std::ranges::find(styles_, *basis.style) : styles_.end();
    auto &list = ui_kit::DropdownOf(*styleCombo_);
    list.SetItems(std::move(rows));
    const bool listed = chosen != styles_.end();
    list.SetSelectedIndex(listed ? RowsBeforeStyles + static_cast<std::size_t>(chosen - styles_.begin()) : 0);
}

bool OptionsTaiko::ProcessAction(const Action &action)
{
    const auto selected = action.SelectedIndex();
    if (!selected)
        return false;
    const bool tool = action.source == toolTabs_->Id();
    if (!tool && action.source != styleCombo_->Id())
        return false;
    context_->CancelKeyboardEdit();
    if (tool)
        SelectTool(*selected);
    else
        SelectStyle(*selected);
    return true;
}

void OptionsTaiko::SelectTool(const std::size_t index)
{
    auto candidate = context_->Settings().Values();
    const auto tool = static_cast<DifficultyTool>(index);
    if (index >= DifficultyToolCount || tool == TaikoDifficultyBasis(candidate).tool)
        return;
    SetTaikoDifficultyBasis(candidate, {tool, std::nullopt});
    // Song select reads the saved value on its next update; nothing is measured again.
    static_cast<void>(context_->Save(candidate));
    Refresh();
    context_->RefreshStatus();
}

void OptionsTaiko::SelectStyle(const std::size_t index)
{
    if (index >= RowsBeforeStyles + styles_.size())
        return;
    auto candidate = context_->Settings().Values();
    auto basis = TaikoDifficultyBasis(candidate);
    basis.style = index < RowsBeforeStyles ? std::nullopt : std::optional{styles_[index - RowsBeforeStyles]};
    SetTaikoDifficultyBasis(candidate, basis);
    static_cast<void>(context_->Save(candidate));
    Refresh();
    context_->RefreshStatus();
}

void OptionsTaiko::AppendCombos(std::vector<Visual2DNode *> &combos) const
{
    combos.push_back(styleCombo_.Get());
}

void OptionsTaiko::Shutdown() noexcept
{
    styleLabel_.Reset();
    toolTabs_.Reset();
    styleCombo_.Reset();
    styles_.clear();
}
