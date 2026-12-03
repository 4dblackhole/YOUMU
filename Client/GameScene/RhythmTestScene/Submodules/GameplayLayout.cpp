#include "GameplayPresenter.h"
#include "GameplaySupport.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/AccuracyText.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiFonts.h"
#include <algorithm>
#include <string>
#include <utility>
#include <variant>

using namespace PhantomCore;

void GameplayPresenter::ConfigureBackgroundBrightness(const int percent)
{
    backgroundBrightness_ = static_cast<float>(std::clamp(percent, 0, 100)) / 100.0F;
    ApplyBackgroundBrightness();
}

void GameplayPresenter::ApplyBackgroundBrightness()
{
    if (!nodes_)
        return;
    // The chart image, or the plain sky colour without one, darkened toward black.
    const Color base = backgroundImage_ ? Color{1, 1, 1, 1} : Color{0.941F, 0.973F, 1.0F, 1.0F};
    const float b = backgroundBrightness_;
    // A tint keeps the chart image; a whole style would reset it.
    RequireComponent<SpriteVisualComponent>(nodes_->background).SetTint({base.red * b, base.green * b, base.blue * b, 1.0F});
}

GameplayPresenter::Nodes GameplayPresenter::CreateNodes(Visual2DCanvas &canvas)
{
    auto &root = canvas.Root();
    auto &background = CreatePanel(root,
                                   {-CanvasReferenceWidth * 0.5F, -CanvasReferenceHeight * 0.5F, CanvasReferenceWidth,
                                    CanvasReferenceHeight},
                                   "Background");
    progressView_.Initialize(screenVisuals_, skin_, fonts_, root, *session_);
    hpView_.Initialize(screenVisuals_, skin_, root);

    // Accuracy is fixed in the top-right panel, a number without a label.
    auto &accuracy = CreateLabel(root, {}, std::wstring(EmptyAccuracyText), "Hud.Accuracy");
    shownAccuracy_.reset();
    accuracy.SetZIndex(5);
    auto &accuracyText = RequireComponent<TextVisualComponent>(accuracy);
    auto accuracyFace = fonts_.Number(800);
    accuracyText.SetFont(std::move(accuracyFace.font));
    accuracyText.SetFontWeight(accuracyFace.weight);
    accuracyText.SetFontSize(20.0F);
    accuracyText.SetTextColor(ui_colors::theme::Ink);
    accuracyText.SetHorizontalAlignment(TextAlignment::Trailing);

    Visual2DNode *debugLabel{};
#if defined(_DEBUG)
    debugLabel = &CreateLabel(
        root, {-CanvasReferenceWidth * 0.5F + 12.0F, 160.0F, CanvasReferenceWidth - 24.0F, 160.0F},
        L"", "Debug.NoteState");
    debugLabel->SetZIndex(30);
    auto &debugText = RequireComponent<TextVisualComponent>(*debugLabel);
    texts_.ApplyFont(debugText);
    debugText.SetFontSize(16.0F);
    debugText.SetTextColor({0.12F, 0.16F, 0.24F, 1.0F});
#endif

    // All gear parts inherit one transform. Final bounds depend on skin sizes.
    auto &gear = root.CreateChild("ScrollGear");
    // The cobalt band with its hatch runs from the screen's left edge to the right edge; the input
    // panel and the lane cover all of it except the 4 px border and the strip left of the panel.
    auto &border = CreateSprite(gear, {}, screenVisuals_.RegisterImage(InGameSkinAssetPath(skin_, L"Gear.Band")),
                                "ScrollGear.Border");
    // Author the lane in its reusable default orientation: local +Y is the
    // future-note direction and every lane-owned visual is a descendant.
    auto &lane = gear.CreateChild("ScrollGear.Lane");
    auto &inputRoot = gear.CreateChild("InputPresentation");
    inputRoot.SetZIndex(2);
    const auto inputPanelImage = screenVisuals_.RegisterImage(InGameSkinAssetPath(skin_, L"InputPanel"));
    inputPanelSize_ = ScaledImageSize(screenVisuals_, inputPanelImage);
    auto &inputPanel = CreateSprite(inputRoot, {0.0F, 0.0F, inputPanelSize_.width, inputPanelSize_.height},
                                    inputPanelImage, "Input.Panel");
    inputPanel.SetZIndex(0);
    return {canvas, background, accuracy, debugLabel, gear, border, lane, inputRoot, inputPanel, {}};
}

