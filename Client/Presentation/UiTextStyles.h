#pragma once
#include "PhantomCore.h"
#include "Presentation/NodeParts.h"
#include "Presentation/UiFonts.h"
#include <cstdint>
#include <string>
#include <utility>

// The two faces the screens write with. The helpers that set a face take the fonts their view borrowed from the game
// client.
namespace ui_text
{
    // Caption text: Nunito, or Noto Sans KR when the string holds Hangul/Kana/Han.
    inline void StyleText(const UiFonts &fonts, PhantomCore::TextVisualComponent &text, const float size,
                          const std::uint16_t weight, const PhantomCore::Color color,
                          const PhantomCore::TextAlignment alignment = PhantomCore::TextAlignment::Leading)
    {
        text.SetFont(fonts.Text(text.Text()));
        text.SetFontSize(size);
        text.SetFontWeight(weight);
        text.SetTextColor(color);
        text.SetHorizontalAlignment(alignment);
    }

    // Number text: Barlow Semi Condensed, italic unless stated.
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
} // namespace ui_text
