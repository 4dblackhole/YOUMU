#pragma once
#include "PhantomCore.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiKit.h"
#include "Presentation/UiFonts.h"
#include "Texts/Options/OptionTexts.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <vector>

// Drawer geometry and styling (UI-02 options panel), in 1280x720 logical units.
// Layout rectangles are written from the top-left of their parent and converted
// with TopLeft, because Visual2D places children from the parent's bottom-left.
namespace options_ui
{
    constexpr float PanelWidth = 432, PanelHeight = 720;
    constexpr float RailWidth = 64, RailExpandedWidth = 184;
    constexpr float RailButtonTop = 8, RailButtonHeight = 60, RailIconSize = 24;
    constexpr float BodyLeft = RailWidth, BodyWidth = PanelWidth - RailWidth;
    constexpr float HeaderHeight = 68, FooterMinimumHeight = 72;
    constexpr float ContentLeft = 24, FieldWidth = 308;
    // Body pixels one wheel unit scrolls.
    constexpr float BodyWheelStep = 36;
    constexpr float SectionPaddingTop = 22, SectionHeaderHeight = 26, SectionPaddingBottom = 28;
    constexpr float FieldGap = 16, LabelHeight = 18, ControlOffset = 24, ControlHeight = 40;
    constexpr float KeyCardHeight = 64;
    // Inline slider rows (the three volumes): caption, track and value on one 36-tall row each.
    constexpr float InlineRowHeight = 36;
    // Screen position: the monitor box, a gap, then the X, Y and Center row.
    // The gap above a second row of controls in one field (screen position, resolution).
    constexpr float ControlRowGap = 8;
    constexpr float PositionBoxHeight = 120;
    constexpr float PositionControlHeight = PositionBoxHeight + ControlRowGap + ControlHeight;
    // Resolution: the drop-down, the gap, then the width and height row.
    constexpr float ResolutionControlHeight = ControlHeight + ControlRowGap + ControlHeight;
    // The axis letters before number fields (screen position X and Y, resolution W and H).
    constexpr float AxisLetterSize = 13;
    constexpr std::uint16_t AxisLetterWeight = 600;
    // A press on a drawer number box must move this far sideways before it becomes a drag.
    constexpr float NumberDragThreshold = 4.0F;

    // A captioned field's height in the body: its gap above, the caption line and the control.
    [[nodiscard]] constexpr float FieldHeight(const float controlHeight) noexcept
    {
        return FieldGap + ControlOffset + controlHeight;
    }
    // A block of inline rows has no caption line above it.
    [[nodiscard]] constexpr float InlineRowsHeight(const std::size_t rows) noexcept
    {
        return FieldGap + InlineRowHeight * static_cast<float>(rows);
    }

    constexpr auto DrawerColor = ui_colors::Rgb(0xF3F8FE);
    constexpr auto RailColor = ui_colors::theme::BrandDeep;
    constexpr auto FieldColor = ui_colors::Rgb(0xFFFFFF, .74F), FieldHoverColor = ui_colors::Rgb(0xFFFFFF);
    constexpr auto FieldPressedColor = ui_colors::Rgb(0xE6EEFC), FieldDisabledColor = ui_colors::Rgb(0xFFFFFF, .4F);
    constexpr auto FieldLineColor = ui_colors::Rgb(0xB5CFF5);
    constexpr auto RailIdleColor = ui_colors::Rgb(0xFFFFFF, .62F);
    constexpr auto WarningColor = ui_colors::Rgb(0x6E4700);
    constexpr auto ModalColor = ui_colors::Rgb(0xF0F8FF, .98F);
    constexpr auto HeadingColor = ui_colors::theme::Ink, LabelColor = ui_colors::theme::Ink;

    [[nodiscard]] constexpr PhantomCore::Rect TopLeft(const PhantomCore::Rect bounds, const float parentHeight) noexcept
    {
        return {bounds.x, parentHeight - bounds.y - bounds.height, bounds.width, bounds.height};
    }

    template <typename Component> [[nodiscard]] Component &RequireComponent(PhantomCore::Visual2DNode &node)
    {
        Component *component = node.GetComponent<Component>();
        if (component == nullptr)
        {
            throw std::logic_error("The options panel is missing a required component.");
        }
        return *component;
    }

