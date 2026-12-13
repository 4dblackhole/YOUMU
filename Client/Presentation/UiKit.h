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
    // A button with one of the theme's looks (UiTheme::PrimaryButton and the others).
    [[nodiscard]] PhantomCore::Visual2DNode &Button(const PhantomCore::ButtonStyle &look, PhantomCore::Visual2DNode &parent,
                                                    PhantomCore::Rect bounds, std::wstring text, std::string name);
    // A button with a look and an icon before its text (or alone without text: then it stands padding from the
    // left, so a square button of padding * 2 + iconSize centres it).
    [[nodiscard]] PhantomCore::Visual2DNode &IconButton(const PhantomCore::ButtonStyle &look,
                                                        PhantomCore::Visual2DNode &parent, PhantomCore::Rect bounds,
                                                        PhantomCore::ImageHandle icon, std::wstring text,
                                                        std::string name);
    [[nodiscard]] PhantomCore::Visual2DNode &Switch(const UiTheme &theme, PhantomCore::Visual2DNode &parent,
                                                    PhantomCore::Rect bounds, std::string name);
    // A switch in a look of its own (a captioned row's: SetCaption on SwitchOf).
    [[nodiscard]] PhantomCore::Visual2DNode &Switch(const PhantomCore::SwitchStyle &look, PhantomCore::Visual2DNode &parent,
                                                    PhantomCore::Rect bounds, std::string name);
    // Shows a switch's state; a disabled one takes no click.
    void ShowSwitch(PhantomCore::Visual2DNode &node, bool on, bool enabled);
    [[nodiscard]] PhantomCore::SwitchComponent &SwitchOf(PhantomCore::Visual2DNode &node);
    // A tab group with a tab look and the screen's gap between tabs; the screen gives the tabs (TabsOf().SetTabs).
    [[nodiscard]] PhantomCore::Visual2DNode &Tabs(const PhantomCore::TabStyle &look, PhantomCore::Visual2DNode &parent,
                                                  float gap, std::string name);
    [[nodiscard]] PhantomCore::TabGroupComponent &TabsOf(PhantomCore::Visual2DNode &node);
    // A slider with a look; valueWidth is the room for the value after the track (0 for none).
    [[nodiscard]] PhantomCore::Visual2DNode &Slider(const PhantomCore::SliderStyle &look, PhantomCore::Visual2DNode &parent,
                                                    PhantomCore::Rect bounds, PhantomCore::SliderRange range, float value,
                                                    float valueWidth, std::string name);
    [[nodiscard]] PhantomCore::SliderComponent &SliderOf(PhantomCore::Visual2DNode &node);
    // A line of text in a text look, placed by the screen; the face is the one for text.
    [[nodiscard]] PhantomCore::Visual2DNode &Label(const PhantomCore::ControlTextStyle &look,
                                                   PhantomCore::Visual2DNode &parent, std::wstring text,
                                                   PhantomCore::TextAlignment alignment, std::string name);
    // A hint: its label, its shortcut written like L"Ctrl+O" (a chord, chips joined by "+") or L"Esc / Enter"
    // (alternatives, joined by "/"), and a lighter note.
    [[nodiscard]] PhantomCore::TooltipContent Hint(std::wstring label, std::wstring_view keys = {},
                                                   std::wstring note = {});
    // The scroll view component of a node made by ScrollView.
    [[nodiscard]] PhantomCore::ScrollViewComponent &View(PhantomCore::Visual2DNode &scrollView);
} // namespace ui_kit
