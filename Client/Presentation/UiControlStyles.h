#pragma once
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include <cstdint>

// The one place the Client fills the engine controls' styles from the skin colours and UiFonts, so every screen's
// control of a kind looks and behaves the same. Text fields now; other controls join here.
namespace ui_control_styles
{
    // How a field's text sits in it. The box around the field is the panel's own drawing.
    struct FieldText
    {
        float fontSize{};
        // A text field's weight; a number field uses its number face's own weight.
        std::uint16_t weight{400};
        PhantomCore::Color ink{};
        // Room between the field's edges and its text.
        float padding{};
    };

    // A text field takes Nunito or Noto Sans KR by its text, as every label does. fonts: the game's, which outlive
    // every Canvas (the style's font choice borrows them).
    [[nodiscard]] PhantomCore::TextFieldStyle TextField(const UiFonts &fonts, const FieldText &text);
    // A number field draws the Barlow number face.
    [[nodiscard]] PhantomCore::TextFieldStyle NumberField(const UiFonts &fonts, const FieldText &text);
    // What every number field takes: digits, '.' and '-', up to a 64-bit seed's length and a little more.
    [[nodiscard]] PhantomCore::TextFieldRules NumberFieldRules();
} // namespace ui_control_styles
