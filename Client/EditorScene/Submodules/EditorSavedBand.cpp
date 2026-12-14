#include "EditorSavedBand.h"
#include "EditorNodes.h"
#include <utility>

using namespace PhantomCore;

namespace
{
    // The band over the middle of the frame, with the shell's bars: above the tabs, below the dialogs.
    constexpr std::int32_t BandZ = 3;
    constexpr float BandHeight = 96;
    constexpr double HoldSeconds = 2.0, FadeSeconds = 0.3;
    // From the band's top: "Saved", then the file's name within this share of the band's width.
    constexpr float TitleTop = 20, TitleHeight = 32, FileTop = 60, FileHeight = 16, FileShare = .8F;
    // The band's children, in the order Create makes them.
    constexpr std::size_t TitleChild = 0, FileChild = 1;

    [[nodiscard]] Color Thinned(Color color, const float opacity) noexcept
    {
        color.alpha *= opacity;
        return color;
    }
} // namespace

EditorSavedBand &EditorSavedBand::Create(Visual2DNode &frame, const UiTheme &theme)
{
    auto &node = CreatePanel(frame, {}, "Editor.Saved");
    node.SetZIndex(BandZ);
    static_cast<void>(CreateLabel(node, {}, L"", "Editor.Saved.Title"));
    static_cast<void>(CreateLabel(node, {}, L"", "Editor.Saved.File"));
    node.SetVisible(false);
    return node.AddComponent<EditorSavedBand>(theme);
}

EditorSavedBand::EditorSavedBand(const UiTheme &theme) noexcept : theme_(theme), fade_(HoldSeconds, FadeSeconds) {}

void EditorSavedBand::Resize(const float frameWidth)
{
    width_ = frameWidth;
    Place();
}

void EditorSavedBand::Place()
{
    Visual2DNode &band = Owner();
    band.SetBounds({-width_ * .5F, -BandHeight * .5F, width_, BandHeight});
    const auto &looks = theme_->Editor();
    band.Children()[TitleChild]->SetBounds(
        editor_nodes::Line({0, TitleTop, width_, TitleHeight}, looks.savedTitle.size, BandHeight));
    auto &file = *band.Children()[FileChild];
    const float fileWidth = width_ * FileShare;
    file.SetBounds(editor_nodes::Line({(width_ - fileWidth) * .5F, FileTop, fileWidth, FileHeight},
                                      looks.savedFile.size, BandHeight));
    editor_nodes::ShowText(theme_->Fonts(), file, ShortenText(fileName_, looks.savedFile.size, fileWidth),
                           looks.savedFile, TextAlignment::Center);
}

void EditorSavedBand::Show(std::wstring title, std::wstring fileName)
{
    fileName_ = std::move(fileName);
    editor_nodes::ShowText(theme_->Fonts(), *Owner().Children()[TitleChild], std::move(title),
                           theme_->Editor().savedTitle, TextAlignment::Center);
    Place();
    fade_.Restart();
    Paint();
    Owner().SetVisible(true);
}

void EditorSavedBand::Update(const double elapsedSeconds)
{
    // A hidden node gets no Update, so the band's time runs only while it shows.
    fade_.Advance(elapsedSeconds);
    Paint();
    if (fade_.Over())
        Owner().SetVisible(false);
}

void EditorSavedBand::Paint()
{
    const auto &looks = theme_->Editor();
    const float opacity = fade_.Opacity();
    const auto &children = Owner().Children();
    Owner().GetComponent<SpriteVisualComponent>()->SetTint(Thinned(looks.savedBand, opacity));
    children[TitleChild]->GetComponent<TextVisualComponent>()->SetTextColor(Thinned(looks.savedTitle.color, opacity));
    children[FileChild]->GetComponent<TextVisualComponent>()->SetTextColor(Thinned(looks.savedFile.color, opacity));
}
