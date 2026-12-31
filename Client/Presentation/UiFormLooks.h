#pragma once
#include "PhantomCore.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiTheme.h"
#include <string>
#include <utility>

// Form controls the light panels share (the options drawer, Play options): white fields that brighten under the
// pointer, number boxes in the number face, and segmented tabs whose chosen tab is filled with the brand colour.
namespace ui_form
{
    constexpr auto FieldColor = ui_colors::theme::Field, FieldHoverColor = ui_colors::theme::FieldHover;
    constexpr auto FieldPressedColor = ui_colors::theme::PalePressed, FieldDisabledColor = ui_colors::theme::FieldDisabled;
    constexpr auto FieldLineColor = ui_colors::theme::FieldLine;
    constexpr float SegmentBorder = 1;

    // A number box (the engine NumberBoxComponent): the theme's number text in the field colours (white while
    // typing), boxWidth wide, with its unit after it in the caption colour.
    [[nodiscard]] inline PhantomCore::NumberBoxStyle NumberBoxLook(const UiTheme &theme, const float boxWidth,
                                                                    std::wstring unit)
    {
        PhantomCore::NumberBoxStyle style;
        style.field = theme.FormField(true);
        style.frame = PhantomCore::ControlFill::Solid(FieldColor);
        style.frame.states.hovered = FieldHoverColor;
        style.frame.states.pressed = FieldPressedColor;
        style.frame.states.disabled = FieldDisabledColor;
        style.frame.states.focused = FieldHoverColor;
        style.boxWidth = boxWidth;
        style.unit = std::move(unit);
        style.unitText = {theme.Fonts().TextSet(), 13, 400, ui_colors::theme::Caption};
        return style;
    }

    // Segmented tabs: FormTabs' text on white fields with a field-line border, the chosen tab filled with the brand
    // colour. The gap between the tabs is given where the row is made (ui_kit::Tabs).
    [[nodiscard]] inline PhantomCore::TabStyle SegmentedTabsLook(const UiTheme &theme)
    {
        PhantomCore::TabStyle style = theme.FormTabs();
        style.chosenText = ui_colors::White;
        style.background = PhantomCore::StateColors::Solid(FieldColor);
        style.background.hovered = FieldHoverColor;
        style.background.pressed = FieldPressedColor;
        style.background.disabled = FieldDisabledColor;
        style.chosenBackground = PhantomCore::StateColors::Solid(ui_colors::theme::Brand);
        style.border = FieldLineColor;
        style.borderThickness = SegmentBorder;
        style.underlineThickness = 0;
        return style;
    }
    // The field line under a box (a number box, a text field): 2 tall at the box's bottom, above the box.
    inline PhantomCore::Visual2DNode &AddFieldLine(PhantomCore::Visual2DNode &parent, const PhantomCore::Rect bounds,
                                                   const int boxZIndex, const std::string &name)
    {
        auto &line = PhantomCore::CreateSprite(parent, {bounds.x, bounds.y, bounds.width, 2}, {}, name);
        line.GetComponent<PhantomCore::SpriteVisualComponent>()->SetStyle(
            {FieldLineColor, FieldLineColor, FieldLineColor, FieldLineColor});
        line.SetZIndex(boxZIndex + 1);
        return line;
    }
} // namespace ui_form
