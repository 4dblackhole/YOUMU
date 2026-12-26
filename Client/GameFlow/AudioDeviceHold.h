#pragma once
#include "PhantomCore.h"

#include <optional>
#include <string>

// Whether the game keeps an audio device it asked for alone (Option.ini Output=WASAPIExclusive), so that a game that
// is not in front does not silence other programs: the device is held while the window is in front, and behind
// another program's window only while a chart plays (Decisions AUDIO-02.11). Letting go keeps the request: the audio
// system plays through the shared output meanwhile (AudioSystem::SetExclusiveOutputHeld).
//
// The game client owns one. The play Scene tells it whether its chart runs; the game client updates it after the
// Scenes. On an audio system that holds no device alone, or with another output asked for, the calls change nothing.
class AudioDeviceHold final
{
  public:
    // How long the window stays behind before the device is let go. Every change opens the device anew, which is a
    // short gap in the sound: a window that is behind for a moment (another program's prompt, a quick look at another
    // window and back) lets go of nothing. Taking the device again does not wait.
    static constexpr double ReleaseDelaySeconds = 0.5;

    // Whether the device is kept: in front always, behind another program's window only while a chart runs.
    [[nodiscard]] static constexpr bool Keeps(const bool inBackground, const bool chartRunning) noexcept
    {
        return !inBackground || chartRunning;
    }

    // The play Scene, after every Update of its own: whether its chart runs now (not loading, not paused, the Scene not
    // left).
    void SetChartRunning(const bool running) noexcept { chartRunning_ = running; }
    [[nodiscard]] bool ChartRunning() const noexcept { return chartRunning_; }

    // Once per Update, after the Scenes. Takes the device again at once when it should be kept, and lets go of it
    // once it has not been for ReleaseDelaySeconds. The audio system's reason when a change failed.
    [[nodiscard]] std::optional<std::string> Update(const PhantomCore::UpdateContext &context)
    {
        const bool keeps = Keeps(context.inBackground, chartRunning_);
        letGoSeconds_ = keeps ? 0.0 : letGoSeconds_ + context.deltaSeconds;
        const bool held = context.audio.ExclusiveOutputHeld();
        if (keeps && !held)
            return context.audio.SetExclusiveOutputHeld(true);
        if (!keeps && held && letGoSeconds_ >= ReleaseDelaySeconds)
            return context.audio.SetExclusiveOutputHeld(false);
        return std::nullopt;
    }

    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    bool chartRunning_{};
    // How long the device has not been to keep, without a break.
    double letGoSeconds_{};
    // Last member, so it is checked first when this object goes: no Borrowed may still point at it.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};
