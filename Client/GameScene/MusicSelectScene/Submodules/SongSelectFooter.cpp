#include "SongSelectFooter.h"
#include "Presentation/SkinVisualComponent.h"
#include "Mode/PlayGameModeFactory.h"
#include "Presentation/UiKit.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"
#include <algorithm>
#include <utility>
#include <vector>

using namespace PhantomCore;

using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;
    constexpr float BadgeSize = 18.0F, BadgeGap = 8.0F;
    constexpr float GearIconSize = 20.0F;
    constexpr float DisabledOpacity = 0.4F;

    Visual2DNode &CreateBar(Visual2DNode &board, const SongSelectUi &ui)
    {
        auto &bar = CreatePanel(board, {}, "FooterBar");
        ApplySkinPart(bar, *ui.visuals, *ui.skin, "BottomBar", {0.941F, 0.973F, 1.0F, 0.96F});
        return bar;
    }

    // part: the skin part's name.
    Visual2DNode &CreateCell(Visual2DNode &board, const SongSelectUi &ui, const char *name, const char *part)
    {
        auto &button = CreateButton(board, {}, L"", name);
        ApplySkinPart(button, *ui.visuals, *ui.skin, part, {1.0F, 1.0F, 1.0F, 0.0F});
        return button;
    }

    // A cell with a caption; both take the look of the skin's PlayOptions part.
    Visual2DNode &CreateCaptionCell(Visual2DNode &board, const SongSelectUi &ui, const char *name)
    {
        auto &button = CreateCell(board, ui, name, "PlayOptions");
        StyleText(ui.theme->Fonts(), RequireComponent<TextVisualComponent>(button), 15.0F, 800, theme::InkSoft,
                  TextAlignment::Center);
        return button;
    }

    Visual2DNode &CreateModeSelector(Visual2DNode &board, const SongSelectUi &ui)
    {
        std::vector<std::wstring> modes;
        for (const auto &mode : AvailableInputLayouts())
            modes.emplace_back(mode.modeId.begin(), mode.modeId.end());
        auto &selector = ui_kit::Dropdown(ui.theme->ModeDropdown(), board, {}, std::move(modes), "GameModeSelect");
        ApplySkinPart(selector, *ui.visuals, *ui.skin, "ModeSelector", {1.0F, 1.0F, 1.0F, 0.0F});
        return selector;
    }

    // The gear opens the global options; Ctrl+O opens the same panel.
    Visual2DNode &CreateOptionButton(Visual2DNode &board, const SongSelectUi &ui, const ImageHandle gearImage)
    {
        auto &button = CreateCell(board, ui, "OptionSelect", "OptionSelect");
        auto &gear = CreateSprite(button,
                                  {(layout::Gear.width - GearIconSize) * 0.5F,
                                   (layout::Gear.height - GearIconSize) * 0.5F, GearIconSize, GearIconSize},
                                  gearImage, "OptionIcon");
        RequireComponent<SpriteVisualComponent>(gear).SetTint(theme::InkSoft);
        return button;
    }

    Visual2DNode &CreateBackButton(Visual2DNode &board, const SongSelectUi &ui)
    {
        auto &button = CreateButton(board, {}, L"", "Back");
        ApplySkinPart(button, *ui.visuals, *ui.skin, "Back", theme::BrandDeep);
        return button;
    }

    Visual2DNode &CreateGoButton(Visual2DNode &board, const SongSelectUi &ui)
    {
        auto &button = CreateButton(board, {}, L"", "Go");
        // GO keeps full opacity when disabled: the skin supplies its own disabled image.
        VisualStyle style{};
        style.normal = style.hovered = style.pressed = theme::Brand;
        style.disabled = theme::Caption;
        SetSkinBaseStyle(button, style);
        BindSkinImage(button, *ui.visuals, *ui.skin, "MusicSelect", "Go");
        return button;
    }

    Visual2DNode &CreateErrorBubble(Visual2DNode &board, const SongSelectUi &ui)
    {
        auto &bubble = CreatePanel(board, {}, "GoError");
        ApplySkinPart(bubble, *ui.visuals, *ui.skin, "GoError", PureWhite);
        bubble.SetZIndex(20);
        return bubble;
    }

    [[nodiscard]] bool IsClickOn(const Action &action, const Visual2DNode &node) noexcept
    {
        return action.Type() == ActionType::Clicked && action.source == node.Id();
    }
} // namespace

