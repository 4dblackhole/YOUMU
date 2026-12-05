#include "Presentation/UiControlStyles.h"
#include "Presentation/UiColors.h"

using namespace PhantomCore;

namespace
{
    namespace theme = ui_colors::theme;

    // The selection is a light cobalt wash under the ink.
    constexpr float SelectionAlpha = .28F;
    constexpr std::uint16_t NumberWeight = 500;
    constexpr std::u32string_view NumberCharacters = U"0123456789.-";
    constexpr std::size_t NumberLength = 24;

    [[nodiscard]] TextFieldStyle FieldCommon(const ui_control_styles::FieldText &text)
    {
        TextFieldStyle style;
        style.fontSize = text.fontSize;
        style.textColor = text.ink;
        style.placeholderColor = theme::Caption;
        style.caretColor = text.ink;
        style.selectionColor = {theme::Brand.red, theme::Brand.green, theme::Brand.blue, SelectionAlpha};
        style.compositionUnderlineColor = text.ink;
        const Color clear{0, 0, 0, 0};
        style.frame = {clear, clear, clear, clear};
        style.focusedColor = clear;
        style.cornerRadius = 0;
        style.horizontalPadding = text.padding;
        return style;
    }
} // namespace

TextFieldStyle ui_control_styles::TextField(const UiFonts &fonts, const FieldText &text)
{
    TextFieldStyle style = FieldCommon(text);
    style.fontWeight = text.weight;
    style.font = fonts.Latin();
    style.fontChoice = [&fonts](const std::wstring_view value) { return fonts.Text(value); };
    return style;
}

TextFieldStyle ui_control_styles::NumberField(const UiFonts &fonts, const FieldText &text)
{
    TextFieldStyle style = FieldCommon(text);
    const auto face = fonts.Number(NumberWeight, false);
    style.font = face.font;
    style.fontWeight = face.weight;
    return style;
}

TextFieldRules ui_control_styles::NumberFieldRules()
{
    TextFieldRules rules;
    rules.maxLength = NumberLength;
    rules.allowedCharacters = std::u32string(NumberCharacters);
    return rules;
}
