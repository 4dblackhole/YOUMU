#pragma once

#include "GameFlow/GameplayLaunchRequest.h"
#include "PhantomCore.h"
#include "Records/RecordReplayCheck.h"
#include "VideoExport/ExportedPlay.h"
#include "VideoExport/ExportPlan.h"
#include "VideoExport/OffscreenReplay.h"

#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <variant>

// How an export ended: the file it saved, or why there is none (UTF-8, or the failed step of the writer).
struct ReplayExportSaved
{
    std::filesystem::path path;
};
struct ReplayExportFailed
{
    std::variant<ReplayProblem, std::string, PhantomCore::VideoFileResult> cause;
};
using ReplayExportEnd = std::variant<ReplayExportSaved, ReplayExportFailed>;

// Makes an MP4 of a play and its result beside the running game: a worker opens the play, and then each Update draws
// and mixes a few frames in the time it may take while the file is written on a thread of its own. Letting it go
// before its end removes the unfinished file.
class ReplayExport final
{
  public:
    // What an export needs besides the engine and the play.
    struct Source
    {
        OffscreenReplay::Parts parts;
        GameplayLaunchRequest launch;
        std::filesystem::path localOffsets; // The local offset file (GameDataPaths.h).
        std::filesystem::path folder;       // Where the video goes.
    };

    // The picture has the window's size of now. services: the engine's, which outlives every Scene.
    ReplayExport(Source source, std::unique_ptr<IExportedPlay> play, const PhantomCore::EngineServices &services);
    ~ReplayExport();
    ReplayExport(const ReplayExport &) = delete;
    ReplayExport &operator=(const ReplayExport &) = delete;

    // Works for a few milliseconds. The end once, when there is one; the export is over then.
    [[nodiscard]] std::optional<ReplayExportEnd> Update();
    // Stops, and gives back the engine's off-screen target at once. Without it the target stays for the next export.
    void Cancel();
    [[nodiscard]] const std::filesystem::path &Folder() const noexcept { return source_.folder; }
    // 0..1 of the video written.
    [[nodiscard]] double Progress() const noexcept;

  private:
    // A drawn frame whose picture the GPU may still be making.
    struct DrawnFrame
    {
        PhantomCore::VideoPicture picture;
        std::optional<float> share; // Mixed over the result picture.
    };

    // Each step returns the end when it finds one.
    [[nodiscard]] std::optional<ReplayExportEnd> Open();
    [[nodiscard]] std::optional<ReplayExportEnd> Prepare();
    [[nodiscard]] std::optional<ReplayExportEnd> WriteFrames();
    void WriteNextFrame();
    // Hands the pictures that are finished to the file, in order.
    void HandOverFinished();
    void HandOver(DrawnFrame frame);
    void EndVideo();

    const Source source_;
    const std::unique_ptr<IExportedPlay> play_;
    PhantomCore::Borrowed<const PhantomCore::EngineServices> services_;
    const PhantomCore::WindowResolution size_;
    bool opening_{true};
    std::unique_ptr<OffscreenReplay> replay_; // From the opened replay until the last frame.
    std::optional<ExportPlan> plan_;          // From the prepared play on.
    std::filesystem::path path_;
    PhantomCore::VideoPicture resultPicture_;
    std::deque<DrawnFrame> drawn_;
    std::uint64_t frame_{};
    // Declared last: it stops the file before the pictures go.
    std::unique_ptr<PhantomCore::VideoFileWriter> writer_;
};
