#include "VideoExport/ReplayExport.h"

#include "Records/LocalOffsetStore.h"
#include "Screenshots/ScreenshotNaming.h"
#include "VideoExport/VideoNaming.h"

#include <array>
#include <chrono>
#include <utility>

using namespace PhantomCore;

namespace
{
    // The time one Update may take for the export; the game draws its own frames in between.
    constexpr std::chrono::milliseconds WorkSlice{5};
    // The sound of a frame that shows only the result.
    constexpr std::array<float, OffscreenReplay::SoundRate / ExportPlan::FramesPerSecond * 2> Silence{};

    // The launch the video plays with: the offsets of now as a replay on screen, all of the music decoded beforehand
    // (the video runs faster than the double buffer refills), and the music and effects at their set ratio but full
    // master volume, which only says how loud the player's speakers are.
    [[nodiscard]] GameplayLaunchRequest VideoLaunch(const ReplayExport::Source &source)
    {
        GameplayLaunchRequest launch = source.launch;
        launch.localOffsetMs = LocalOffsetStore(source.localOffsets).Get(launch.Chart());
        launch.musicLoading = MusicLoading::WholeFile;
        launch.volumes.master = AudioVolumes::MasterMaximum;
        return launch;
    }

    [[nodiscard]] bool IsFinished(const VideoPicture &picture)
    {
        return picture.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }
} // namespace

ReplayExport::ReplayExport(Source source, std::unique_ptr<IExportedPlay> play, const EngineServices &services)
    : source_(std::move(source)), play_(std::move(play)), services_(services), size_(services.window->ClientSize())
{
}

ReplayExport::~ReplayExport()
{
    play_->Cancel();
}

void ReplayExport::Cancel()
{
    play_->Cancel();
    writer_.reset();
    drawn_.clear();
    if (std::exchange(replay_, nullptr))
        services_->offscreen->Finish();
}

double ReplayExport::Progress() const noexcept
{
    return writer_ && plan_ ? plan_->Progress(writer_->WrittenFrames()) : 0.0;
}

std::optional<ReplayExportEnd> ReplayExport::Update()
{
    if (opening_)
        return Open();
    if (writer_)
        return WriteFrames();
    return Prepare();
}

std::optional<ReplayExportEnd> ReplayExport::Open()
{
    auto opened = play_->Poll();
    if (!opened)
        return std::nullopt;
    if (const auto *const problem = std::get_if<ReplayProblem>(&*opened))
        return ReplayExportFailed{*problem};
    if (auto *const problem = std::get_if<std::string>(&*opened))
        return ReplayExportFailed{std::move(*problem)};
    replay_ = std::make_unique<OffscreenReplay>(source_.parts, VideoLaunch(source_),
                                                std::get<OpenedReplay>(std::move(*opened)), play_->Result(), *services_,
                                                size_);
    opening_ = false;
    return std::nullopt;
}

std::optional<ReplayExportEnd> ReplayExport::Prepare()
{
    const bool ready = replay_->Prepare();
    if (replay_->Failure())
        return ReplayExportFailed{*replay_->Failure()};
    if (!ready)
        return std::nullopt;
    plan_.emplace(replay_->Length(), replay_->Rate(), replay_->SecondsAfterPlay());
    resultPicture_ = replay_->DrawResult();
    // It stands in many frames before the next one is drawn, so it is completed now.
    services_->offscreen->Finish();
    path_ = NextVideoPath(source_.folder, source_.launch.songTitle, source_.launch.patternTitle, LocalScreenshotTime());
    VideoFileSettings settings;
    settings.path = path_;
    settings.size = size_;
    settings.framesPerSecond = ExportPlan::FramesPerSecond;
    settings.videoBitsPerSecond = VideoBitsPerSecond(size_.width, size_.height);
    settings.soundSampleRate = OffscreenReplay::SoundRate;
    writer_ = std::make_unique<VideoFileWriter>(std::move(settings));
    return std::nullopt;
}

std::optional<ReplayExportEnd> ReplayExport::WriteFrames()
{
    if (const auto ended = writer_->Result())
    {
        if (ended->outcome == VideoFileOutcome::Saved)
            return ReplayExportSaved{path_};
        return ReplayExportFailed{*ended};
    }
    const auto until = std::chrono::steady_clock::now() + WorkSlice;
    while (replay_ && std::chrono::steady_clock::now() < until)
    {
        HandOverFinished();
        // The file writer is behind: the next Update goes on.
        if (!writer_->TakesFrame())
            return std::nullopt;
        if (replay_->Ended())
            EndVideo();
        else
            WriteNextFrame();
    }
    return std::nullopt;
}

void ReplayExport::WriteNextFrame()
{
    if (!ExportPlan::ShowsPlay(frame_))
    {
        writer_->AddSound(Silence);
        drawn_.push_back({resultPicture_, std::nullopt});
    }
    else
    {
        drawn_.push_back({replay_->DrawPlay(), ExportPlan::Mix(frame_)});
        writer_->AddSound(replay_->Advance());
    }
    ++frame_;
}

void ReplayExport::HandOverFinished()
{
    while (!drawn_.empty() && writer_->TakesFrame() && IsFinished(drawn_.front().picture))
    {
        HandOver(std::move(drawn_.front()));
        drawn_.pop_front();
    }
}

void ReplayExport::HandOver(DrawnFrame frame)
{
    if (frame.share)
        writer_->AddMixedFrame(resultPicture_, std::move(frame.picture), *frame.share);
    else
        writer_->AddFrame(std::move(frame.picture));
}

void ReplayExport::EndVideo()
{
    // Finish completes the last pictures: the few the GPU still had, which may stand past the writer's limit.
    services_->offscreen->Finish();
    for (DrawnFrame &frame : drawn_)
        HandOver(std::move(frame));
    drawn_.clear();
    writer_->End();
    replay_.reset();
}
