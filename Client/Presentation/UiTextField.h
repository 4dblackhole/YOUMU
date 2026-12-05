#pragma once
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include <cstddef>
#include <cstdint>
#include <string>

// Styles of the engine text fields: a text field takes Nunito or Noto Sans KR by its text (as every label does), a
// number field the Barlow number face. The field draws no frame of its own; the panel around it draws the box.
namespace ui_text_field
{
    // fonts: the game's, which outlive every Canvas (the style's font choice borrows them).
    [[nodiscard]] PhantomCore::TextFieldStyle Text(const UiFonts &fonts, float fontSize, std::uint16_t weight,
                                                   PhantomCore::Color ink);
    [[nodiscard]] PhantomCore::TextFieldStyle Number(const UiFonts &fonts, float fontSize, PhantomCore::Color ink);
    // A number field holds only allowed (digits and what the caller adds, such as '.' or '-').
    [[nodiscard]] PhantomCore::TextFieldRules NumberRules(std::u32string allowed, std::size_t maxLength);
} // namespace ui_text_field
