#pragma once
#include "OptionsPanelStyle.h"

// What the two sides of the window that mixes skins (SkinMixDialog) draw alike.
namespace skin_mix_ui
{
    constexpr float NameSize = 14, RowPadding = 12;
    constexpr std::uint16_t ChosenWeight = 800, FollowWeight = 500, NameWeight = 700;

    constexpr auto ListColor = ui_colors::Rgb(0xFFFFFF, .8F), RowHover = ui_colors::Rgb(0xE9F1FD);
    constexpr auto RowChosen = ui_colors::Rgb(0xDCE9FB), Transparent = ui_colors::Rgb(0xFFFFFF, 0);
    // A skin's name: strong where the place has one of its own, faint where it follows.
    constexpr auto FollowColor = ui_colors::Rgb(0x8093B0), ChosenColor = ui_colors::theme::BrandText;

    // Shortens the text to the label's width.
    inline void ShowCut(const UiFonts &fonts, PhantomCore::Visual2DNode &label, const std::wstring_view text)
    {
        options_ui::SetCaption(fonts, label, PhantomCore::ShortenText(text, NameSize, label.NodeSize().width));
    }
    // A box of this size halfway up a row.
    [[nodiscard]] constexpr PhantomCore::Rect Middle(const float left, const float width, const float height,
                                                     const float rowHeight) noexcept
    {
        return {left, (rowHeight - height) / 2, width, height};
    }
} // namespace skin_mix_ui
