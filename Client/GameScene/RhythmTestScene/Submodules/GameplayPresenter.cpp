#include "GameplayPresenter.h"
#include "GameplaySupport.h"
#include "App/SkinSetSelection.h"
#include <utility>

using namespace PhantomCore;

void GameplayPresenter::Initialize(const EngineServices &services,
                                   const PlaySession &session)
{
    session_ = &session;
    width_ = services.windowWidth;
    height_ = services.windowHeight;
    canvasHandle_ = screenVisuals_.CreateOwnedCanvas(
        {{1280.0F, 720.0F}, CanvasScaleMode::FixedHeight});
    auto *const canvas = canvasHandle_.Get();
    if (!canvas)
        throw std::runtime_error("Failed to create the gameplay screen Canvas.");
    CreatePresentation(*canvas);
    noteView_.Initialize(screenVisuals_, session);
    noteView_.SetLaneLayout(laneWidth_, judgementLocalY_);
}

bool GameplayPresenter::PrepareAssets(const EngineServices &services)
{
    if (preparingImages_.empty())
    {
        std::vector<std::filesystem::path> paths;
        GameplayNoteView::AppendImagePaths(skin_, paths);
        for (const auto file : {L"Gear.Band",
                                L"Hud.ScorePanel",
                                L"Hud.JudgeCountsPanel",
                                L"Hud.TimingPanel",
                                L"InputPanel",
                                L"LaneLight",
                                L"JudgementCircle",
                                L"Highlight.Glow",
                                L"Highlight.Ring",
                                L"Lane",
                                L"KeyButtonLeftKat",
                                L"KeyButtonLeftDon",
                                L"KeyButtonRightDon",
                                L"KeyButtonRightKat",
                                L"KeyLight",
                                L"KeyPressFlash",
                                L"Progress.Background",
                                L"Progress.Track",
                                L"Progress.Fill",
                                L"Progress.Marker",
                                L"Hud.HpGauge.Frame",
                                L"Hud.HpGauge.FillLow",
                                L"Hud.HpGauge.FillClear",
                                L"Hud.HpGauge.ClearMarker",
                                L"Hud.HpGauge.Lock",
                                L"Judgements.MAX",
                                L"Judgements.PERFECT",
                                L"Judgements.GREAT",
                                L"Judgements.GOOD",
                                L"Judgements.BAD",
                                L"Judgements.MISS",
                                L"Judgements.POOR",
                                L"Judgements.Recovery.MAX",
                                L"Judgements.Recovery.PERFECT",
                                L"Judgements.Recovery.GREAT",
                                L"Judgements.Recovery.GOOD"})
            paths.push_back(InGameSkinAssetPath(skin_, file));
        for (auto &path : paths)
            preparingImages_.push_back({std::move(path), {}});
    }
    // The engine decodes one request at a time, so one image per request lets the loading bar count them.
    while (preparedImages_ < preparingImages_.size())
    {
        auto &image = preparingImages_[preparedImages_];
        const auto &path = image.fallback ? *image.fallback : image.skin;
        const std::span next{&path, 1};
        const auto status = services.visual2DRendering.PrepareImages(next);
        if (const auto *const reason = std::get_if<std::string>(&status))
        {
            ReplaceSkinImage(image, *reason);
            continue;
        }
        if (std::get<ImagePreparation>(status) == ImagePreparation::Pending)
            return false;
        // The skin path now shows the Default Skin image it fell back to, while this play screen lives.
        if (image.fallback)
            Alias(image.skin, screenVisuals_.LeaseImage(*image.fallback));
        ++preparedImages_;
    }
    return true;
}

