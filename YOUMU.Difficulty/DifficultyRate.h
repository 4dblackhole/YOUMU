#pragma once
#include "Mode/PlayOptions.h"
#include <algorithm>
#include <cmath>
#include <compare>
#include <cstdint>
#include <optional>

// How fast a chart is played where its difficulty is measured: a step of 0.05 within what Accelerate may be (0.50, 0.55 ..
// 2.00). A rate between two steps is not measured; its difficulty is carried over from a step (RateConversion).
class DifficultyRate final
{
  public:
    static constexpr int StepsPerOne = 20;
    static constexpr int MinimumSteps = static_cast<int>(PlayOptions::MinimumAccelerate * StepsPerOne);
    static constexpr int MaximumSteps = static_cast<int>(PlayOptions::MaximumAccelerate * StepsPerOne);

    // The chart as it is, at 1.00.
    constexpr DifficultyRate() noexcept = default;
    // The step nearest to a multiplier; the faster one of two as near.
    [[nodiscard]] static DifficultyRate Nearest(const double multiplier) noexcept
    {
        const double steps = std::floor(multiplier * StepsPerOne + 0.5 + Rounding);
        return DifficultyRate(static_cast<int>(std::clamp<double>(steps, MinimumSteps, MaximumSteps)));
    }
    // The step a file names by Steps(); nothing for a number that is none.
    [[nodiscard]] static std::optional<DifficultyRate> OfSteps(const std::int64_t steps) noexcept
    {
        if (steps < MinimumSteps || steps > MaximumSteps)
            return std::nullopt;
        return DifficultyRate(static_cast<int>(steps));
    }

    [[nodiscard]] constexpr int Steps() const noexcept { return steps_; }
    [[nodiscard]] constexpr double Multiplier() const noexcept { return static_cast<double>(steps_) / StepsPerOne; }
    [[nodiscard]] constexpr bool IsOriginal() const noexcept { return steps_ == StepsPerOne; }
    // Whether this step stands nearer to `wanted` than `other` does; the slower one of two as near.
    [[nodiscard]] constexpr bool IsNearer(const DifficultyRate wanted, const DifficultyRate other) const noexcept
    {
        const int here = Distance(wanted), there = other.Distance(wanted);
        return here < there || (here == there && steps_ < other.steps_);
    }
    // The rounding of a multiplier (1.025 * 20 is a hair under 20.5) that is no difference between two rates.
    static constexpr double Rounding = 1e-9;

    auto operator<=>(const DifficultyRate &) const noexcept = default;

  private:
    explicit constexpr DifficultyRate(const int steps) noexcept : steps_(steps) {}
    [[nodiscard]] constexpr int Distance(const DifficultyRate other) const noexcept
    {
        return steps_ < other.steps_ ? other.steps_ - steps_ : steps_ - other.steps_;
    }

    int steps_{StepsPerOne};
};
