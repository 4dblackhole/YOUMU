#pragma once
#include "GameFlow/PlayInputSource.h"
#include "Mode/Replay/ReplayPlayback.h"

// A recorded play: its own steps at their own times. The player's keys and the frame's clock judge nothing.
class ReplayInputSource final : public IPlayInputSource
{
  public:
    ReplayInputSource(ReplayPlayback playback, const PlayEnd end) noexcept
        : playback_(std::move(playback)), end_(end)
    {
    }
    void Judge(const PlayStretch &stretch, PlaySession &session, IPlayStepReceiver &receiver) override;
    [[nodiscard]] const PlayKeyState &Keys() const noexcept override { return keys_; }
    [[nodiscard]] std::optional<PlayEnd> End() const noexcept override { return end_; }
    bool MoveTo(PlaySession &session, RhythmTime time) override;

  private:
    ReplayPlayback playback_;
    PlayEnd end_;
    PlayKeyState keys_;
};
