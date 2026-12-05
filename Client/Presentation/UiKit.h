#pragma once
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"

#include <string>
#include <vector>

// Makes the engine controls with the Client's styles from UiTheme, so screen code places controls and never fills
// their colours or faces. Each function returns the control's node under parent, which the Canvas owns.
namespace ui_kit
{
    [[nodiscard]] PhantomCore::Visual2DNode &SearchField(const UiTheme &theme, PhantomCore::Visual2DNode &parent,
                                                         PhantomCore::Rect bounds, std::string name);
    // A form field of a panel or dialog; a number field takes the number rules too.
    [[nodiscard]] PhantomCore::Visual2DNode &FormField(const UiTheme &theme, PhantomCore::Visual2DNode &parent,
                                                       PhantomCore::Rect bounds, bool number, std::string name);
    [[nodiscard]] PhantomCore::Visual2DNode &EditorField(const UiTheme &theme, PhantomCore::Visual2DNode &parent,
                                                         PhantomCore::Rect bounds, bool number, std::string name);
    // A scroll view whose wheel unit scrolls wheelStep (a screen's list pitch, so it stays with the screen).
    [[nodiscard]] PhantomCore::Visual2DNode &ScrollView(PhantomCore::Visual2DNode &parent, PhantomCore::Rect bounds,
                                                        PhantomCore::ScrollAxis axis, float wheelStep, std::string name);
    // The scrollbar of scrollView (made by ScrollView) along its axis. rail is in scrollView's coordinates, inside
    // the view or beside it; its thickness is the theme's (UiTheme::Scrollbar).
    PhantomCore::Visual2DNode &Scrollbar(const UiTheme &theme, PhantomCore::Visual2DNode &scrollView,
                                         PhantomCore::Rect rail, std::string name = "Scrollbar");
    // A drop-down box with one of the theme's drop-down looks (UiTheme::FormDropdown and the others). The box's frame
    // is its Sprite, which the screen styles from its skin.
    [[nodiscard]] PhantomCore::Visual2DNode &Dropdown(const PhantomCore::DropdownStyle &look,
                                                      PhantomCore::Visual2DNode &parent, PhantomCore::Rect bounds,
                                                      std::vector<std::wstring> items, std::string name);
    // The drop-down of a node made by Dropdown.
    [[nodiscard]] PhantomCore::DropdownComponent &DropdownOf(PhantomCore::Visual2DNode &node);
    // The scroll view component of a node made by ScrollView.
    [[nodiscard]] PhantomCore::ScrollViewComponent &View(PhantomCore::Visual2DNode &scrollView);
} // namespace ui_kit
