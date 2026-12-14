#pragma once
#include <algorithm>
#include <cmath>

// How visible a short notice is: whole from the moment it starts, for holdSeconds, then fading away evenly over
// fadeSeconds. Pure time arithmetic; whoever draws the notice advances it and hides the notice once it is over.
class NoticeFade final
{
  public:
    constexpr NoticeFade(const double holdSeconds, const double fadeSeconds) noexcept
        : hold_(holdSeconds), fade_(fadeSeconds)
    {
    }
    constexpr void Restart() noexcept { elapsed_ = 0.0; }
    void Advance(const double seconds) noexcept
    {
        if (std::isfinite(seconds))
            elapsed_ += std::max(seconds, 0.0);
    }
    // 1 while it holds, 0 once it is over.
    [[nodiscard]] constexpr float Opacity() const noexcept
    {
        return static_cast<float>(1.0 - std::clamp((elapsed_ - hold_) / fade_, 0.0, 1.0));
    }
    [[nodiscard]] constexpr bool Over() const noexcept { return elapsed_ >= hold_ + fade_; }

  private:
    const double hold_, fade_;
    double elapsed_{};
};
