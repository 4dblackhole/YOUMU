#include "OptionsCategory.h"
#include "OptionsPanelStyle.h"
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

OptionsPointer OptionsCategory::ProcessPointer(const InputState &, std::optional<Point>, NodeId)
{
    return OptionsPointer::Free;
}

void OptionsCategory::HandleKey(std::uint16_t) {}

void OptionsCategory::AppendCombos(std::vector<Visual2DNode *> &) const {}

void OptionsCategory::UpdateModal(NodeId) {}

Visual2DNode &OptionsCategory::CreateComboField(const std::string &name, Borrowed<Visual2DNode> &label,
                                                std::vector<std::wstring> items)
{
    return CreateComboField(name, label, std::move(items), ControlHeight);
}

Visual2DNode &OptionsCategory::CreateComboField(const std::string &name, Borrowed<Visual2DNode> &label,
                                                std::vector<std::wstring> items, const float fieldControlHeight)
{
    auto &content = context_.Content();
    const float top = context_.NextField(fieldControlHeight);
    label = CreateFieldLabel(context_.Fonts(), content, top, "Options." + name + ".Label");
    auto &combo = ui_kit::Dropdown(
        context_.Theme().FormDropdown(), content,
        TopLeft({ContentLeft, top + ControlOffset, FieldWidth, ControlHeight}, context_.ContentHeight()),
        std::move(items), "Options." + name + ".Combo");
    ConfigureCombo(combo);
    AddFieldLine(content, combo, "Options." + name + ".Line");
    return combo;
}

Visual2DNode &OptionsCategory::CreateTabField(const std::string &name, Borrowed<Visual2DNode> &label)
{
    auto &content = context_.Content();
    const float top = context_.NextField(ControlHeight);
    label = CreateFieldLabel(context_.Fonts(), content, top, "Options." + name + ".Label");
    auto &tabs =
        ui_kit::Tabs(SegmentedTabsLook(context_.Theme()), content, SegmentGap, "Options." + name + ".Tabs");
    tabs.SetBounds(TopLeft({ContentLeft, top + ControlOffset, FieldWidth, ControlHeight}, context_.ContentHeight()));
    return tabs;
}
