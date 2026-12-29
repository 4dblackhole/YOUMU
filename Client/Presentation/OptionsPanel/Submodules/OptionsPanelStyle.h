#pragma once
#include "PhantomCore.h"
#include "Presentation/NodeParts.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiKit.h"
#include "Presentation/UiFonts.h"
#include "Presentation/UiFormLooks.h"
#include "Texts/Options/OptionTexts.h"
#include "Utf8/Utf8.h"
#include <Windows.h>
#include <algorithm>
#include <array>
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
    // The screen behind the open drawer: half as bright, and moved right by this share of the drawer's width.
    constexpr PhantomCore::Color ScreenDim{0.0F, 0.0F, 0.0F, 0.5F};
    constexpr float ScreenShiftShare = 0.05F;
    // The field colours, number boxes and segmented tabs are the light panels' shared form looks.
    using ui_form::FieldColor, ui_form::FieldHoverColor, ui_form::FieldPressedColor, ui_form::FieldDisabledColor;
    using ui_form::FieldLineColor, ui_form::NumberBoxLook, ui_form::SegmentedTabsLook, ui_form::SegmentBorder;
    constexpr auto RailIdleColor = ui_colors::Rgb(0xFFFFFF, .62F);
    constexpr auto WarningColor = ui_colors::Rgb(0x6E4700);
    constexpr auto ModalColor = ui_colors::Rgb(0xF0F8FF, .98F);
    constexpr auto HeadingColor = ui_colors::theme::Ink, LabelColor = ui_colors::theme::Ink;

    [[nodiscard]] constexpr PhantomCore::Rect TopLeft(const PhantomCore::Rect bounds, const float parentHeight) noexcept
    {
        return {bounds.x, parentHeight - bounds.y - bounds.height, bounds.width, bounds.height};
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
        ui_node::Require<PhantomCore::SpriteVisualComponent>(node).SetStyle(style);
    }
    inline void SetPanelColor(PhantomCore::Visual2DNode &node, const PhantomCore::Color color)
    {
        SetColors(node, color, color, color, color);
    }
    // Recolours a white skin icon and keeps its image; an icon the skin lacks stays transparent
    // instead of becoming a square.
    inline void TintIcon(PhantomCore::Visual2DNode &icon, const PhantomCore::Color colour)
    {
        auto &sprite = ui_node::Require<PhantomCore::SpriteVisualComponent>(icon);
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
        auto &text = ui_node::Require<PhantomCore::TextVisualComponent>(node);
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
        StyleCaption(fonts, ui_node::Require<PhantomCore::TextVisualComponent>(label), size, weight, color);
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
        auto &text = ui_node::Require<PhantomCore::TextVisualComponent>(node);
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
        static_cast<void>(ui_form::AddFieldLine(parent, bounds, boxZIndex, name));
    }
    inline void AddFieldLine(PhantomCore::Visual2DNode &parent, const PhantomCore::Visual2DNode &field,
                             const std::string &name)
    {
        AddFieldLine(parent, field.Bounds(), field.ZIndex(), name);
    }

    // A 1px line around a button, inside its edges; the button keeps its size.
    inline void AddOutline(PhantomCore::Visual2DNode &button)
    {
        constexpr float Line = 1;
        const auto size = button.NodeSize();
        const std::array<PhantomCore::Rect, 4> lines{{{0, 0, size.width, Line}, {0, size.height - Line, size.width, Line},
                                                      {0, 0, Line, size.height}, {size.width - Line, 0, Line, size.height}}};
        for (const auto &line : lines)
            SetPanelColor(PhantomCore::CreateSprite(button, line, {}, "Outline"), FieldLineColor);
    }

    // A row of segmented tabs (frame limit, SegmentedTabsLook) shares the field width equally, SegmentGap apart.
    constexpr float SegmentGap = 4;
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
        return utf8::ToWideLossy(value);
    }

    // The caption of each AudioOutputBackend, in the enum's order.
    inline std::wstring OutputName(PhantomCore::AudioOutputBackend output, const OptionTextSet &text)
    {
        using PhantomCore::AudioOutputBackend;
        // Offline is never the game's output; it reads as no sound.
        const std::array names{std::pair{AudioOutputBackend::Automatic, text.automatic},
                               std::pair{AudioOutputBackend::Wasapi, text.outputWasapi},
                               std::pair{AudioOutputBackend::Asio, text.outputAsio},
                               std::pair{AudioOutputBackend::WasapiExclusive, text.outputWasapiExclusive}};
        const auto found = std::ranges::find(names, output, &std::pair<AudioOutputBackend, std::wstring_view>::first);
        return std::wstring(found != names.end() ? found->second : text.noSound);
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

} // namespace options_ui
