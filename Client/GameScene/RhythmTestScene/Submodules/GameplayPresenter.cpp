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
    canvas_ = canvasHandle_.Get();
    if (!canvas_)
        throw std::runtime_error("Failed to create the gameplay screen Canvas.");
    CreatePresentation();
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
        // The skin path now shows the Default Skin image it fell back to.
        if (image.fallback)
            static_cast<void>(screenVisuals_.AliasImage(image.skin, screenVisuals_.RegisterImage(*image.fallback)));
        ++preparedImages_;
    }
    if (backgroundPath_.empty() || backgroundPrepared_)
        return true;
    const std::span background{&backgroundPath_, 1};
    auto status = services.visual2DRendering.PrepareImages(background);
    if (auto *const reason = std::get_if<std::string>(&status))
    {
        backgroundWarning_ = std::move(*reason);
        backgroundPath_.clear();
        return true;
    }
    backgroundPrepared_ = std::get<ImagePreparation>(status) == ImagePreparation::Ready;
    return backgroundPrepared_;
}

// A skin image that does not decode (a broken file in a user skin, a built-in file a virus scanner took away) does
// not stop the play: the Default Skin image of the same name is tried, then a transparent placeholder takes the
// path, and the error line names the image. The views register skin paths, so they draw the replacement.
void GameplayPresenter::ReplaceSkinImage(SkinImage &image, const std::string &error)
{
    const auto &failed = image.fallback ? *image.fallback : image.skin;
    if (skinWarning_.empty())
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
        const auto made = screenVisuals_.CreatePixelImage(1, 1, transparent);
        if (const auto *const pixel = std::get_if<ImageHandle>(&made))
            placeholder_ = *pixel;
    }
    static_cast<void>(screenVisuals_.AliasImage(image.skin, placeholder_));
    ++preparedImages_;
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
    if (!backgroundPath_.empty())
        paths.push_back(backgroundPath_);
    rendering.ReleasePreparedImages(paths);
}

void GameplayPresenter::OnResize(const std::uint32_t width, const std::uint32_t height)
{
    width_ = width;
    height_ = height;
    if (canvas_ != nullptr)
    {
        UpdatePresentationLayout();
        judgementView_.OnResize(canvas_->LogicalSize().width);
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
    // Releasing the placeholder also forgets the skin paths that showed it, so the next play tries them again.
    if (placeholder_)
        screenVisuals_.ReleaseImage(std::exchange(placeholder_, {}));
    inputView_.Shutdown();
    background_ = nullptr;
    scrollGearRoot_ = nullptr;
    scrollGearBorder_ = nullptr;
    inputPresentationRoot_ = nullptr;
    inputPanel_ = nullptr;
    laneRoot_ = nullptr;
    laneTiles_.clear();
    laneImage_ = {};
    accuracyIndicator_ = nullptr;
    shownAccuracy_.reset();
#if defined(_DEBUG)
    noteDebugLabel_ = nullptr;
#endif
    canvas_ = nullptr;
    canvasHandle_.Reset();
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
