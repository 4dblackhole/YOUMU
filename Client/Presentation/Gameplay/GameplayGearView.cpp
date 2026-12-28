#include "GameplayGearView.h"
#include "GameplaySupport.h"
#include "Presentation/SkinVisualComponent.h"
#include <algorithm>
#include <cmath>

using namespace PhantomCore;

void GameplayGearView::AppendImagePaths(const SkinSetSelection &skin, std::vector<std::filesystem::path> &paths)
{
    GameplayNoteView::AppendImagePaths(skin, paths);
    for (const auto file : {L"Gear.Band", L"InputPanel", L"LaneLight", L"JudgementCircle", L"Highlight.Glow",
                            L"Highlight.Ring", L"Lane", L"KeyButtonLeftKat", L"KeyButtonLeftDon", L"KeyButtonRightDon",
                            L"KeyButtonRightKat", L"KeyLight", L"KeyPressFlash",
                            L"KeySubPressFlash"})
        paths.push_back(InGameSkinAssetPath(skin, file));
}

bool GameplayGearView::LeaseImages(ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                                   std::vector<ImageLease> &held, std::optional<std::filesystem::path> &missing)
{
    std::vector<std::filesystem::path> paths;
    AppendImagePaths(skin, paths);
    for (const auto &path : paths)
    {
        auto image = LeaseSkinImage(visuals, skin, path);
        if (!TryScaledImageSize(visuals, image.Get()))
        {
            missing = path;
            return false;
        }
        held.push_back(std::move(image));
    }
    return true;
}

void GameplayGearView::Initialize(ScreenVisual2DManager &visuals, const TextCatalog &texts, Visual2DCanvas &canvas,
                                  Visual2DNode &screen)
{
    visuals_ = visuals;
    canvas_ = canvas;
    // All gear parts inherit one transform. Final bounds depend on skin sizes.
    auto &root = screen.CreateChild("ScrollGear");
    // The cobalt band with its hatch runs from the screen's left edge to the right edge; the input panel and the
    // lane cover all of it except the 4 px border and the strip left of the panel.
    images_.band = LeaseSkinImage(visuals, *skin_, InGameSkinAssetPath(*skin_, L"Gear.Band"));
    auto &border = CreateSprite(root, {}, images_.band.Get(), "ScrollGear.Border");
    // Author the lane in its reusable default orientation: local +Y is the future-note direction and every
    // lane-owned visual is a descendant.
    auto &lane = root.CreateChild("ScrollGear.Lane");
    auto &inputRoot = root.CreateChild("InputPresentation");
    inputRoot.SetZIndex(2);
    images_.inputPanel = LeaseSkinImage(visuals, *skin_, InGameSkinAssetPath(*skin_, L"InputPanel"));
    inputPanelSize_ = ScaledImageSize(visuals, images_.inputPanel.Get());
    auto &inputPanel = CreateSprite(inputRoot, {0.0F, 0.0F, inputPanelSize_.width, inputPanelSize_.height},
                                    images_.inputPanel.Get(), "Input.Panel");
    inputPanel.SetZIndex(0);

    lane.SetPivot({0.5F, 0.5F});
    lane.SetZIndex(1);
    // Taiko is a presentation of the same vertical lane rotated clockwise. Notes continue to update only local Y, so
    // changing this one transform redirects the background, effects, judgement line and notes together.
    lane.Transform().SetRotationRollPitchYaw(0.0F, 0.0F, -HalfPi);
    images_.lane = LeaseSkinImage(visuals, *skin_, InGameSkinAssetPath(*skin_, L"Lane"));
    const auto tileSize = ScaledImageSize(visuals, images_.lane.Get());
    laneWidth_ = tileSize.width;
    laneTileLength_ = tileSize.height;
    judgementLocalY_ = laneWidth_ * 0.5F;

    images_.laneLight = LeaseSkinImage(visuals, *skin_, InGameSkinAssetPath(*skin_, L"LaneLight"));
    keyBeam_.Initialize(lane, images_.laneLight.Get(), ScaledImageSize(visuals, images_.laneLight.Get()));
    noteView_.Initialize(visuals, canvas, screen, lane);

    images_.judgementCircle = LeaseSkinImage(visuals, *skin_, InGameSkinAssetPath(*skin_, L"JudgementCircle"));
    const auto judgementImage = images_.judgementCircle.Get();
    const auto judgementSize = ScaledImageSize(visuals, judgementImage);
    auto &judgementCircle = CreateSprite(lane,
                                         {(laneWidth_ - judgementSize.width) * 0.5F,
                                          judgementLocalY_ - judgementSize.height * 0.5F, judgementSize.width,
                                          judgementSize.height},
                                         judgementImage, "Lane.JudgementCircle");
    judgementCircle.SetZIndex(3);
    highlightView_.Initialize(visuals, *skin_, lane, judgementCircle, judgementImage);
    inputView_.Initialize(visuals, *skin_, inputPanel);
    comboView_.Initialize(*fonts_, inputPanel, texts);
    nodes_.emplace(Nodes{root, border, lane, inputRoot, inputPanel, judgementCircle, {}});
}

