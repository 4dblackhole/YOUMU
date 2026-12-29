#include "GameplayPresenter.h"
#include "Presentation/Gameplay/GameplaySupport.h"
#include "App/SkinSetSelection.h"
#include "Contract/ContractFailure.h"
#include <utility>
#include <variant>

using namespace PhantomCore;

void GameplayPresenter::Initialize(const EngineServices &,
                                   const PlaySession &session)
{
    session_ = &session;
    CreatePresentation(CreatePlayCanvas(*screenVisuals_, canvasHandle_));
    gear_.Bind(session);
}

bool GameplayPresenter::PrepareAssets()
{
    if (preparingImages_.empty())
    {
        std::vector<std::filesystem::path> paths;
        GameplayGearView::AppendImagePaths(*skin_, paths);
        for (const auto file : {L"Hud.ScorePanel",
                                L"Hud.JudgeCountsPanel",
                                L"Hud.TimingPanel",
                                L"Progress.Background",
                                L"Progress.Track",
                                L"Progress.Fill",
                                L"Progress.Marker",
                                L"Hud.HpGauge.Frame",
                                L"Hud.HpGauge.FillLow",
                                L"Hud.HpGauge.FillClear",
                                L"Hud.HpGauge.Fill",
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
            paths.push_back(InGameSkinAssetPath(*skin_, file));
        // Read before the play, so nothing is read at the moment it fails.
        for (const wchar_t *const file : GameplayFailView::ImageNames)
            paths.push_back(InGameSkinAssetPath(*skin_, file));
        preparingImages_.reserve(paths.size());
        // Every read is asked for now; the renderer's worker reads them in this order.
        for (auto &path : paths)
            ReadSkinImage(preparingImages_.emplace_back(SkinImage{std::move(path), {}, {}}));
    }
    while (preparedImages_ < preparingImages_.size())
    {
        auto &image = preparingImages_[preparedImages_];
        if (!image.image) // The placeholder took the path.
        {
            ++preparedImages_;
            continue;
        }
        const auto status = screenVisuals_->GetImageStatus(image.image.Get());
        if (const auto *const reason = std::get_if<std::string>(&status))
        {
            // The file opened and then did not read. Its lease ends first, so the path registers nothing and can take
            // what replaces it.
            image.image.Reset();
            if (ReplaceSkinImage(image, *reason))
                ReadSkinImage(image);
            continue;
        }
        if (std::get<ImagePreparation>(status) == ImagePreparation::Pending)
            return false;
        // The skin path now shows the Default Skin image it fell back to, while this play screen lives.
        if (image.fallback)
            Alias(image.skin, image.image);
        ++preparedImages_;
    }
    return true;
}

void GameplayPresenter::ReadSkinImage(SkinImage &image)
{
    bool replaced = true;
    while (replaced)
    {
        auto leased = screenVisuals_->TryLeaseImage(image.fallback ? *image.fallback : image.skin);
        if (auto *const lease = std::get_if<ImageLease>(&leased))
        {
            image.image = std::move(*lease);
            return;
        }
        replaced = ReplaceSkinImage(image, std::get<std::string>(leased));
    }
}

// A skin image that cannot be read (a broken file in a user skin, a built-in file a virus scanner took away) does
// not stop the play: the Default Skin image of the same name is tried, then a transparent placeholder takes the
// path, and the error line names the image. The views register skin paths, so they draw the replacement.
bool GameplayPresenter::ReplaceSkinImage(SkinImage &image, const std::string &error)
{
    const auto &failed = image.fallback ? *image.fallback : image.skin;
    if (!skinWarning_)
        skinWarning_ = failed.filename().string() + ": " + error;
    if (!image.fallback)
    {
        // DefaultImageFor returns an empty path when the Default Skin has no other image for it.
        auto fallback = skin_->DefaultImageFor(image.skin);
        if (!fallback.empty())
        {
            image.fallback = std::move(fallback);
            return true;
        }
    }
    if (!placeholder_)
    {
        constexpr std::array<std::uint8_t, 4> transparent{};
        // Without room for one more pixel image the path gets no image; a view that needs its size reports that.
        auto made = screenVisuals_->LeasePixelImage(1, 1, transparent);
        if (auto *const pixel = std::get_if<ImageLease>(&made))
            placeholder_ = std::move(*pixel);
    }
    // The placeholder lease stays the presenter's; the alias holds a lease of its own. Without a placeholder the path
    // keeps failing: the views lease skin images through LeaseSkinImage, which then gives them none (and logs it).
    if (auto alias = screenVisuals_->LeaseAlias(image.skin, placeholder_))
        aliases_.push_back(std::move(alias));
    return false;
}

void GameplayPresenter::Alias(const std::filesystem::path &skin, const ImageLease &fallback)
{
    // A path registered already keeps its own image.
    if (auto alias = screenVisuals_->LeaseAlias(skin, fallback))
        aliases_.push_back(std::move(alias));
}

void GameplayPresenter::OnResize()
{
    if (nodes_)
    {
        UpdatePresentationLayout();
        judgementView_.OnResize(nodes_->canvas->LogicalSize().width);
    }
}

RhythmTime GameplayPresenter::InitialTimelineTime() const
{
    return gear_.InitialTimelineTime();
}

void GameplayPresenter::Shutdown() noexcept
{
    failView_.Shutdown();
    judgementView_.Shutdown();
    progressView_.Shutdown();
    hpView_.Shutdown();
    statisticsView_.Shutdown();
    gear_.Shutdown();
    preparedImages_ = 0;
    shownAccuracy_.reset();
    nodes_.reset();
    canvasHandle_.Reset();
    // With the Canvas gone, ending the aliases forgets the skin paths they answered, so the next play tries them
    // again, and releases the fallbacks and the placeholder. A read still under way is cancelled with its lease.
    aliases_.clear();
    placeholder_.Reset();
    preparingImages_.clear();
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
    PresentJudgementFeedback(feedback);
    gear_.ApplyFeedback(feedback);
}

void GameplayPresenter::ApplyFeedback(GameplayVisualReset) noexcept
{
    judgementView_.Reset();
    gear_.Reset();
}

void GameplayPresenter::UpdatePresentation(const RhythmTime time, AutomationPlayback &automation)
{
    progressView_.Update(time);
    UpdateAccuracyPresentation();
    statisticsView_.Update(*session_);
#if defined(_DEBUG)
    UpdateDebugPresentation(time);
#endif
    // A failed play's notes stand where they were when it failed: the session has settled every one of them, and the
    // gear would take them all away.
    if (!failView_.Shown())
        gear_.Update(time, automation);
    failView_.Capture(*nodes_->canvas);
}

void GameplayPresenter::PresentFailure(const std::optional<double> seconds)
{
    if (seconds)
        failView_.Present(*seconds);
    else
        failView_.Hide();
}

void GameplayPresenter::UpdateInputPresentation(const PlayKeyState &keys, const double deltaSeconds)
{
    gear_.UpdateInput(keys, deltaSeconds);
}
