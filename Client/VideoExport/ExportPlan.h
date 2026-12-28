#pragma once

#include "Common/RhythmTypes.h"

#include <cstdint>
#include <optional>

// The frames of an exported video, by number: the result picture, a short mix into the play, then the play, and after
// a play that failed its failure. The play's clock starts with the mix.
class ExportPlan final
{
  public:
    static constexpr std::uint32_t FramesPerSecond = 60;
    // The result alone for 0.8 s, mixed into the play for 0.1 s.
    static constexpr std::uint64_t ResultFrames = 48, MixedFrames = 6;

    // length: the play's in chart time; rate: how fast the play runs (Accelerate); afterSeconds: what follows the play
    // in the video's own time (a failure's GameplaySessionController::FailingDuration).
    ExportPlan(const RhythmDuration length, const double rate, const double afterSeconds = 0.0) noexcept
        : playFrames_(static_cast<std::uint64_t>(
                          (std::chrono::duration<double>(length).count() / rate + afterSeconds) * FramesPerSecond) + 1)
    {
    }

    [[nodiscard]] static bool ShowsPlay(const std::uint64_t frame) noexcept { return frame >= ResultFrames; }
    // How much of the play covers the result in a mixed frame; none in the others. The first one already shows some of
    // the play and the last still some of the result.
    [[nodiscard]] static std::optional<float> Mix(const std::uint64_t frame) noexcept
    {
        if (!ShowsPlay(frame) || frame >= ResultFrames + MixedFrames)
            return std::nullopt;
        return static_cast<float>(frame - ResultFrames + 1) / static_cast<float>(MixedFrames + 1);
    }
    // 0..1 for the progress shown while `written` frames are in the file. The play's end can come a frame off this count.
    [[nodiscard]] double Progress(const std::uint64_t written) const noexcept
    {
        const auto total = static_cast<double>(ResultFrames + playFrames_);
        const double share = static_cast<double>(written) / total;
        return share < 1.0 ? share : 1.0;
    }

  private:
    std::uint64_t playFrames_;
};

// The video's bit rate for a picture size: as many bits a pixel as 16 Mbps gives 1920 x 1080 at 60 frames a second.
[[nodiscard]] constexpr std::uint32_t VideoBitsPerSecond(const std::uint32_t width, const std::uint32_t height) noexcept
{
    constexpr std::uint64_t ReferencePixels = 1920ULL * 1080, ReferenceBits = 16'000'000, LowestBits = 4'000'000;
    const std::uint64_t bits = ReferenceBits * width * height / ReferencePixels;
    return static_cast<std::uint32_t>(bits > LowestBits ? bits : LowestBits);
}
