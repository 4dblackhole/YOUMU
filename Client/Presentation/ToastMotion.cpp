#include "Presentation/ToastMotion.h"

#include <algorithm>
#include <cmath>

namespace
{
    // exp(-3) leaves 5% of the gap after three time constants.
    constexpr double ShiftTimeConstant = ToastTiming::Shift / 3.0;
    // A gap smaller than this (canvas units) is closed at once.
    constexpr float SnapDistance = 0.01F;
} // namespace

float EaseOutCubic(const float progress) noexcept
{
    const float rest = 1.0F - std::clamp(progress, 0.0F, 1.0F);
    return 1.0F - rest * rest * rest;
}

float ApproachEaseOut(const float current, const float target, const double seconds) noexcept
{
    const auto kept = static_cast<float>(std::exp(-std::max(seconds, 0.0) / ShiftTimeConstant));
    const float next = target + (current - target) * kept;
    return std::abs(next - target) < SnapDistance ? target : next;
}

void ToastTimeline::Advance(const double seconds, const bool hovered) noexcept
{
    double left = std::max(seconds, 0.0);
    if (exiting_)
    {
        exited_ += left;
        return;
    }
    // Each phase ends exactly at its length, so the time past it carries into the next without rounding drift.
    const double toEnter = ToastTiming::Enter - entered_;
    if (left <= toEnter)
    {
        entered_ += left;
        return;
    }
    entered_ = ToastTiming::Enter;
    left -= toEnter;
    if (hovered)
        return;
    const double toHold = ToastTiming::Hold - held_;
    if (left < toHold)
    {
        held_ += left;
        return;
    }
    held_ = ToastTiming::Hold;
    exiting_ = true;
    exited_ = left - toHold;
}

void ToastTimeline::Dismiss() noexcept
{
    if (exiting_)
        return;
    exitFrom_ = Opacity();
    exiting_ = true;
}

float ToastTimeline::EnterProgress() const noexcept
{
    return static_cast<float>(entered_ / ToastTiming::Enter);
}

float ToastTimeline::Opacity() const noexcept
{
    if (!exiting_)
        return EaseOutCubic(EnterProgress());
    const auto faded = static_cast<float>(std::min(exited_ / ToastTiming::Exit, 1.0));
    return exitFrom_ * (1.0F - faded);
}

float ToastTimeline::SlideOut() const noexcept
{
    return 1.0F - EaseOutCubic(EnterProgress());
}

bool ToastTimeline::Finished() const noexcept
{
    return exiting_ && exited_ >= ToastTiming::Exit;
}