void GameplayGearView::Bind(const PlaySession &session)
{
    session_ = &session;
    noteView_.Bind(session);
    highlightView_.Reset();
}

void GameplayGearView::Unbind() noexcept
{
    noteView_.Unbind();
    highlightView_.Reset();
    session_ = nullptr;
}

float GameplayGearView::BandHeight() const noexcept
{
    return std::max(laneWidth_, inputPanelSize_.height) + GearPadding * 2.0F;
}

void GameplayGearView::SetLayout(const float screenWidth, const float pixelScale)
{
    if (!nodes_)
        return;
    const float laneScreenLeft = GearMargin + inputPanelSize_.width;
    const float laneLength = std::max(screenWidth - laneScreenLeft - GearRightMargin, 1.0F);
    const float gearHeight = std::max(laneWidth_, inputPanelSize_.height);
    // Canvas +Y points up. Only the shared parent positions the entire gear: its outer frame's bottom touches the
    // screen's horizontal centre.
    const float gearY = gearHeight * 0.5F + GearPadding;
    nodes_->root->SetPosition({0.0F, gearY});
    nodes_->border->SetBounds({-screenWidth * 0.5F, -gearHeight * 0.5F - GearPadding, std::max(screenWidth, 1.0F),
                               gearHeight + GearPadding * 2.0F});
    const float laneX = -screenWidth * 0.5F + laneScreenLeft + laneLength * 0.5F;
    nodes_->lane->SetSize({laneWidth_, laneLength});
    nodes_->lane->SetPosition({laneX, 0.0F});
    UpdateLaneTiles(laneLength);
    // The lane turns a quarter, so on the screen it is laneLength wide and laneWidth high.
    const Rect laneOnScreen{laneX - laneLength * 0.5F, gearY - laneWidth_ * 0.5F, laneLength, laneWidth_};
    noteView_.SetLaneLayout(laneWidth_, judgementLocalY_, laneOnScreen, pixelScale);
    highlightView_.SetLaneLayout(laneWidth_, laneLength, judgementLocalY_);
    nodes_->inputRoot->SetPosition({-screenWidth * 0.5F + GearMargin, -inputPanelSize_.height * 0.5F});
    comboView_.SetLayout(inputPanelSize_);
}

void GameplayGearView::UpdateLaneTiles(const float laneLength)
{
    keyBeam_.SetLayout(laneWidth_, laneLength);
    if (!images_.lane || laneTileLength_ <= 0.0F)
        return;
    const auto requiredTiles = static_cast<std::size_t>(std::ceil(laneLength / laneTileLength_));
    auto &laneTiles = nodes_->laneTiles;
    while (laneTiles.size() < requiredTiles)
    {
        auto &tile = CreateSprite(*nodes_->lane, {}, images_.lane.Get(), "Lane.SurfaceTile");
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
            continue;
        tile.SetBounds({0.0F, start, laneWidth_, visibleLength});
        RequireComponent<SpriteVisualComponent>(tile).SetUvTransform({1.0F, visibleLength / laneTileLength_},
                                                                     {0.0F, 0.0F});
    }
}

void GameplayGearView::ApplyFeedback(const GameplayNoteFeedback &feedback)
{
    if (!nodes_)
        return;
    if (feedback.keyPressed)
        keyBeam_.OnKeyPressed(feedback.result);
    noteView_.ApplyFeedback(feedback);
}

void GameplayGearView::Reset() noexcept
{
    keyBeam_.Reset();
    highlightView_.Reset();
    noteView_.ClearCompletionEffects();
}

void GameplayGearView::Update(const RhythmTime time, AutomationPlayback &automation)
{
    if (session_ == nullptr || !nodes_)
        return;
    comboView_.Update(*session_);
    noteView_.Update(time, automation);
    highlightView_.Update(*session_, automation, time);
}

void GameplayGearView::UpdateInput(const PlayKeyState &keys, const double deltaSeconds)
{
    if (session_ != nullptr && nodes_)
        inputView_.Update(session_->InputLayout(), keys, deltaSeconds);
}

void GameplayGearView::Shutdown() noexcept
{
    keyBeam_.Shutdown();
    noteView_.Shutdown();
    highlightView_.Shutdown();
    inputView_.Shutdown();
    comboView_.Shutdown();
    if (nodes_ && canvas_ != nullptr)
    {
        const NodeId root = nodes_->root->Id();
        nodes_.reset();
        static_cast<void>(canvas_->RemoveNode(root));
    }
    nodes_.reset();
    images_ = {};
    session_ = nullptr;
    canvas_.Reset();
    visuals_.Reset();
}
