#pragma once
#include "GameFlow/PlayInputSource.h"
#include "Mode/Replay/ReplayPlayback.h"
#include <memory>
#include <span>
#include <utility>
#include <vector>

// A recorded play: its own steps at their own times. The player's keys and the frame's clock judge nothing. Its sounds
// are `cues` (ReplayScript::cues); the steps it runs make none.
class ReplayInputSource final : public IPlayInputSource
{
  public:
    ReplayInputSource(ReplayPlayback playback, const PlayEnd end, std::vector<AudioCueRequest> cues) noexcept
        : playback_(std::move(playback)), end_(end), cues_(std::move(cues))
    {
    }
    void Judge(const PlayStretch &stretch, PlaySession &session, IPlayStepReceiver &receiver) override;
    [[nodiscard]] const PlayKeyState &Keys() const noexcept override { return keys_; }
    [[nodiscard]] std::optional<PlayEnd> End() const noexcept override { return end_; }
    [[nodiscard]] std::span<const AudioCueRequest> KnownCues() const noexcept override { return cues_; }
    bool MoveTo(PlaySession &session, RhythmTime time) override;

  private:
    ReplayPlayback playback_;
    PlayEnd end_;
    // Their names are the text of the session this plays, which outlives every play of them.
    std::vector<AudioCueRequest> cues_;
    PlayKeyState keys_;
};

// The input of a play that plays `script`, whose steps and sounds it takes.
[[nodiscard]] inline std::unique_ptr<IPlayInputSource> MakeReplayInput(ReplayScript &script)
{
    return std::make_unique<ReplayInputSource>(ReplayPlayback(std::move(script.steps)),
                                               PlayEnd{script.end, script.endReason, script.failed}, std::move(script.cues));
}
