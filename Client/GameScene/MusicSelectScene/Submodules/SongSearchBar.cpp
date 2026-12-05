#include "SongSearchBar.h"
#include "SongSelectLayout.h"
#include "Presentation/UiControlStyles.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"
#include <utility>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;

    // The magnifier's room on the left and the count's on the right of the plate.
    constexpr float TextLeft = 36.0F, CountRoom = 84.0F;
    constexpr float SearchFontSize = 14.0F;
    constexpr std::uint16_t SearchWeight = 600;

    Visual2DNode &CreateField(Visual2DNode &browser, const SongSelectUi &ui)
    {
        auto &search = CreateButton(browser, TopLeft(layout::SearchField, browser.NodeSize().height), L"", "SearchField");
        ApplySkinPart(search, ui.visuals, ui.skin, "SearchField", {1.0F, 1.0F, 1.0F, 0.74F});
        // A magnifier leads the field; the song count sits at its right end.
        auto &magnifier = CreateSprite(search, {12.0F, (layout::SearchField.height - 16.0F) * 0.5F, 16.0F, 16.0F},
                                       ui.visuals.RegisterImage(Common(ui.skin, L"Icons.search")), "SearchIcon");
        RequireComponent<SpriteVisualComponent>(magnifier).SetTint(theme::Caption);
        return search;
    }

    Visual2DNode &CreateInput(Visual2DNode &field, const SongSelectUi &ui, const std::wstring &text)
    {
        const Rect bounds{TextLeft, 0.0F, layout::SearchField.width - TextLeft - CountRoom, layout::SearchField.height};
        auto &input = CreateTextField(field, bounds, ui_control_styles::TextField(ui.fonts, {SearchFontSize, SearchWeight, theme::Ink}),
                                      {}, "SearchInput");
        RequireComponent<TextFieldComponent>(input).SetText(text);
        return input;
    }
} // namespace

SongSearchBar::SongSearchBar(Visual2DNode &browser, const SongSelectUi &ui, const std::wstring &text)
    : ui_(ui), field_(CreateField(browser, ui)),
      countLabel_(CreateNumber(ui.fonts, field_,
                               {layout::SearchField.width - 88.0F, 0.0F, 80.0F, layout::SearchField.height}, L"",
                               12.0F, 500, theme::Caption, "SearchCount", TextAlignment::Trailing, false)),
      input_(CreateInput(field_, ui, text)), reported_(text)
{
}

bool SongSearchBar::IsClick(const Action &action) const noexcept
{
    return action.Type() == ActionType::Clicked && action.source == field_.Id();
}

bool SongSearchBar::IsInput(const Action &action) const noexcept
{
    return action.source == input_.Id();
}

TextFieldComponent &SongSearchBar::Input()
{
    return RequireComponent<TextFieldComponent>(input_);
}

const TextFieldComponent &SongSearchBar::Input() const
{
    return *input_.GetComponent<TextFieldComponent>();
}

std::optional<std::wstring> SongSearchBar::TakeText()
{
    const std::wstring_view text = Input().Text();
    if (text == reported_)
        return std::nullopt;
    reported_ = text;
    return reported_;
}

void SongSearchBar::Show(const std::wstring &text, const std::size_t songs)
{
    const auto words = MusicSelect(ui_.texts);
    auto &input = Input();
    input.SetPlaceholder(std::wstring(words.searchSongs));
    if (!input.HasKeyboardFocus() && input.Text() != text)
    {
        input.SetText(text);
        reported_ = text;
    }
    RequireComponent<TextVisualComponent>(countLabel_)
        .SetText(std::vformat(words.songCountFormat, std::make_wformat_args(songs)));
}