void GameplayPresenter::ShowBackground()
{
    if (backgroundPath_.empty())
        return;
    try
    {
        // A background that does not load warns with the decoder's reason, as the catch below does.
        auto registered = screenVisuals_.TryRegisterImage(backgroundPath_);
        if (auto *const failure = std::get_if<std::string>(&registered))
        {
            backgroundWarning_ = std::move(*failure);
            backgroundImage_ = {};
            return;
        }
        backgroundImage_ = std::get<ImageHandle>(registered);
        const auto size = DrawableImageSize(screenVisuals_, backgroundImage_);
        backgroundSize_ = size.value_or(Size{});
        if (size)
            RequireComponent<SpriteVisualComponent>(nodes_->background).SetImage(backgroundImage_);
        else
        {
            backgroundWarning_ = "Background image has no size.";
            backgroundImage_ = {};
        }
    }
    catch (const std::exception &error)
    {
        backgroundWarning_ = error.what();
        backgroundImage_ = {};
    }
}

void GameplayPresenter::CreatePresentation(Visual2DCanvas &canvas)
{
    nodes_.emplace(CreateNodes(canvas));
    ShowBackground();
    ApplyBackgroundBrightness();
    CreateLaneVisuals();
    inputView_.Initialize(screenVisuals_, skin_, nodes_->inputPanel);
    statisticsView_.Initialize(screenVisuals_, skin_, fonts_, canvas.Root(), nodes_->inputPanel, texts_);
    UpdatePresentationLayout();
}

void GameplayPresenter::CreateLaneVisuals()
{
    auto &lane = nodes_->laneRoot;
    lane.SetPivot({0.5F, 0.5F});
    lane.SetZIndex(1);

    // Taiko is a presentation of the same vertical lane rotated clockwise.
    // Notes continue to update only local Y, so changing this one transform
    // redirects the background, effects, judgement line and notes together.
    lane.Transform().SetRotationRollPitchYaw(0.0F, 0.0F, -HalfPi);

    CreateLaneSurface();

    const auto beamImage = screenVisuals_.RegisterImage(InGameSkinAssetPath(skin_, L"LaneLight"));
    keyBeam_.Initialize(lane, beamImage, ScaledImageSize(screenVisuals_, beamImage));

    noteView_.Attach(nodes_->canvas, lane);

    const auto judgementImage = screenVisuals_.RegisterImage(InGameSkinAssetPath(skin_, L"JudgementCircle"));
    const auto judgementSize = ScaledImageSize(screenVisuals_, judgementImage);
    auto &judgementLine = CreateSprite(
        lane,
        {(laneWidth_ - judgementSize.width) * 0.5F, judgementLocalY_ - judgementSize.height * 0.5F,
         judgementSize.width, judgementSize.height},
        judgementImage, "Lane.JudgementCircle");
    judgementLine.SetZIndex(3);
    highlightView_.Initialize(screenVisuals_, skin_, lane, judgementLine, judgementImage);
    JudgeLevel level;
    const auto lanes = session_->Gear().Lanes();
    if (!lanes.empty() && !lanes.front().Notes().empty())
        level = lanes.front().Notes().front().Profile().Level();
    // Keep the guide fixed for this play session. In particular, do not use
    // the current note's padded syncopation range to resize the HUD mid-play.
    const AccuracyRange baseRange{"Hud.Default", level};
    judgementView_.Initialize(screenVisuals_, nodes_->canvas, judgementLine, baseRange, texts_);
}

void GameplayPresenter::CreateLaneSurface()
{
    laneImage_ = screenVisuals_.RegisterImage(InGameSkinAssetPath(skin_, L"Lane"));
    const auto tileSize = ScaledImageSize(screenVisuals_, laneImage_);
    laneWidth_ = tileSize.width;
    laneTileLength_ = tileSize.height;
    judgementLocalY_ = laneWidth_ * 0.5F;
    const float laneScreenLeft = GearMargin + inputPanelSize_.width;
    UpdateLaneSurfaceLayout(
        std::max(nodes_->canvas.LogicalSize().width - laneScreenLeft - GearRightMargin, 1.0F));
}

