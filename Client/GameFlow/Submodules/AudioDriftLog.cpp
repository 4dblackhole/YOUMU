#include "GameFlow/Submodules/AudioDriftLog.h"

#include <cstdlib>
#include <format>

namespace
{
    constexpr double MicrosecondsPerMillisecond = 1'000.0, MicrosecondsPerSecond = 1'000'000.0;
}

void AudioDriftLog::Reset() noexcept
{
    told_ = {};
    awaySince_.reset();
    lines_ = 0;
}

std::optional<std::string> AudioDriftLog::Observe(const std::chrono::microseconds soundAhead, const RhythmTime chart,
                                                  const std::chrono::microseconds clock)
{
    if (std::chrono::abs(soundAhead - told_) < Step)
    {
        awaySince_.reset();
        return std::nullopt;
    }
    if (!awaySince_)
        awaySince_ = clock;
    if (clock - *awaySince_ < Hold || lines_ == MaxLines)
        return std::nullopt;
    told_ = soundAhead;
    awaySince_.reset();
    ++lines_;
    const double milliseconds = static_cast<double>(std::chrono::abs(soundAhead).count()) / MicrosecondsPerMillisecond;
    return std::format("audio drift: music and scheduled sounds are {:.1f} ms {} chart time at {:.3f} s{}", milliseconds,
                       soundAhead.count() < 0 ? "behind" : "ahead of",
                       static_cast<double>(chart.count()) / MicrosecondsPerSecond,
                       lines_ == MaxLines ? "; later drift of this run of the clock is not written" : "");
}
