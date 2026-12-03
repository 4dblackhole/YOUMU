#include "SongSearchBar.h"
#include "SongSelectLayout.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;

    std::uint32_t NativeColor(Color color)
    {
        const auto byte = [](float value) { return static_cast<std::uint32_t>(std::round(std::clamp(value, 0.0F, 1.0F) * 255)); };
        return (byte(color.red) << 16) | (byte(color.green) << 8) | byte(color.blue);
    }

    Visual2DNode &CreateField(Visual2DNode &browser, const SongSelectUi &ui)
    {
        auto &search = CreateButton(browser, TopLeft(layout::SearchField, browser.NodeSize().height),
                                    std::wstring(MusicSelect(ui.texts).searchSongs), "SearchField");
        ApplySkinPart(search, ui.visuals, ui.skin, "SearchField", {1.0F, 1.0F, 1.0F, 0.74F});
        auto &text = RequireComponent<TextVisualComponent>(search);
        StyleText(ui.fonts, text, 14.0F, 600, theme::Ink);
        // A magnifier leads the field; the song count sits at its right end.
        auto &magnifier = CreateSprite(search, {12.0F, (layout::SearchField.height - 16.0F) * 0.5F, 16.0F, 16.0F},
                                       ui.visuals.RegisterImage(Common(ui.skin, L"Icons.search")), "SearchIcon");
        RequireComponent<SpriteVisualComponent>(magnifier).SetTint(theme::Caption);
        text.SetContentBounds({36.0F, 0.0F, layout::SearchField.width - 36.0F - 84.0F, layout::SearchField.height});
        return search;
    }
} // namespace

SongSearchBar::SongSearchBar(Visual2DNode &browser, const SongSelectUi &ui, IWindowControl *window,
                             const std::wstring &text)
    : ui_(ui), field_(CreateField(browser, ui)),
      countLabel_(CreateNumber(ui.fonts, field_,
                               {layout::SearchField.width - 88.0F, 0.0F, 80.0F, layout::SearchField.height}, L"",
                               12.0F, 500, theme::Caption, "SearchCount", TextAlignment::Trailing, false))
{
    if (window == nullptr)
        return;
    input_ = window->CreateTextInput();
    if (!input_)
        throw std::runtime_error("Failed to create song search input."); // style-allow(throw): Windows refused a text box; song select cannot start.
    input_->SetText(text);
}

bool SongSearchBar::IsClick(const Action &action) const noexcept
{
    return action.Type() == ActionType::Clicked && action.source == field_.Id();
}

void SongSearchBar::Focus(const bool selectAll)
{
    focused_ = true;
    if (input_)
        input_->Focus(selectAll);
}

void SongSearchBar::Blur()
{
    focused_ = false;
    if (input_)
        input_->Blur();
}

std::optional<std::wstring> SongSearchBar::TakeText()
{
    if (!input_)
        return std::nullopt;
    auto text = input_->TakeText();
    focused_ = input_->HasFocus();
    return text;
}

bool SongSearchBar::LeaveRequested(const InputState &input)
{
    if (!input_)
        return input.WasKeyPressed(VK_RETURN) || input.WasKeyPressed(VK_ESCAPE);
    const bool submit = input_->TakeSubmit();
    const bool cancel = input_->TakeCancel();
    return submit || cancel;
}

void SongSearchBar::SetAvailable(const bool available)
{
    if (!input_)
        return;
    input_->SetVisible(available);
    if (!available)
        focused_ = false;
}

void SongSearchBar::Show(const std::wstring &text, const std::size_t songs)
{
    const auto words = MusicSelect(ui_.texts);
    std::wstring display = text.empty() ? std::wstring(words.searchSongs) : text;
    if (input_)
    {
        display.clear();
        input_->SetPlaceholder(words.searchSongs);
        if (!input_->HasFocus())
            input_->SetText(text);
    }
    RequireComponent<TextVisualComponent>(field_).SetText(std::move(display));
    RequireComponent<TextVisualComponent>(countLabel_)
        .SetText(std::vformat(words.songCountFormat, std::make_wformat_args(songs)));
}

void SongSearchBar::RefreshTexts()
{
    RequireComponent<TextVisualComponent>(field_).SetFont(ui_.fonts.Text(MusicSelect(ui_.texts).searchSongs));
}

void SongSearchBar::LayoutInput(const Visual2DCanvas &canvas, const std::uint32_t windowHeight)
{
    if (!input_ || windowHeight == 0)
        return;
    const auto field = field_.BoundsInCanvas();
    const auto &text = RequireComponent<TextVisualComponent>(field_);
    const auto content = text.ContentBounds();
    const auto logical = canvas.LogicalSize();
    const float scale = static_cast<float>(windowHeight) / logical.height;
    // The board is scaled down on screens narrower than 16:9; the native edit follows it.
    const float boardScale = CalculateFrame(logical.width).scale;
    const auto fontHeight =
        static_cast<std::uint32_t>(std::max(1.0F, std::round(text.FontSize() * scale * boardScale)));
    const float editHeight = std::min(field.height * scale, static_cast<float>(fontHeight) + 4.0F);
    // Canvas is centered/Y-up; native control bounds are top-left physical pixels.
    const float x = (field.x + content.x * boardScale + logical.width / 2.0F) * scale;
    const float y = (logical.height / 2.0F - field.y - field.height / 2.0F) * scale - editHeight / 2.0F;
    input_->SetBounds({static_cast<std::int32_t>(std::round(x)), static_cast<std::int32_t>(std::round(y)),
                       static_cast<std::uint32_t>(std::max(1.0F, std::round(content.width * scale * boardScale))),
                       static_cast<std::uint32_t>(std::max(1.0F, std::round(editHeight)))});
    const auto &font = text.Font();
    input_->SetFont(font.source == TextFontSource::System ? std::wstring_view(font.value) : L"Segoe UI", fontHeight);
    input_->SetColors(NativeColor(text.TextColor()), NativeColor(PureWhite));
}
