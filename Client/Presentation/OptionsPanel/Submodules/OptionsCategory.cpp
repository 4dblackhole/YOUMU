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
    const float top = context_->NextField(fieldControlHeight);
    label = CreateFieldLabel(context_->Fonts(), context_->Content(), top, "Options." + name + ".Label");
    return CreateCombo(name, top + ControlOffset, std::move(items));
}

Visual2DNode &OptionsCategory::CreateCombo(const std::string &name, const float top, std::vector<std::wstring> items)
{
    auto &content = context_->Content();
    auto &combo = ui_kit::Dropdown(context_->Theme().FormDropdown(), content,
                                   TopLeft({ContentLeft, top, FieldWidth, ControlHeight}, context_->ContentHeight()),
                                   std::move(items), "Options." + name + ".Combo");
    ConfigureCombo(combo);
    AddFieldLine(content, combo, "Options." + name + ".Line");
    return combo;
}

Visual2DNode &OptionsCategory::CreateTabField(const std::string &name, Borrowed<Visual2DNode> &label)
{
    const float top = context_->NextField(ControlHeight);
    label = CreateFieldLabel(context_->Fonts(), context_->Content(), top, "Options." + name + ".Label");
    return CreateTabs(name, top + ControlOffset);
}

Visual2DNode &OptionsCategory::CreateTabs(const std::string &name, const float top)
{
    auto &tabs = ui_kit::Tabs(SegmentedTabsLook(context_->Theme()), context_->Content(), SegmentGap,
                              "Options." + name + ".Tabs");
    tabs.SetBounds(TopLeft({ContentLeft, top, FieldWidth, ControlHeight}, context_->ContentHeight()));
    return tabs;
}