void GameplayPresenter::UpdateLaneSurfaceLayout(const float laneLength)
{
    keyBeam_.SetLayout(laneWidth_, laneLength);
    if (!laneImage_ || laneTileLength_ <= 0.0F)
    {
        return;
    }

    const std::size_t requiredTiles =
        static_cast<std::size_t>(std::ceil(laneLength / laneTileLength_));
    auto &laneTiles = nodes_->laneTiles;
    while (laneTiles.size() < requiredTiles)
    {
        auto &tile = CreateSprite(nodes_->laneRoot, {}, laneImage_, "Lane.SurfaceTile");
        tile.SetZIndex(0);
        laneTiles.emplace_back(tile);
    }
    for (std::size_t index = 0; index < laneTiles.size(); ++index)
    {
        Visual2DNode &tile = laneTiles[index];
        const float start = static_cast<float>(index) * laneTileLength_;
        const float visibleLength = std::clamp(laneLength - start, 0.0F, laneTileLength_);
        tile.SetVisible(visibleLength > 0.0F);
        if (visibleLength <= 0.0F)
        {
            continue;
        }
        tile.SetBounds({0.0F, start, laneWidth_, visibleLength});
        RequireComponent<SpriteVisualComponent>(tile).SetUvTransform(
            {1.0F, visibleLength / laneTileLength_}, {0.0F, 0.0F});
    }
}

void GameplayPresenter::UpdatePresentationLayout()
{
    if (!nodes_)
        return;
    const float logicalWidth = nodes_->canvas.LogicalSize().width;
    if (nodes_->noteDebugLabel != nullptr)
        nodes_->noteDebugLabel->SetBounds(
            {-logicalWidth * 0.5F + 12.0F, 160.0F, std::max(logicalWidth - 24.0F, 1.0F), 160.0F});
    const float laneScreenLeft = GearMargin + inputPanelSize_.width;
    const float laneLength = std::max(logicalWidth - laneScreenLeft - GearRightMargin, 1.0F);
    const float gearHeight = std::max(laneWidth_, inputPanelSize_.height);
    // Canvas +Y points up. Only the shared parent positions the entire gear:
    // its outer frame's bottom touches the screen's horizontal centre.
    nodes_->scrollGearRoot.SetPosition({0.0F, gearHeight * 0.5F + GearPadding});

    // Cover the viewport at the authored centre offset without blank edges.
    const bool image = backgroundImage_.value != 0;
    nodes_->background.SetBounds(ChartBackgroundBounds({logicalWidth, CanvasReferenceHeight},
                                                       image ? backgroundSize_ : Size{},
                                                       image ? backgroundOffset_ : Point{}));
    // The progress strip spans the bottom edge of the screen.
    progressView_.SetLayout(
        {-logicalWidth * 0.5F, -CanvasReferenceHeight * 0.5F, std::max(logicalWidth, 1.0F), progressView_.Height()});
    // The timing guide is centred on the screen below the gear, whose bottom is the screen's centre line.
    judgementView_.SetGuidePlacement(0.0F);
    hpView_.SetLayout(logicalWidth, gearHeight + GearPadding * 2.0F);
    statisticsView_.SetLayout(logicalWidth, inputPanelSize_);
    nodes_->accuracyIndicator.SetBounds(statisticsView_.AccuracyBounds());
    nodes_->scrollGearBorder.SetBounds({-logicalWidth * 0.5F, -gearHeight * 0.5F - GearPadding,
                                        std::max(logicalWidth, 1.0F), gearHeight + GearPadding * 2.0F});
    nodes_->laneRoot.SetSize({laneWidth_, laneLength});
    nodes_->laneRoot.SetPosition({-logicalWidth * 0.5F + laneScreenLeft + laneLength * 0.5F, 0.0F});
    UpdateLaneSurfaceLayout(laneLength);
    noteView_.SetLaneLayout(laneWidth_, judgementLocalY_);
    highlightView_.SetLaneLayout(laneWidth_, laneLength, judgementLocalY_);
    nodes_->inputPresentationRoot.SetPosition(
        {-logicalWidth * 0.5F + GearMargin, -inputPanelSize_.height * 0.5F});
}
