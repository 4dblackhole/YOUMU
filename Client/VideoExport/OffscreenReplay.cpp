#include "VideoExport/OffscreenReplay.h"

#include "GameFlow/ReplayLaunch.h"
#include "GameFlow/Submodules/ReplayInputSource.h"
#include "GameScene/ResultScene/Submodules/ResultViewFactory.h"
#include "GameScene/RhythmTestScene/Submodules/PlayPresentation.h"
#include "Presentation/UiColors.h"
#include "VideoExport/ExportPlan.h"

#include <algorithm>
#include <utility>

using namespace PhantomCore;

namespace
{
    // The sound moves in tenths of a video frame, so a frame starts on a block and what follows the frames (the chart's
    // filters and reverb) is at most this late. The hits are scheduled to the sample.
    constexpr std::uint32_t BlocksPerFrame = 10;
    constexpr std::uint32_t BlockLength = OffscreenReplay::SoundRate / ExportPlan::FramesPerSecond / BlocksPerFrame;
    static_assert(BlockLength * BlocksPerFrame * ExportPlan::FramesPerSecond == OffscreenReplay::SoundRate);
    constexpr double BlockSeconds = static_cast<double>(BlockLength) / OffscreenReplay::SoundRate;
    constexpr double FrameSeconds = 1.0 / ExportPlan::FramesPerSecond;

    [[nodiscard]] ClearColor Background() noexcept
    {
        const auto color = ui_colors::ClearBackground;
        return {color.red, color.green, color.blue, color.alpha};
    }

    [[nodiscard]] Size PixelsOf(const WindowResolution size) noexcept
    {
        return {static_cast<float>(size.width), static_cast<float>(size.height)};
    }
} // namespace

void OffscreenReplay::SoundRecord::OnMixed(const std::span<const float> mixed, std::uint32_t) noexcept
{
    // No memory here ends the process (noexcept: std::terminate, then the crash dump).
    samples.insert(samples.end(), mixed.begin(), mixed.end());
}

OffscreenReplay::OffscreenReplay(const Parts &parts, const GameplayLaunchRequest &launch, OpenedReplay replay,
                                 const IPlayResult &result, const EngineServices &services, const WindowResolution size)
    : size_(size), renderer_(*services.offscreen),
      services_{services.meshRendering, services.textRendering, services.visual2DRendering, audio_, size_},
      hp_(std::move(replay.script.hp)), start_(replay.script.start), end_(replay.script.end),
      background_(screens_, launch.backgroundPath),
      controller_(launch, playback_, parts.skin, parts.workers, false, std::move(replay.session),
                  MakeReplayInput(replay.script)),
      view_(screens_, parts.texts, parts.skin, parts.theme.Fonts())
{
    controller_.SetMusicLead(ReplayMusicLead(launch, replay.script));
    screens_.Initialize(parts.screens, PixelsOf(size));
    AudioConfig config;
    config.preferredBackend = AudioOutputBackend::Offline;
    config.sampleRate = SoundRate;
    config.dspBufferLength = BlockLength;
    // Falling back would play in real time.
    config.allowNoSoundFallback = false;
    config.mixObserver = &sound_;
    const AudioMiddlewareChoice &middleware = ChoiceOf(parts.middleware);
    failure_ = audio_.Initialize(config, middleware.backend, middleware.clips);
    if (failure_)
        return;
    play_presentation::Configure(view_, launch);
    background_.Initialize(PixelsOf(size));
    CreateResult(result, launch, parts);
}

OffscreenReplay::~OffscreenReplay()
{
    if (result_)
        result_->Shutdown();
    result_.reset();
    view_.Shutdown(); // Release session observers before the session.
    background_.Reset();
    controller_.Shutdown();
    hpGauges_.clear();
    playback_.StopAll();
    screens_.Shutdown();
    audio_.Shutdown();
}

void OffscreenReplay::CreateResult(const IPlayResult &result, const GameplayLaunchRequest &launch, const Parts &parts)
{
    ResultViewContext context{launch.songTitle, launch.patternCreator, false, launch.songArtist};
    context.backgroundPath = launch.backgroundPath;
    context.backgroundOffsetX = launch.backgroundOffsetX;
    context.backgroundOffsetY = launch.backgroundOffsetY;
    context.showsActions = false;
    result_ = CreateResultView(result, screens_, parts.texts, parts.skin, parts.theme, std::move(context));
    result_->Initialize(services_);
    result_->SetVisible(false);
}

bool OffscreenReplay::Prepare()
{
    if (failure_)
        return false;
    if (controller_.AttemptStarted())
        return true;
    if (background_.Update())
        view_.SetBackgroundImage(background_.Image(), background_.ImageSize());
    if (!controller_.PrepareSession())
        return false;
    if (!screenMade_)
    {
        if (!play_presentation::PrepareResources(controller_, background_, view_, services_))
        {
            audio_.Update();
            return false;
        }
        play_presentation::CreateScreen(controller_, view_, hpGauges_, services_);
        // Every picture of the video is whole: the result screen (made with this replay) and whatever the play
        // screen's views leased just now are read here, before the first frame is drawn.
        services_.visual2DRendering.FinishImageLoads();
        // As the replay on screen: earlier when this picture's shape would already show the first note.
        start_ = std::min(start_, view_.InitialTimelineTime());
        controller_.Start(services_, start_);
        view_.SetVisible(false);
        screenMade_ = true;
    }
    // The music finds its place on the engine's worker; the start follows it.
    AdvanceBlock();
    if (controller_.PreparationFailed())
        failure_ = std::string(controller_.ErrorMessage());
    // A video without the music it should have is not what was asked for.
    else if (controller_.MusicWarning())
        failure_ = *controller_.MusicWarning();
    if (!failure_ && controller_.AttemptStarted())
        sound_.samples.clear(); // The video's sound begins here.
    return !failure_ && controller_.AttemptStarted();
}

void OffscreenReplay::AdvanceBlock()
{
    audio_.Update();
    ++blocks_;
    const UpdateContext context{BlockSeconds, static_cast<double>(blocks_) * BlockSeconds, blocks_, noInput_, audio_, {}};
    controller_.Update(context);
    if (screenMade_)
        play_presentation::PresentStep(controller_, view_, BlockSeconds, true);
    playback_.Update();
}

std::span<const float> OffscreenReplay::Advance()
{
    sound_.samples.clear();
    for (std::uint32_t block = 0; block < BlocksPerFrame; ++block)
        AdvanceBlock();
    screens_.Update(FrameSeconds);
    return sound_.samples;
}

VideoPicture OffscreenReplay::DrawResult()
{
    // The accuracy's percent sign finds its place only after the number was drawn once.
    constexpr int Draws = 2;
    VideoPicture picture;
    result_->SetVisible(true);
    for (int draw = 0; draw < Draws; ++draw)
    {
        static_cast<void>(result_->Update(noInput_, 0.0));
        screens_.Update(0.0);
        picture = Draw();
    }
    result_->Shutdown();
    result_.reset();
    view_.SetVisible(true);
    return picture;
}

VideoPicture OffscreenReplay::DrawPlay()
{
    const auto time = controller_.Time();
    view_.UpdateHp(play_presentation::RecordedHpState(hp_, time));
    view_.UpdatePresentation(time, controller_.Automation());
    return Draw();
}

VideoPicture OffscreenReplay::Draw()
{
    return renderer_->RenderImage(size_.ClientSize(), Background(),
                                  [this](const RenderContext &context) { screens_.Render(context); });
}
