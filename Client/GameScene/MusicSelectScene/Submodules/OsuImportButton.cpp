#include "OsuImportButton.h"
#include "Presentation/SkinVisualComponent.h"
#include "SongSelectLayout.h"
#include "Texts/GameScene/MusicSelectScene/MusicSelectTexts.h"

using namespace PhantomCore;

using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;
    constexpr float Width = layout::RecordWidth - 24.0F, Height = 64.0F, Top = 100.0F;
    constexpr float TextLeft = 62.0F, TextWidth = Width - 72.0F, IconSize = 26.0F;

    Visual2DNode &CreateImportButton(Visual2DNode &board, const ImageHandle folderImage)
    {
        auto &button = CreateButton(board, TopLeft({layout::Margin, Top, Width, Height}, layout::CanvasSize.height),
                                    L"", "SongAddition.ImportOsu");
        ApplyButtonStyle(button, theme::Brand, theme::BrandDeep, PureWhite);
        SetCornerRadius(button, 6);
        auto &accent = CreatePanel(button, {0, 0, 5, Height}, "Accent");
        ApplyFlatStyle(accent, theme::Sun);
        auto &icon = CreateSprite(button, {20, (Height - IconSize) * 0.5F, IconSize, IconSize},
                                  folderImage, "Icon");
        RequireComponent<SpriteVisualComponent>(icon).SetTint(PureWhite);
        return button;
    }
} // namespace

OsuImportButton::OsuImportButton(Visual2DNode &board, const SongSelectUi &ui)
    : ui_(ui), icon_(LeaseSkinImage(*ui.visuals, *ui.skin, Common(*ui.skin, L"Icons.folder"))),
      button_(CreateImportButton(board, icon_.Get())),
      label_(CreateCaption(ui.theme->Fonts(), *button_, {TextLeft, 10, TextWidth, 24}, L"", 17.0F, 800, PureWhite,
                           "Label")),
      help_(CreateCaption(ui.theme->Fonts(), *button_, {TextLeft, 36, TextWidth, 18}, L"", 12.0F, 600,
                          Color{1, 1, 1, .78F}, "Help"))
{
}

void OsuImportButton::RefreshTexts()
{
    const auto text = MusicSelect(*ui_.texts);
    SetCaption(ui_.theme->Fonts(), *label_, std::wstring(text.convertOsu));
    SetCaption(ui_.theme->Fonts(), *help_, std::wstring(text.convertOsuHelp));
}

bool OsuImportButton::IsClick(const Action &action) const noexcept
{
    return action.Type() == ActionType::Clicked && action.source == button_->Id();
}
