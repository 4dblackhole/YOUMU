#include "OptionsGroup.h"
#include "OptionsPanelStyle.h"
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

OptionsPointer OptionsGroup::ProcessPointer(const InputState &, std::optional<Point>, NodeId)
{
    return OptionsPointer::Free;
}

void OptionsGroup::HandleKey(std::uint16_t) {}

void OptionsGroup::AppendCombos(std::vector<Visual2DNode *> &) const {}

void OptionsGroup::UpdateModal(NodeId) {}

Visual2DNode &OptionsGroup::CreateComboField(const std::string &name, Borrowed<Visual2DNode> &label,
                                                std::vector<std::wstring> items)
{
    return CreateComboField(name, label, std::move(items), ControlHeight);
}

Visual2DNode &OptionsGroup::CreateComboField(const std::string &name, Borrowed<Visual2DNode> &label,
                                                std::vector<std::wstring> items, const float fieldControlHeight)
{
    const float top = context_->NextField(fieldControlHeight);
    label = CreateFieldLabel(context_->Fonts(), context_->Content(), top, "Options." + name + ".Label");
    return CreateCombo(name, top + ControlOffset, std::move(items));
}

Visual2DNode &OptionsGroup::CreateCombo(const std::string &name, const float top, std::vector<std::wstring> items)
{
    auto &content = context_->Content();
    auto &combo = ui_kit::Dropdown(context_->Theme().FormDropdown(), content,
                                   TopLeft({ContentLeft, top, FieldWidth, ControlHeight}, context_->ContentHeight()),
                                   std::move(items), "Options." + name + ".Combo");
    ConfigureCombo(combo);
    AddFieldLine(content, combo, "Options." + name + ".Line");
    return combo;
}

Visual2DNode &OptionsGroup::CreateTabField(const std::string &name, Borrowed<Visual2DNode> &label)
{
    const float top = context_->NextField(ControlHeight);
    label = CreateFieldLabel(context_->Fonts(), context_->Content(), top, "Options." + name + ".Label");
    return CreateTabs(name, top + ControlOffset);
}

Visual2DNode &OptionsGroup::CreateTabs(const std::string &name, const float top)
{
    auto &tabs = ui_kit::Tabs(SegmentedTabsLook(context_->Theme()), context_->Content(), SegmentGap,
                              "Options." + name + ".Tabs");
    tabs.SetBounds(TopLeft({ContentLeft, top, FieldWidth, ControlHeight}, context_->ContentHeight()));
    return tabs;
}