// A skin image that does not decode (a broken file in a user skin, a built-in file a virus scanner took away) does
// not stop the play: the Default Skin image of the same name is tried, then a transparent placeholder takes the
// path, and the error line names the image. The views register skin paths, so they draw the replacement.
void GameplayPresenter::ReplaceSkinImage(SkinImage &image, const std::string &error)
{
    const auto &failed = image.fallback ? *image.fallback : image.skin;
    if (!skinWarning_)
        skinWarning_ = failed.filename().string() + ": " + error;
    if (!image.fallback)
    {
        // DefaultImageFor returns an empty path when the Default Skin has no other image for it.
        auto fallback = skin_.DefaultImageFor(image.skin);
        if (!fallback.empty())
        {
            image.fallback = std::move(fallback);
            return;
        }
    }
    if (!placeholder_)
    {
        constexpr std::array<std::uint8_t, 4> transparent{};
        // Without room for one more pixel image the path gets no image; a view that needs its size reports that.
        auto made = screenVisuals_.LeasePixelImage(1, 1, transparent);
        if (auto *const pixel = std::get_if<ImageLease>(&made))
            placeholder_ = std::move(*pixel);
    }
    // The placeholder lease stays the presenter's; the alias holds a lease of its own. Without a placeholder the path
    // registers as no image, as before: views get none.
    if (!placeholder_)
        static_cast<void>(screenVisuals_.AliasImage(image.skin, {}));
    else if (auto alias = screenVisuals_.LeaseAlias(image.skin, placeholder_))
        aliases_.push_back(std::move(alias));
    ++preparedImages_;
}

void GameplayPresenter::Alias(const std::filesystem::path &skin, ImageLease fallback)
{
    // A path registered already keeps its own image; the fallback lease then ends here.
    if (auto alias = screenVisuals_.LeaseAlias(skin, fallback))
        aliases_.push_back(std::move(alias));
}

void GameplayPresenter::ReleasePreparedImages(Visual2DRenderSystem &rendering) const
{
    std::vector<std::filesystem::path> paths;
    for (const auto &image : preparingImages_)
    {
        paths.push_back(image.skin);
        if (image.fallback)
            paths.push_back(*image.fallback);
    }
    rendering.ReleasePreparedFiles(paths);
}

void GameplayPresenter::OnResize(const std::uint32_t width, const std::uint32_t height)
{
    width_ = width;
    height_ = height;
    if (nodes_)
    {
        UpdatePresentationLayout();
        judgementView_.OnResize(nodes_->canvas.LogicalSize().width);
    }
}

RhythmTime GameplayPresenter::InitialTimelineTime() const
{
    return noteView_.InitialTimelineTime();
}

void GameplayPresenter::Shutdown() noexcept
{
    keyBeam_.Shutdown();
    judgementView_.Shutdown();
    progressView_.Shutdown();
    hpView_.Shutdown();
    statisticsView_.Shutdown();
    noteView_.Shutdown();
    highlightView_.Shutdown();
    preparingImages_.clear();
    preparedImages_ = 0;
    inputView_.Shutdown();
    laneImage_ = {};
    shownAccuracy_.reset();
    nodes_.reset();
    canvasHandle_.Reset();
    // With the Canvas gone, ending the aliases forgets the skin paths they answered, so the next play tries them
    // again, and releases the fallbacks and the placeholder.
    aliases_.clear();
    placeholder_.Reset();
    session_ = nullptr;
}

void GameplayPresenter::ApplyFeedback(const GameplayFeedback &feedback)
{
    if (const auto *const note = std::get_if<GameplayNoteFeedback>(&feedback))
        ApplyFeedback(*note);
    else
        ApplyFeedback(GameplayVisualReset{});
}

void GameplayPresenter::ApplyFeedback(const GameplayNoteFeedback &feedback)
{
    if (feedback.keyPressed)
        keyBeam_.OnKeyPressed(feedback.result);
    PresentJudgementFeedback(feedback);
    noteView_.ApplyFeedback(feedback);
}

void GameplayPresenter::ApplyFeedback(GameplayVisualReset) noexcept
{
    keyBeam_.Reset();
    judgementView_.Reset();
    highlightView_.Reset();
    noteView_.ClearCompletionEffects();
}

void GameplayPresenter::UpdatePresentation(const RhythmTime time)
{
    progressView_.Update(time);
    UpdateAccuracyPresentation();
    statisticsView_.Update(*session_);
#if defined(_DEBUG)
    UpdateDebugPresentation(time);
#endif
    noteView_.Update(time);
    highlightView_.Update(*session_, time);
}

void GameplayPresenter::UpdateInputPresentation(const InputState& input, const double deltaSeconds)
{
    inputView_.Update(session_->InputLayout(), input, deltaSeconds);
}
