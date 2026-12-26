#pragma once

#include "Common/RhythmTypes.h"

#include <algorithm>
#include <cstddef>
#include <functional>

// Walks a list of sounds whose times are known beforehand (metronome beats, a recorded play's hit sounds), so each is
// scheduled on the mixer's clock once, Horizon of real time before it is heard. The list is sorted by time and stays
// the owner's: every call takes it, with `timeOf` naming an item's time.
class TimelineCursor final
{
  public:
    // A game that stops for less than this still sounds every beat and hit at its time.
    static constexpr RhythmDuration Horizon{500'000};

    // The next item to schedule is the first at or after `time`.
    template <class Items, class TimeOf>
    void Seek(const Items &items, const TimeOf timeOf, const RhythmTime time) noexcept
    {
        next_ = static_cast<std::size_t>(std::ranges::lower_bound(items, time, {}, timeOf) - std::ranges::begin(items));
    }

    // Gives `schedule` every item not given yet up to Horizon after `time`, in chart time that runs `playbackRate`
    // times as fast as the real one. Items already in the past are dropped: a long stop is no burst of late sounds.
    template <class Items, class TimeOf, class Schedule>
    void Advance(const Items &items, const TimeOf timeOf, const RhythmTime time, const double playbackRate,
                 const Schedule &schedule)
    {
        const auto ahead = static_cast<double>(Horizon.count()) * playbackRate;
        const RhythmTime until = time + RhythmDuration{static_cast<RhythmDuration::rep>(ahead)};
        for (; next_ < std::ranges::size(items); ++next_)
        {
            const auto &item = std::ranges::begin(items)[static_cast<std::ptrdiff_t>(next_)];
            const RhythmTime at = std::invoke(timeOf, item);
            if (at > until)
                return;
            if (at >= time)
                schedule(item);
        }
    }

  private:
    std::size_t next_{};
};
