#include "Presentation/UiKit.h"

#include <stdexcept>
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
    auto *dropdown = node.GetComponent<DropdownComponent>();
    if (dropdown == nullptr)
        throw std::logic_error("A drop-down node is made by ui_kit::Dropdown."); // style-allow(throw): a programming error, not user data.
    return *dropdown;
}

ScrollViewComponent &ui_kit::View(Visual2DNode &scrollView)
{
    auto *view = scrollView.GetComponent<ScrollViewComponent>();
    if (view == nullptr)
        throw std::logic_error("A scroll view node is made by ui_kit::ScrollView."); // style-allow(throw): a programming error, not user data.
    return *view;
}
