#pragma once
#include "Common/RhythmTypes.h"
#include <cstddef>
#include <optional>
#include <vector>

// One press of a perfect play: an action and a time. The mode picks the key.
struct PerfectHit
{
    NoteAction action{};
    RhythmTime time{};
};

// How one note is played to 100%. Its rule writes this beside what it accepts, so the two change together.
struct PerfectPlay
{
    // In the order to press them; equal times are pressed one after another.
    std::vector<PerfectHit> hits;
    // For a held note: the last hit stays down while the clock reaches each of these times, and is let go after the last
    // one. The note takes its ticks and ends only as the clock passes, so another note's input of the last time comes
    // after it.
    std::vector<RhythmTime> heldThrough;
    // For a note that no hit ends: the clock must reach this time, after the inputs of that time.
    std::optional<RhythmTime> end;
};

// Hit `index` of `count` spread evenly from begin to end, the first on begin and the last on end to the microsecond; a
// single hit is on begin (user decision).
[[nodiscard]] constexpr RhythmTime EvenHitTime(const RhythmTime begin, const RhythmTime end, const std::size_t count,
                                               const std::size_t index) noexcept
{
    if (count < 2)
        return begin;
    // Multiplied first, so the last hit divides evenly.
    return begin + (end - begin) * static_cast<RhythmTime::rep>(index) / static_cast<RhythmTime::rep>(count - 1);
}