std::optional<SongSelectFooter::PlayControls> SongSelectFooter::CreatePlayControls(Visual2DNode &board,
                                                                                   const SongSelectUi &ui,
                                                                                   const bool wanted)
{
    if (!wanted)
        return std::nullopt;
    auto &selector = CreateModeSelector(board, ui);
    auto &button = CreateCaptionCell(board, ui, "PlayOptions");
    auto &badge = CreatePanel(button, {}, "PlayOptions.Badge");
    ApplyFlatStyle(badge, theme::Sun);
    SetCornerRadius(badge, 2.0F);
    auto &count = CreateNumber(ui.theme->Fonts(), badge, {0.0F, 0.0F, BadgeSize, BadgeSize}, L"", 12.0F, 700,
                               theme::BrandDeep,
                               "Count", TextAlignment::Center, false);
    return PlayControls{selector, button, badge, count, CreateCaptionCell(board, ui, "Difficulty.Open")};
}

SongSelectFooter::SongSelectFooter(Visual2DNode &board, const SongSelectUi &ui, const bool playControls)
    : ui_(ui), gear_(LeaseSkinImage(*ui.visuals, *ui.skin, Common(*ui.skin, L"Icons.settings"))),
      bar_(CreateBar(board, ui)), playControls_(CreatePlayControls(board, ui, playControls)),
      optionButton_(CreateOptionButton(board, ui, gear_.Get())), backButton_(CreateBackButton(board, ui)),
      backLabel_(CreateCaption(ui.theme->Fonts(), *backButton_, {}, std::wstring(MusicSelect(*ui.texts).back), 17.0F,
                               800,
                               PureWhite, "Back.Label", TextAlignment::Center)),
      goButton_(CreateGoButton(board, ui)),
      goLabel_(CreateCaption(ui.theme->Fonts(), *goButton_, {}, std::wstring(MusicSelect(*ui.texts).go), 30.0F, 900,
                             PureWhite, "Go.Label", TextAlignment::Center)),
      error_(CreateErrorBubble(board, ui)),
      errorLabel_(CreateCaption(ui.theme->Fonts(), *error_, {}, L"", 12.0F, 700, theme::Danger, "GoError.Text"))
{
    error_->SetVisible(false);
}

void SongSelectFooter::Layout(const SongSelectFrame &frame)
{
    const float height = layout::CanvasSize.height;
    bar_->SetBounds(TopLeft(frame.footer, height));
    backButton_->SetBounds(TopLeft(frame.back, height));
    // The block's right edge is slanted, so the caption centres on the solid part.
    backLabel_->SetBounds({0.0F, 0.0F, frame.back.width - 16.0F, frame.back.height});
    goButton_->SetBounds(TopLeft(frame.go, height));
    goLabel_->SetBounds({24.0F, 0.0F, frame.go.width - 24.0F, frame.go.height});
    error_->SetBounds(TopLeft({frame.width - layout::GoError.width - 16.0F, frame.go.y - layout::GoError.height - 10.0F,
                              layout::GoError.width, layout::GoError.height},
                             height));
    errorLabel_->SetBounds({14.0F, 0.0F, layout::GoError.width - 24.0F, layout::GoError.height});

    // Mode, Play options, Difficulty and the gear sit side by side in the middle of the band.
    const float cellTop = frame.footer.y + (layout::FooterHeight - layout::Gear.height) * 0.5F;
    const float total = playControls_ ? layout::ModeChip.width + layout::PlayOptions.width +
                                            layout::Difficulty.width + layout::Gear.width
                                      : layout::Gear.width;
    float x = (frame.width - total) * 0.5F;
    if (playControls_)
    {
        playControls_->modeSelector->SetBounds(
            TopLeft({x, cellTop, layout::ModeChip.width, layout::ModeChip.height}, height));
        x += layout::ModeChip.width;
        playControls_->optionsButton->SetBounds(
            TopLeft({x, cellTop, layout::PlayOptions.width, layout::PlayOptions.height}, height));
        x += layout::PlayOptions.width;
        playControls_->difficultyButton->SetBounds(
            TopLeft({x, cellTop, layout::Difficulty.width, layout::Difficulty.height}, height));
        x += layout::Difficulty.width;
        LayoutBadge(*playControls_);
    }
    optionButton_->SetBounds(TopLeft({x, cellTop, layout::Gear.width, layout::Gear.height}, height));
}