    inline void SetColors(PhantomCore::Visual2DNode &node, const PhantomCore::Color normal,
                          const PhantomCore::Color hovered, const PhantomCore::Color pressed,
                          const PhantomCore::Color disabled)
    {
        PhantomCore::VisualStyle style{};
        style.normal = normal;
        style.hovered = hovered;
        style.pressed = pressed;
        style.disabled = disabled;
        RequireComponent<PhantomCore::SpriteVisualComponent>(node).SetStyle(style);
    }
    inline void SetPanelColor(PhantomCore::Visual2DNode &node, const PhantomCore::Color color)
    {
        SetColors(node, color, color, color, color);
    }
    // Recolours a white skin icon and keeps its image; an icon the skin lacks stays transparent
    // instead of becoming a square.
    inline void TintIcon(PhantomCore::Visual2DNode &icon, const PhantomCore::Color colour)
    {
        auto &sprite = RequireComponent<PhantomCore::SpriteVisualComponent>(icon);
        auto style = sprite.Style();
        if (style.normal.alpha <= 0)
            return;
        style.normal = style.hovered = style.pressed = style.disabled = colour;
        sprite.SetStyle(style);
    }
    // White field with the redesign's hover and press states.
    inline void SetFieldColors(PhantomCore::Visual2DNode &node)
    {
        SetColors(node, FieldColor, FieldHoverColor, FieldPressedColor, FieldDisabledColor);
    }

    // Caption text: Nunito, or Noto Sans KR when the string holds Hangul/Kana/Han. The helpers that set a face take
    // the fonts the panel borrowed from the game client (OptionsContext::Fonts).
    inline void StyleCaption(const UiFonts &fonts, PhantomCore::TextVisualComponent &text, const float size,
                             const std::uint16_t weight, const PhantomCore::Color color,
                             const PhantomCore::TextAlignment alignment = PhantomCore::TextAlignment::Leading)
    {
        text.SetFont(fonts.Text(text.Text()));
        text.SetFontSize(size);
        text.SetFontWeight(weight);
        text.SetTextColor(color);
        text.SetHorizontalAlignment(alignment);
    }
    // Number text: Barlow Semi Condensed.
    inline void StyleNumber(const UiFonts &fonts, PhantomCore::TextVisualComponent &text, const float size,
                            const std::uint16_t weight, const PhantomCore::Color color,
                            const PhantomCore::TextAlignment alignment = PhantomCore::TextAlignment::Leading,
                            const bool italic = true)
    {
        auto face = fonts.Number(weight, italic);
        text.SetFont(std::move(face.font));
        text.SetFontSize(size);
        text.SetFontWeight(face.weight);
        text.SetTextColor(color);
        text.SetHorizontalAlignment(alignment);
    }
    // Replaces caption text and re-selects the face, because the new string may need CJK glyphs.
    inline void SetCaption(const UiFonts &fonts, PhantomCore::Visual2DNode &node, std::wstring value)
    {
        auto &text = RequireComponent<PhantomCore::TextVisualComponent>(node);
        text.SetFont(fonts.Text(value));
        text.SetText(std::move(value));
    }
    // Notices are broken to a width by the engine's line breaking.
    using PhantomCore::WrapText;

    [[nodiscard]] inline PhantomCore::Visual2DNode &CreateCaption(const UiFonts &fonts, PhantomCore::Visual2DNode &parent,
                                                                  const PhantomCore::Rect topLeftBounds,
                                                                  const float size, const std::uint16_t weight,
                                                                  const PhantomCore::Color color, std::string name)
    {
        auto &label = PhantomCore::CreateLabel(parent, TopLeft(topLeftBounds, parent.NodeSize().height), L"",
                                               std::move(name));
        StyleCaption(fonts, RequireComponent<PhantomCore::TextVisualComponent>(label), size, weight, color);
        return label;
    }
    // A field caption: 13px semibold ink above its control.
    [[nodiscard]] inline PhantomCore::Visual2DNode &CreateFieldLabel(const UiFonts &fonts,
                                                                     PhantomCore::Visual2DNode &parent,
                                                                     const float top, std::string name)
    {
        return CreateCaption(fonts, parent, {ContentLeft, top, FieldWidth, LabelHeight}, 13, 600, LabelColor,
                             std::move(name));
    }
    // A clickable field (path or number box): text from the left edge, clipped to the box.
    inline void StyleFieldButton(const UiFonts &fonts, PhantomCore::Visual2DNode &node, const bool number)
    {
        SetFieldColors(node);
        auto &text = RequireComponent<PhantomCore::TextVisualComponent>(node);
        if (number)
            StyleNumber(fonts, text, 15, 700, HeadingColor, PhantomCore::TextAlignment::Leading, false);
        else
            StyleCaption(fonts, text, 14, 600, HeadingColor);
        const auto size = node.NodeSize();
        text.SetContentBounds({12, 0, size.width - 24, size.height});
        node.SetClipRect({0, 0, size.width, size.height});
    }
    // The 2px line under an input box of bounds (the parent's coordinates); a sibling drawn just above the box.
    inline void AddFieldLine(PhantomCore::Visual2DNode &parent, const PhantomCore::Rect bounds, const int boxZIndex,
                             const std::string &name)
    {
        auto &line = PhantomCore::CreateSprite(parent, {bounds.x, bounds.y, bounds.width, 2}, {}, name);
        SetPanelColor(line, FieldLineColor);
        line.SetZIndex(boxZIndex + 1);
    }
    inline void AddFieldLine(PhantomCore::Visual2DNode &parent, const PhantomCore::Visual2DNode &field,
                             const std::string &name)
    {
        AddFieldLine(parent, field.Bounds(), field.ZIndex(), name);
    }
    // A number box of the drawer: the theme's number text in the field colours (white while typing), boxWidth wide,
    // with its unit after it in the caption colour.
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

