#include "Presentation/UiTheme.h"
#include "Presentation/UiColors.h"

using namespace PhantomCore;

namespace
{
    namespace theme = ui_colors::theme;

    // How a field's text sits in it. The box around the field is the panel's own drawing.
    struct FieldText
    {
        float size{};
        // A text field's weight; a number field uses its number face's own weight.
        std::uint16_t weight{400};
        // Room between the field's edges and its text.
        float padding{};
    };

    constexpr FieldText SearchText{14, 600, 0};
    constexpr FieldText FormText{14, 400, 12};
    constexpr FieldText FormNumber{15, 400, 12};
    constexpr FieldText EditorText{15, 600, 0};

    // The selection is a light cobalt wash under the ink.
    constexpr float SelectionAlpha = .28F;
    constexpr std::uint16_t NumberWeight = 500;
    constexpr std::u32string_view NumberCharacters = U"0123456789.-";
    constexpr std::size_t NumberLength = 24;

    // Every scrolling list: a flat cobalt bar over a faint rail, half the grab strip wide, no arrows or rounded
    // ends. It darkens under the pointer and turns solid while held.
    constexpr Color Cobalt{0.122F, 0.298F, 0.6F, 1.0F};
    constexpr float RailAlpha = .07F, ThumbAlpha = .42F, ThumbHoveredAlpha = .62F;
    constexpr float VerticalGrab = 12, HorizontalGrab = 8, MinimumThumb = 32;

    // Drop-downs: 34-unit rows, eight and a half in view, a white list with a cobalt edge line toward the box, the
    // chosen item bold cobalt with a check, the pointed one a light cobalt wash with a bar at its left.
    struct DropdownValue
    {
        float size{};
        std::uint16_t weight{};
        Color color{};
    };
    constexpr DropdownValue FormValue{14, 600, theme::Ink};
    constexpr DropdownValue CompactValue{13, 600, theme::Ink};
    constexpr DropdownValue ModeValue{16, 900, theme::BrandText};
    constexpr float ListTextSize = 14;
    constexpr std::uint16_t ListWeight = 600, ChosenWeight = 800;
    // The empty list's one row; a muted box value keeps the engine's colour (DropdownStyle::mutedValue).
    constexpr Color EmptyRow{0.294F, 0.380F, 0.518F, 1.0F};
    constexpr float ActiveAlpha = .09F;

    [[nodiscard]] constexpr Color Faded(const Color colour, const float alpha) noexcept
    {
        return {colour.red, colour.green, colour.blue, alpha};
    }

    [[nodiscard]] TextFieldStyle FieldCommon(const FieldText &text)
    {
        TextFieldStyle style;
        style.text.size = text.size;
        style.text.color = theme::Ink;
        style.placeholderColor = theme::Caption;
        style.caretColor = theme::Ink;
        style.selectionColor = Faded(theme::Brand, SelectionAlpha);
        style.compositionUnderlineColor = theme::Ink;
        style.frame = StateColors::Solid({0, 0, 0, 0});
        style.cornerRadius = 0;
        style.horizontalPadding = text.padding;
        return style;
    }

    // A text field takes Nunito or Noto Sans KR by its text, as every label does.
    [[nodiscard]] TextFieldStyle MakeTextField(const UiFonts &fonts, const FieldText &text)
    {
        TextFieldStyle style = FieldCommon(text);
        style.text.weight = text.weight;
        style.text.fonts = fonts.TextSet();
        return style;
    }

    [[nodiscard]] TextFieldStyle MakeNumberField(const UiFonts &fonts, const FieldText &text)
    {
        TextFieldStyle style = FieldCommon(text);
        const auto face = fonts.Number(NumberWeight, false);
        style.text.fonts = {face.font, {}};
        style.text.weight = face.weight;
        return style;
    }

    [[nodiscard]] TextFieldRules MakeNumberRules()
    {
        TextFieldRules rules;
        rules.maxLength = NumberLength;
        rules.allowedCharacters = std::u32string(NumberCharacters);
        return rules;
    }

    [[nodiscard]] UiTheme::ScrollbarLook MakeScrollbar(const float grab)
    {
        UiTheme::ScrollbarLook look;
        look.style.rail = Faded(Cobalt, RailAlpha);
        look.style.thumb = StateColors::Solid(Faded(Cobalt, ThumbAlpha));
        look.style.thumb.hovered = Faded(Cobalt, ThumbHoveredAlpha);
        look.style.thumb.pressed = Cobalt;
        look.style.barRatio = 0.5F;
        look.style.minimumThumbLength = MinimumThumb;
        look.thickness = grab;
        return look;
    }
    [[nodiscard]] ControlTextStyle Text(const UiFonts &fonts, const float size, const std::uint16_t weight,
                                        const Color color)
    {
        return {fonts.TextSet(), size, weight, color};
    }

    [[nodiscard]] DropdownStyle MakeDropdown(const UiFonts &fonts, const DropdownValue &value,
                                             const UiTheme::ScrollbarLook &scrollbar)
    {
        DropdownStyle style;
        style.value = Text(fonts, value.size, value.weight, value.color);
        style.arrow = theme::Caption;
        style.openArrow = theme::Brand;
        PopupListStyle &list = style.list;
        list.panel = ui_colors::White;
        list.edge = theme::Brand;
        list.item = Text(fonts, ListTextSize, ListWeight, theme::Ink);
        list.chosenItem = Text(fonts, ListTextSize, ChosenWeight, theme::Brand);
        list.activeFill = Faded(Cobalt, ActiveAlpha);
        list.activeBar = theme::Brand;
        list.check = theme::Brand;
        list.empty = Text(fonts, ListTextSize, ListWeight, EmptyRow);
        list.scrollbar = scrollbar.style;
        list.scrollbarThickness = scrollbar.thickness;
        return style;
    }
} // namespace

UiTheme::UiTheme(const UiFonts &fonts)
    : fonts_(fonts), searchField_(MakeTextField(fonts, SearchText)),
      formField_{MakeTextField(fonts, FormText), MakeNumberField(fonts, FormNumber)},
      editorField_{MakeTextField(fonts, EditorText), MakeNumberField(fonts, EditorText)}, numberRules_(MakeNumberRules()),
      verticalScrollbar_(MakeScrollbar(VerticalGrab)), horizontalScrollbar_(MakeScrollbar(HorizontalGrab)),
      formDropdown_(MakeDropdown(fonts, FormValue, verticalScrollbar_)),
      compactDropdown_(MakeDropdown(fonts, CompactValue, verticalScrollbar_)),
      modeDropdown_(MakeDropdown(fonts, ModeValue, verticalScrollbar_))
{
}

const TextFieldStyle &UiTheme::FormField(const bool number) const noexcept
{
    return number ? formField_.number : formField_.text;
}

const TextFieldStyle &UiTheme::EditorField(const bool number) const noexcept
{
    return number ? editorField_.number : editorField_.text;
}

const UiTheme::ScrollbarLook &UiTheme::Scrollbar(const ScrollAxis axis) const noexcept
{
    return axis == ScrollAxis::Horizontal ? horizontalScrollbar_ : verticalScrollbar_;
}
