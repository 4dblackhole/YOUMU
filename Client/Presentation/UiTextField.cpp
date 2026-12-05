#include "Presentation/UiTextField.h"
#include "Presentation/UiColors.h"
#include <utility>

using namespace PhantomCore;

namespace
{
    namespace theme = ui_colors::theme;

    // The selection is a light cobalt wash under the ink.
    constexpr float SelectionAlpha = .28F;
    constexpr std::uint16_t NumberWeight = 500;

    [[nodiscard]] TextFieldStyle Common(const float fontSize, const Color ink)
    {
        TextFieldStyle style;
        style.fontSize = fontSize;
        style.textColor = ink;
        style.placeholderColor = theme::Caption;
        style.caretColor = ink;
        style.selectionColor = {theme::Brand.red, theme::Brand.green, theme::Brand.blue, SelectionAlpha};
        style.compositionUnderlineColor = ink;
        const Color clear{0, 0, 0, 0};
        style.frame = {clear, clear, clear, clear};
        style.focusedColor = clear;
        style.cornerRadius = 0;
        style.horizontalPadding = 0;
        return style;
    }
} // namespace

TextFieldStyle ui_text_field::Text(const UiFonts &fonts, const float fontSize, const std::uint16_t weight,
                                   const Color ink)
{
    TextFieldStyle style = Common(fontSize, ink);
    style.fontWeight = weight;
    style.font = fonts.Latin();
    style.fontChoice = [&fonts](const std::wstring_view text) { return fonts.Text(text); };
    return style;
}

TextFieldStyle ui_text_field::Number(const UiFonts &fonts, const float fontSize, const Color ink)
{
    TextFieldStyle style = Common(fontSize, ink);
    const auto face = fonts.Number(NumberWeight, false);
    style.font = face.font;
    style.fontWeight = face.weight;
    return style;
}

TextFieldRules ui_text_field::NumberRules(std::u32string allowed, const std::size_t maxLength)
{
    TextFieldRules rules;
    rules.maxLength = maxLength;
    rules.allowedCharacters = U"0123456789" + std::move(allowed);
    return rules;
}
