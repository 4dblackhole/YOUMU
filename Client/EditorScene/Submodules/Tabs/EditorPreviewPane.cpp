#include "EditorPreviewPane.h"
#include "Presentation/UiColors.h"

using namespace PhantomCore;

namespace
{
    constexpr Color SideFill = ui_colors::Rgb(0x0A0F1E);
} // namespace

void EditorPreviewPane::Initialize(ScreenVisual2DManager &visuals, Visual2DNode &parent, const std::int32_t z)
{
    column_ = CreatePanel(parent, {}, "Compose.Preview");
    column_->SetZIndex(z);
    column_->GetComponent<SpriteVisualComponent>()->SetTint(SideFill);
    picture_ = column_->CreateChild("Compose.Preview.Picture");
    screen_ = picture_->CreateChild("Compose.Preview.Screen");
    surface_.Attach(visuals, screen_->CreateChild("Compose.Preview.Surface"));
}

void EditorPreviewPane::Shutdown() noexcept
{
    surface_.Detach();
    screen_.Reset();
    picture_.Reset();
    column_.Reset();
}

void EditorPreviewPane::Place(const Rect column, const Rect picture, const float pixelScale)
{
    const float scale = picture.height / ScreenSize.height;
    column_->SetBounds(column);
    picture_->SetBounds({picture.x - column.x, picture.y - column.y, picture.width, picture.height});
    picture_->SetClipRect({0, 0, picture.width, picture.height});
    screen_->SetPosition({picture.width * .5F, picture.height * .5F});
    screen_->Transform().SetScale(scale, scale, 1);
    surface_.SetSpace(ScreenSize, pixelScale * scale);
}

void EditorPreviewPane::SetVisible(const bool visible)
{
    column_->SetVisible(visible);
}
