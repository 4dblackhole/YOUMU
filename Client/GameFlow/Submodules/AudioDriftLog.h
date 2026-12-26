#pragma once

#include "Common/RhythmTypes.h"

#include <chrono>
#include <optional>
#include <string>

// Tells when the sound of one play has moved away from chart time. Chart time runs on QPC; the music and every
// scheduled sound run on the mixer clock, tied to chart time once, when the play starts or continues. A mixer that
// falls behind (the process stood still and the sound library did not skip) plays everything after it that much
// late. The controller gives the difference at every running update and writes the lines to the game log.
class AudioDriftLog final
{
  public:
    // A line is written when the sound is this far from chart time, and again each time it has moved this far from
    // what the last line told (further away, or back).
    static constexpr std::chrono::microseconds Step{10'000};
    // The difference must stay that far for this long. One clock read that is off is not a drift, and neither is
    // the engine's smoothed clock right after the mixer woke late: it leans on the last two seconds of mixer wakes
    // and can be most of a wake off until that wake has left them.
    static constexpr std::chrono::microseconds Hold{2'500'000};
    // Lines between two starts; the last one says that the rest is left out.
    static constexpr int MaxLines = 8;

    // The clocks were tied anew (a start, Resume, Rewind, a jump): the difference is 0 again.
    void Reset() noexcept;
    // One running update. soundAhead: where the mixer clock says the chart is, minus chart time, in real time
    // (negative: the sound is late). chart: chart time, for the line. clock: the update's QPC time.
    // Returns the line to write, if this update has one.
    [[nodiscard]] std::optional<std::string> Observe(std::chrono::microseconds soundAhead, RhythmTime chart,
                                                     std::chrono::microseconds clock);

  private:
    // What the last line told; 0 before the first.
    std::chrono::microseconds told_{};
    // Since when the difference has been a step away from told_; empty while it is not.
    std::optional<std::chrono::microseconds> awaySince_;
    int lines_{};
};
