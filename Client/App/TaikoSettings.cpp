#include "App/TaikoSettings.h"
#include "App/DifficultyDisplay.h"
#include "DifficultyRules.h"
#include <algorithm>
#include <string>

namespace
{
    constexpr std::string_view ToolName = "DifficultyTool", StyleName = "DifficultyStyle", Easiest = "Easiest";

    // The text of one of the mode's entries; empty for a missing one.
    [[nodiscard]] std::string_view TextOf(const OptionValues &values, const std::string_view name)
    {
        const auto mode = values.modeSettings.find(TaikoModeId);
        if (mode == values.modeSettings.end())
            return {};
        const auto entry = mode->second.find(name);
        return entry != mode->second.end() ? std::string_view(entry->second) : std::string_view{};
    }
} // namespace

DifficultyBasis TaikoDifficultyBasis(const OptionValues &values)
{
    DifficultyBasis basis;
    const auto tool =
        std::ranges::find(DifficultyToolChoices, TextOf(values, ToolName), &DifficultyChoice<DifficultyTool>::name);
    if (tool != DifficultyToolChoices.end())
        basis.tool = tool->value;
    const auto style = DifficultyRules::FindStyle(TextOf(values, StyleName));
    if (style && DifficultyRules::Styles()[*style].tool == basis.tool)
        basis.style = style;
    return basis;
}

void SetTaikoDifficultyBasis(OptionValues &values, const DifficultyBasis &basis)
{
    auto &entries = values.modeSettings[std::string(TaikoModeId)];
    entries[std::string(ToolName)] = DifficultyChoiceOf(DifficultyToolChoices, basis.tool).name;
    const auto styles = DifficultyRules::Styles();
    const bool named = basis.style && *basis.style < styles.size();
    entries[std::string(StyleName)] = named ? styles[*basis.style].name : Easiest;
}
