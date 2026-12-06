#pragma once

#include <cstdint>

// The motion of the corner toasts (osu! style notifications at the bottom-right): each slides in from the right while
// fading in, stays, then fades out in place; the toasts above move when one is added or leaves. Pure time arithmetic,
// so the logic tests check it without a screen.

// Seconds.
struct ToastTiming
{
    static constexpr double Enter = 0.35;
    static constexpr double Hold = 4.0;
    static constexpr double Exit = 0.4;
    // A toast moving to its new place in the stack covers about 95% of the way in this time.
    static constexpr double Shift = 0.25;
};

// What a toast says about the event: its band and icon colour.
enum class ToastTone : std::uint8_t
{
    Success,
    Warning,
    Error,
};

// One toast's life: enter, hold (paused while the pointer is on it), exit, finished.
class ToastTimeline final
{
  public:
    void Advance(double seconds, bool hovered) noexcept;
    // Starts the exit now (a click, or a full stack): it fades from the opacity it has. A running exit keeps going.
    void Dismiss() noexcept;
    // 0..1.
    [[nodiscard]] float Opacity() const noexcept;
    // How far the toast still is to the right of its place, as a fraction of its width (1 at the start, 0 in place).
    [[nodiscard]] float SlideOut() const noexcept;
    [[nodiscard]] bool Exiting() const noexcept { return exiting_; }
    [[nodiscard]] bool Finished() const noexcept;

  private:
    [[nodiscard]] float EnterProgress() const noexcept;

    double entered_{};
    double held_{};
    double exited_{};
    // The opacity the exit fades from (below 1 when dismissed while entering).
    float exitFrom_{1.0F};
    bool exiting_{};
};

// 0..1 -> 0..1, fast at first and slow at the end.
[[nodiscard]] float EaseOutCubic(float progress) noexcept;
// Moves current toward target with an ease-out that covers about 95% of the gap in ToastTiming::Shift.
[[nodiscard]] float ApproachEaseOut(float current, float target, double seconds) noexcept;