void SongSelectFooter::LayoutBadge(const PlayControls &controls)
{
    // The badge follows the centred caption, 8 to its right (popups.css .count-badge).
    const auto size = controls.optionsButton->NodeSize();
    const auto &caption = RequireComponent<TextVisualComponent>(*controls.optionsButton);
    const float captionRight = (size.width + EstimateCaptionWidth(caption.Text(), caption.FontSize())) * 0.5F;
    controls.badge->SetBounds({std::min(captionRight + BadgeGap, size.width - BadgeSize),
                              (size.height - BadgeSize) * 0.5F, BadgeSize, BadgeSize});
    controls.badgeText->SetBounds({0.0F, 0.0F, BadgeSize, BadgeSize});
}

void SongSelectFooter::RefreshTexts()
{
    const auto text = MusicSelect(*ui_.texts);
    const auto &texts = *ui_.texts;
    ui_.tooltip->Set(*backButton_, ui_kit::Hint(L"", std::wstring(texts.Get("Keys.escape"))));
    ui_.tooltip->Set(*goButton_, ui_kit::Hint(L"", std::wstring(texts.Get("Keys.enter"))));
    ui_.tooltip->Set(*optionButton_, ui_kit::Hint(std::wstring(texts.Get("Tooltips.options")),
                                                  std::wstring(texts.Get("Keys.openOptions"))));
    SetCaption(ui_.theme->Fonts(), *backLabel_, std::wstring(text.back));
    SetCaption(ui_.theme->Fonts(), *goLabel_, std::wstring(text.go));
    if (!playControls_)
        return;
    ui_.tooltip->Set(*playControls_->modeSelector, {std::wstring(ui_.texts->Get("Tooltips.gameMode"))});
    SetCaption(ui_.theme->Fonts(), *playControls_->optionsButton, std::wstring(ui_.texts->Get("PlayOptions.title")));
    SetCaption(ui_.theme->Fonts(), *playControls_->difficultyButton, std::wstring(ui_.texts->Get("Difficulty.title")));
    LayoutBadge(*playControls_);
}

void SongSelectFooter::ShowChangedOptions(const std::size_t count)
{
    if (!playControls_)
        return;
    playControls_->badge->SetVisible(count > 0);
    RequireComponent<TextVisualComponent>(*playControls_->badgeText).SetText(std::to_wstring(count));
}

void SongSelectFooter::ShowError(const std::wstring &error)
{
    error_->SetVisible(!error.empty());
    SetCaption(ui_.theme->Fonts(), *errorLabel_, error);
}

void SongSelectFooter::SetGoEnabled(const bool enabled) { goButton_->SetEnabled(enabled); }

void SongSelectFooter::SetDifficultyEnabled(const bool enabled)
{
    if (!playControls_)
        return;
    playControls_->difficultyButton->SetEnabled(enabled);
    RequireComponent<TextVisualComponent>(*playControls_->difficultyButton)
        .SetTextColor(enabled ? theme::InkSoft : ui_colors::Faded(theme::InkSoft, DisabledOpacity));
}

bool SongSelectFooter::IsBack(const Action &action) const noexcept { return IsClickOn(action, *backButton_); }
bool SongSelectFooter::IsGo(const Action &action) const noexcept { return IsClickOn(action, *goButton_); }
bool SongSelectFooter::IsOptions(const Action &action) const noexcept { return IsClickOn(action, *optionButton_); }

bool SongSelectFooter::IsPlayOptions(const Action &action) const noexcept
{
    return playControls_ && IsClickOn(action, *playControls_->optionsButton);
}

bool SongSelectFooter::IsDifficulty(const Action &action) const noexcept
{
    return playControls_ && IsClickOn(action, *playControls_->difficultyButton);
}

std::optional<std::string> SongSelectFooter::ChosenMode(const Action &action) const
{
    const auto selected = action.SelectedIndex();
    const bool fromSelector = playControls_ && action.source == playControls_->modeSelector->Id();
    if (!selected || !fromSelector)
        return std::nullopt;
    const auto modes = AvailableInputLayouts();
    if (*selected >= modes.size())
        return std::nullopt;
    return std::string(modes[*selected].modeId);
}