    // A row of segmented tabs (frame limit): FormTabs' text on white fields with a field-line border, the chosen tab
    // filled with the brand colour. The tabs share the field width equally, SegmentGap apart (the gap is given where
    // the row is made, ui_kit::Tabs).
    constexpr float SegmentGap = 4, SegmentBorder = 1;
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
    // Gives the row its labels, equally wide. The engine builds the tab nodes again on every SetTabs, so only new
    // labels set them: a refresh after a click keeps the clicked node and its hover.
    inline void ShowSegmentTabs(PhantomCore::TabGroupComponent &group, std::vector<std::wstring> labels)
    {
        const bool same = std::ranges::equal(group.Tabs(), labels, {}, &PhantomCore::Tab::label);
        if (same)
            return;
        const auto count = static_cast<float>(labels.size());
        const float width = count > 0 ? (FieldWidth - SegmentGap * (count - 1)) / count : 0;
        std::vector<PhantomCore::Tab> tabs;
        tabs.reserve(labels.size());
        for (auto &label : labels)
            tabs.push_back({std::move(label), width});
        group.SetTabs(std::move(tabs));
    }

    // Drop-down boxes are white fields; their value and list style come from UiTheme::FormDropdown.
    inline void ConfigureCombo(PhantomCore::Visual2DNode &node)
    {
        SetFieldColors(node);
    }

    inline std::wstring WideText(const std::string &value)
    {
        if (value.empty())
            return {};
        const int length =
            MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
        std::wstring result(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), length);
        return result;
    }

    inline std::wstring OutputName(PhantomCore::AudioOutputBackend output, const OptionTextSet &text)
    {
        switch (output)
        {
        case PhantomCore::AudioOutputBackend::Automatic:
            return std::wstring(text.automatic);
        case PhantomCore::AudioOutputBackend::Wasapi:
            return std::wstring(text.outputWasapi);
        case PhantomCore::AudioOutputBackend::Asio:
            return std::wstring(text.outputAsio);
        default:
            return std::wstring(text.noSound);
        }
    }

    // One key of a whole-number draft (offset, screen position): digits, a leading minus, Backspace and
    // Delete. The first key after the field was clicked replaces the shown value.
    inline void EditNumberDraft(std::wstring &draft, bool &replace, const std::uint16_t key)
    {
        if (key == VK_BACK)
        {
            if (replace)
                draft.clear();
            else if (!draft.empty())
                draft.pop_back();
            replace = false;
            return;
        }
        if (key == VK_DELETE)
        {
            draft.clear();
            replace = false;
            return;
        }
        wchar_t character = 0;
        if (key >= '0' && key <= '9')
            character = static_cast<wchar_t>(key);
        else if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9)
            character = static_cast<wchar_t>('0' + key - VK_NUMPAD0);
        else if (key == VK_OEM_MINUS || key == VK_SUBTRACT)
            character = L'-';
        if (!character)
            return;
        if (replace)
        {
            draft.clear();
            replace = false;
        }
        if (draft.size() < 11 && (character != L'-' || draft.empty()))
            draft += character;
    }

    constexpr std::array Outputs{PhantomCore::AudioOutputBackend::Automatic, PhantomCore::AudioOutputBackend::Wasapi,
                                 PhantomCore::AudioOutputBackend::Asio};
} // namespace options_ui
