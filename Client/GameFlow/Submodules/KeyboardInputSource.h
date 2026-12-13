#pragma once
#include "GameFlow/PlayInputSource.h"

// The player's keys: Raw Input edges at their own QPC time, and the keys held.
class KeyboardInputSource final : public IPlayInputSource
{
  public:
    void Judge(const PlayStretch &stretch, PlaySession &session, IPlayStepReceiver &receiver) override;
    [[nodiscard]] const PlayKeyState &Keys() const noexcept override { return keys_; }

  private:
    PlayKeyState keys_;
};
