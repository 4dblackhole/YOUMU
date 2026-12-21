#include "EditorPreviewPane.h"
#include "../EditorTime.h"
#include "GameLog/GameLog.h"
#include "Presentation/Gameplay/GameplaySupport.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiColors.h"
#include "Utf8/Utf8.h"
#include <cmath>

using namespace PhantomCore;

namespace
{
    constexpr Color SideFill = ui_colors::Rgb(0x0A0F1E);
    constexpr float PercentScale = 100.0F;
} // namespace

void EditorPreviewPane::Initialize(ScreenVisual2DManager &visuals, const Borrowed<Visual2DRenderSystem> rendering,
                                   const TextCatalog &texts, Visual2DCanvas &canvas, Visual2DNode &parent,
                                   const std::int32_t z)
{
    visuals_ = visuals;
    rendering_ = rendering;
    column_ = CreatePanel(parent, {}, "Compose.Preview");
    column_->SetZIndex(z);
    column_->GetComponent<SpriteVisualComponent>()->SetTint(SideFill);
    picture_ = column_->CreateChild("Compose.Preview.Picture");
    screen_ = picture_->CreateChild("Compose.Preview.Screen");
    // Under the gear as on the play screen: the black edge a moved BG leaves, then the BG.
    backdrop_ = CreateChartBackdrop(*screen_, "Compose.Preview.Backdrop");
    background_ = CreatePanel(*screen_, {}, "Compose.Preview.Background");
    // A skin image without a size (a broken file, also in the Default Skin) leaves Preview without its gear.
    std::optional<std::filesystem::path> missing;
    if (GameplayGearView::LeaseImages(visuals, *skin_, gearImages_, missing))
        gear_.Initialize(visuals, texts, canvas, *screen_);
    else
    {
        gearImages_.clear();
        game_log::Write("Preview shows no gear: no size for " + utf8::PathToUtf8Lossy(*missing));
    }
    LayoutBackground();
}

void EditorPreviewPane::Shutdown() noexcept
{
    gear_.Shutdown();
    gearImages_.clear();
    play_.Reset();
    // The BG node lets go of the image before its read ends the lease.
    if (background_)
        RequireComponent<SpriteVisualComponent>(*background_).SetImage({});
    if (backgroundRead_ && rendering_)
        backgroundRead_->ReleasePrepared(*rendering_);
    backgroundRead_.reset();
    backgroundFile_.reset();
    backgroundWritten_.reset();
    background_.Reset();
    backdrop_.Reset();
    screen_.Reset();
    picture_.Reset();
    column_.Reset();
    rendering_.Reset();
    visuals_.Reset();
}

void EditorPreviewPane::Place(const Rect column, const Rect picture, const float pixelScale)
{
    const float scale = picture.height / ScreenSize.height;
    column_->SetBounds(column);
    picture_->SetBounds({picture.x - column.x, picture.y - column.y, picture.width, picture.height});
    picture_->SetClipRect({0, 0, picture.width, picture.height});
    screen_->SetPosition({picture.width * .5F, picture.height * .5F});
    screen_->Transform().SetScale(scale, scale, 1);
    pixelScale_ = pixelScale * scale;
    gear_.SetLayout(ScreenSize.width, pixelScale_);
    // The BG is read for the picture's device pixels, as the play screen reads it for the window's.
    picturePixels_ = {std::ceil(picture.width * pixelScale), std::ceil(picture.height * pixelScale)};
    if (backgroundRead_)
        backgroundRead_->SetWindow(picturePixels_);
}

void EditorPreviewPane::SetVisible(const bool visible)
{
    visible_ = visible;
    column_->SetVisible(visible);
}

void EditorPreviewPane::Update(const IEditorContext &state, const std::string_view mode, const EditorPreviewLook &look,
                               const bool playing, const double deltaSeconds)
{
    if (!visible_)
        return;
    UpdateBackground(look);
    gear_.SetKeyBeamOpacity(static_cast<float>(look.keyBeamOpacity) / PercentScale);
    play_.Watch(state, mode, EditorPreviewPlay::Clock::now());
    if (play_.Collect())
    {
        if (const PlaySession *const session = play_.Session())
            gear_.Bind(*session);
        else
            gear_.Unbind();
    }
    const RhythmTime time = Microseconds(state.TimeMilliseconds());
    const bool jumped =
        play_.MoveTo(time, playing, [this](const GameplayNoteFeedback &feedback) { gear_.ApplyFeedback(feedback); });
    if (jumped)
        gear_.Reset();
    gear_.AdvanceEffects(deltaSeconds);
    if (AutomationPlayback *const automation = play_.Automation())
        gear_.Update(time, *automation);
    gear_.UpdateInput(play_.Keys(), deltaSeconds);
}

void EditorPreviewPane::UpdateBackground(const EditorPreviewLook &look)
{
    const float brightness = static_cast<float>(look.backgroundBrightness) / PercentScale;
    const bool moved = look.backgroundOffset.x != backgroundOffset_.x || look.backgroundOffset.y != backgroundOffset_.y;
    const bool dimmed = brightness != brightness_;
    backgroundOffset_ = look.backgroundOffset;
    brightness_ = brightness;
    if (look.background != backgroundFile_ || look.backgroundWritten != backgroundWritten_)
    {
        // Another file, or the same one written again: the node lets go of the shown image before the old read ends
        // its lease, so the file is read again.
        RequireComponent<SpriteVisualComponent>(*background_).SetImage({});
        if (backgroundRead_ && rendering_)
            backgroundRead_->ReleasePrepared(*rendering_);
        backgroundRead_.reset();
        backgroundFile_ = look.background;
        backgroundWritten_ = look.backgroundWritten;
        if (backgroundFile_ && rendering_)
        {
            backgroundRead_.emplace(*visuals_, *backgroundFile_);
            backgroundRead_->Initialize(*rendering_, picturePixels_);
        }
        LayoutBackground();
    }
    else if (backgroundRead_ && backgroundRead_->Update())
    {
        RequireComponent<SpriteVisualComponent>(*background_).SetImage(backgroundRead_->Image());
        LayoutBackground();
    }
    else if (moved || dimmed)
        LayoutBackground();
}

void EditorPreviewPane::LayoutBackground()
{
    const auto image = backgroundRead_ ? backgroundRead_->ImageSize() : std::nullopt;
    LayoutChartBackground(*backdrop_, *background_, {ScreenSize}, image, backgroundOffset_);
    RequireComponent<SpriteVisualComponent>(*background_).SetTint(ChartBackgroundTint(image.has_value(), brightness_));
}
