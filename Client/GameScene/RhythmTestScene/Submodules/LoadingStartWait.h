#pragma once

#include "Common/RhythmTypes.h"
#include "PhantomCore.h"

#include <cstdint>

// When a song's loading screen lets the prepared attempt start (user decisions 2026-11-24 and 2026-12-09):
// - after 1 second without activity: a mouse move, button or wheel, or a key the screen keeps (KeepsWaiting);
// - at once after any other key press (Enter among them), also one pressed before the attempt was ready; a play key
//   always starts, also one the keys that keep the wait would hold (the player bound + to a lane);
// - never while the pointer rests on the plate (or drags its slider) or the game window is not active.
// The second counts from the loading screen's start, so a load that already took that long without activity
// starts as soon as it is ready. After a Retry from the pause menu or the restart key only the plate holds, so a
// quick restart stays quick (a Retry from the result screen opens a new play screen and waits like a first entry).
class LoadingStartWait final
{
  public:
    static constexpr double IdleSeconds = 1.0;
    struct Frame
    {
        double deltaSeconds{};
        bool windowActive{true};
        bool onPlate{}; // The pointer rests on the plate or drags its slider.
    };

    // A new loading screen: the first entry of a song waits for the idle seconds, a Retry does not.
    void Begin(bool idleWait) noexcept;
    // Something took the player away (the pause menu): the idle seconds count again from zero.
    void Interrupt() noexcept;
    // True while the start must wait.
    [[nodiscard]] bool Update(const PhantomCore::InputState &input, const Frame &frame) noexcept;
    // The attempt's play keys (its input mapping); none before the chart is open.
    void SetPlayKeys(const PhysicalKeySet &keys) noexcept { playKeys_ = keys; }
    // A key that does not start the attempt unless it is a play key: Esc (it leaves the loading screen), the local
    // offset's -/+ with their step modifiers, the Debug and game-wide tool keys, and system and device keys (Tab of
    // Alt+Tab, locks, Pause, PrintScreen, the menu key, IME keys, volume, media, browser and launch keys). Pressing
    // one counts as activity instead: the player is doing something else than starting.
    [[nodiscard]] static bool KeepsWaiting(std::uint16_t key) noexcept;

  private:
    [[nodiscard]] bool StartsAttempt(std::uint16_t key) const noexcept;
    [[nodiscard]] bool StartKeyPressed(const PhantomCore::InputState &input) const noexcept;
    [[nodiscard]] bool Activity(const PhantomCore::InputState &input) const noexcept;

    PhysicalKeySet playKeys_;
    double idleSeconds_{};
    bool idleWait_{true};
    bool released_{};
};
