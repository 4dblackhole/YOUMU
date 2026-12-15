#include "Presentation/UiKit.h"
#include "Presentation/NodeParts.h"

#include <utility>

using namespace PhantomCore;

Visual2DNode &ui_kit::SearchField(const UiTheme &theme, Visual2DNode &parent, const Rect bounds, std::string name)
{
    return CreateTextField(parent, bounds, theme.SearchField(), {}, std::move(name));
}

Visual2DNode &ui_kit::FormField(const UiTheme &theme, Visual2DNode &parent, const Rect bounds, const bool number,
                                std::string name)
{
    return CreateTextField(parent, bounds, theme.FormField(number), number ? theme.NumberRules() : TextFieldRules{},
                           std::move(name));
}

Visual2DNode &ui_kit::EditorField(const UiTheme &theme, Visual2DNode &parent, const Rect bounds, const bool number,
                                  std::string name)
{
    return CreateTextField(parent, bounds, theme.EditorField(number), number ? theme.NumberRules() : TextFieldRules{},
                           std::move(name));
}

Visual2DNode &ui_kit::ScrollView(Visual2DNode &parent, const Rect bounds, const ScrollAxis axis, const float wheelStep,
                                 std::string name)
{
    auto &node = CreateScrollView(parent, bounds, axis, std::move(name));
    View(node).SetWheelStep(wheelStep);
    return node;
}

Visual2DNode &ui_kit::Scrollbar(const UiTheme &theme, Visual2DNode &scrollView, const Rect rail, std::string name)
{
    return CreateScrollbar(scrollView, rail, theme.Scrollbar(View(scrollView).Axis()).style, std::move(name));
}

Visual2DNode &ui_kit::Dropdown(const DropdownStyle &look, Visual2DNode &parent, const Rect bounds,
                               std::vector<std::wstring> items, std::string name)
{
    return CreateDropdown(parent, bounds, std::move(items), look, std::move(name));
}

DropdownComponent &ui_kit::DropdownOf(Visual2DNode &node)
{
    return ui_node::Require<DropdownComponent>(node);
}

Visual2DNode &ui_kit::Button(const ButtonStyle &look, Visual2DNode &parent, const Rect bounds, std::wstring text,
                             std::string name)
{
    return CreateButton(parent, bounds, std::move(text), look, std::move(name));
}

Visual2DNode &ui_kit::Label(const ControlTextStyle &look, Visual2DNode &parent, std::wstring text,
                            const TextAlignment alignment, std::string name)
{
    Visual2DNode &node = CreateLabel(parent, {}, L"", std::move(name));
    auto &label = *node.GetComponent<TextVisualComponent>();
    label.SetFont(look.fonts.For(text));
    label.SetFontSize(look.size);
    label.SetFontWeight(look.weight);
    label.SetTextColor(look.color);
    label.SetHorizontalAlignment(alignment);
    label.SetText(std::move(text));
    return node;
}

Visual2DNode &ui_kit::IconButton(const ButtonStyle &look, Visual2DNode &parent, const Rect bounds, const ImageHandle icon,
                                 std::wstring text, std::string name)
{
    ButtonStyle withIcon = look;
    withIcon.icon = icon;
    return CreateButton(parent, bounds, std::move(text), std::move(withIcon), std::move(name));
}

Visual2DNode &ui_kit::Switch(const UiTheme &theme, Visual2DNode &parent, const Rect bounds, std::string name)
{
    return Switch(theme.Switch(), parent, bounds, std::move(name));
}

Visual2DNode &ui_kit::Switch(const SwitchStyle &look, Visual2DNode &parent, const Rect bounds, std::string name)
{
    return CreateSwitch(parent, bounds, false, look, std::move(name));
}

void ui_kit::ShowSwitch(Visual2DNode &node, const bool on, const bool enabled)
{
    node.SetEnabled(enabled);
    SwitchOf(node).SetOn(on);
}

SwitchComponent &ui_kit::SwitchOf(Visual2DNode &node)
{
    return ui_node::Require<SwitchComponent>(node);
}

Visual2DNode &ui_kit::Tabs(const TabStyle &look, Visual2DNode &parent, const float gap, std::string name)
{
    TabStyle style = look;
    style.gap = gap;
    return CreateTabGroup(parent, {}, {}, std::move(style), std::move(name));
}

TabGroupComponent &ui_kit::TabsOf(Visual2DNode &node)
{
    return ui_node::Require<TabGroupComponent>(node);
}

Visual2DNode &ui_kit::Slider(const SliderStyle &look, Visual2DNode &parent, const Rect bounds, const SliderRange range,
                             const float value, const float valueWidth, std::string name)
{
    SliderStyle style = look;
    style.valueWidth = valueWidth;
    return CreateSlider(parent, bounds, range, value, std::move(style), std::move(name));
}

SliderComponent &ui_kit::SliderOf(Visual2DNode &node)
{
    return ui_node::Require<SliderComponent>(node);
}

namespace
{
    constexpr std::wstring_view Alternative = L" / ", ChordJoin = L"+";

    [[nodiscard]] std::wstring Trimmed(std::wstring_view text)
    {
        const auto first = text.find_first_not_of(L' ');
        if (first == std::wstring_view::npos)
            return {};
        text.remove_prefix(first);
        return std::wstring(text.substr(0, text.find_last_not_of(L' ') + 1));
    }
} // namespace

TooltipContent ui_kit::Hint(std::wstring label, std::wstring_view keys, std::wstring note)
{
    TooltipContent content;
    content.label = std::move(label);
    content.note = std::move(note);
    TooltipJoin join = TooltipJoin::None;
    while (!keys.empty())
    {
        const auto alternative = keys.find(Alternative);
        std::wstring_view chord = keys.substr(0, alternative);
        for (;;)
        {
            const auto plus = chord.find(ChordJoin);
            content.keys.push_back({Trimmed(chord.substr(0, plus)), join});
            if (plus == std::wstring_view::npos)
                break;
            join = TooltipJoin::Chord;
            chord.remove_prefix(plus + ChordJoin.size());
        }
        if (alternative == std::wstring_view::npos)
            break;
        join = TooltipJoin::Alternative;
        keys.remove_prefix(alternative + Alternative.size());
    }
    return content;
}

ScrollViewComponent &ui_kit::View(Visual2DNode &scrollView)
{
    return ui_node::Require<ScrollViewComponent>(scrollView);
}
