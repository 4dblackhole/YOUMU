#include "Time/RhythmTimer.h"
#include "Contract/ContractFailure.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <limits>

void RhythmTimer::Start(
    const std::int64_t performanceCounterTicks,
    const std::int64_t performanceCounterFrequency,
    const RhythmTime timelinePosition,
    const double playbackRate)
{
    if (!(playbackRate >= MinimumPlaybackRate && playbackRate <= MaximumPlaybackRate))
        FailContract("Playback rate must be 0.125..4.0.");
    playbackRate_ = playbackRate;
    counterFrequency_ = std::max<std::int64_t>(
        performanceCounterFrequency,
        1);
    counterAnchor_ = performanceCounterTicks;
    timelineAnchor_ = timelinePosition;
    state_ = State::Running;
}

void RhythmTimer::Stop() noexcept
{
    state_ = State::Stopped;
    timelineAnchor_ = RhythmTime::zero();
    counterAnchor_ = 0;
}

void RhythmTimer::Pause(const std::int64_t performanceCounterTicks)
{
    if (state_ != State::Running)
    {
        return;
    }
    timelineAnchor_ = Now(performanceCounterTicks);
    counterAnchor_ = performanceCounterTicks;
    state_ = State::Paused;
}

void RhythmTimer::Resume(const std::int64_t performanceCounterTicks)
{
    if (state_ != State::Paused)
    {
        return;
    }
    counterAnchor_ = performanceCounterTicks;
    state_ = State::Running;
}

void RhythmTimer::Seek(
    const RhythmTime timelinePosition,
    const std::int64_t performanceCounterTicks) noexcept
{
    timelineAnchor_ = timelinePosition;
    counterAnchor_ = performanceCounterTicks;
}

void RhythmTimer::ShiftTimeline(const RhythmDuration delta) noexcept
{
    timelineAnchor_ += delta;
    if (dspAnchor_)
    {
        dspAnchor_->timelinePosition += delta;
    }
}

RhythmTimer::State RhythmTimer::CurrentState() const noexcept
{
    return state_;
}

RhythmTime RhythmTimer::Now(
    const std::int64_t performanceCounterTicks) const noexcept
{
    if (state_ == State::Stopped)
    {
        return RhythmTime::zero();
    }
    if (state_ == State::Paused)
    {
        return timelineAnchor_;
    }
    return timelineAnchor_ + ElapsedSinceAnchor(performanceCounterTicks);
}

void RhythmTimer::AnchorDspClock(
    const RhythmTime timelinePosition,
    const std::uint64_t dspClock,
    const int sampleRate) noexcept
{
    if (sampleRate <= 0)
    {
        dspAnchor_.reset();
        return;
    }
    dspAnchor_ = DspAnchor{timelinePosition, dspClock, sampleRate};
}

bool RhythmTimer::HasDspAnchor() const noexcept
{
    return dspAnchor_.has_value();
}

std::uint64_t RhythmTimer::ToDspClock(
    const RhythmTime timelinePosition) const noexcept
{
    if (!dspAnchor_)
    {
        return 0;
    }
    const DspAnchor& anchor = *dspAnchor_;

    const long double samples =
        static_cast<long double>(
            (timelinePosition - anchor.timelinePosition).count()) *
        static_cast<long double>(anchor.sampleRate) / (1'000'000.0L * playbackRate_);
    if (samples < 0.0L &&
        static_cast<long double>(anchor.clock) < -samples)
    {
        return 0;
    }
    const long double clock =
        static_cast<long double>(anchor.clock) + samples;
    return static_cast<std::uint64_t>(std::clamp<long double>(
        clock,
        0.0L,
        static_cast<long double>(
            std::numeric_limits<std::uint64_t>::max())));
}

RhythmTime RhythmTimer::FromDspClock(
    const std::uint64_t dspClock) const noexcept
{
    if (!dspAnchor_)
    {
        return RhythmTime::zero();
    }
    const DspAnchor& anchor = *dspAnchor_;
    const long double sampleDelta =
        static_cast<long double>(dspClock) -
        static_cast<long double>(anchor.clock);
    const auto microseconds = static_cast<RhythmTime::rep>(
        sampleDelta * 1'000'000.0L * playbackRate_ /
        static_cast<long double>(anchor.sampleRate));
    return anchor.timelinePosition + RhythmTime{microseconds};
}

RhythmDuration RhythmTimer::ElapsedSinceAnchor(
    const std::int64_t performanceCounterTicks) const noexcept
{
    if (counterFrequency_ <= 0)
    {
        return RhythmDuration::zero();
    }
    const long double seconds =
        static_cast<long double>(
            performanceCounterTicks - counterAnchor_) /
        static_cast<long double>(counterFrequency_);
    return RhythmDuration{static_cast<RhythmDuration::rep>(
        seconds * 1'000'000.0L * playbackRate_)};
}
