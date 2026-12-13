#pragma once
#include "Common/RhythmTypes.h"

#include <algorithm>
#include <optional>
#include <string_view>

// The times between the replay bar's two ends. A play starts before the chart's 0 (its lead-in), so start can be
// negative. Without a way between them nothing can be sought.
struct ReplaySpan
{
    RhythmTime start{}, end{};

    [[nodiscard]] bool Empty() const noexcept { return end <= start; }
    // Where time is between the ends, 0 to 1; times past an end are at that end.
    [[nodiscard]] double ShareOf(const RhythmTime time) const noexcept
    {
        if (Empty())
            return 0.0;
        const auto way = static_cast<double>((end - start).count());
        return std::clamp(static_cast<double>((time - start).count()) / way, 0.0, 1.0);
    }
    [[nodiscard]] bool operator==(const ReplaySpan &) const = default;
};

// What the replay's controls show in this frame. They know no clock, session or music: the scene tells them.
struct ReplayControlsState
{
    // After a seek command the next Update's time is the sought one, also while the music is still being prepared, so
    // quick presses of the 5 second keys add up.
    RhythmTime time{};
    // The bar's ends: where the attempt started and where it ended.
    ReplaySpan span;
    // What the user wants, not whether the clock runs: it stays true while the music is prepared after a seek.
    bool playing{};
    double speed{1.0}; // The replay's own, beside Accelerate: 1.00 is the original play's pace.
    // What plays, at the top left (the text table's Replay.tag or Replay.autoPlay).
    std::wstring_view tag;
};

// What the user asked for in one Update; several can come together.
struct ReplayCommands
{
    std::optional<bool> play; // true to play, false to stop.
    std::optional<RhythmTime> seek; // Within the span.
    std::optional<double> speed;
    bool back{};
};

// The playback speeds and the length of one jump.
namespace replay_controls
{
    inline constexpr double MinimumSpeed = 0.25, MaximumSpeed = 2.0, SpeedStep = 0.25, NormalSpeed = 1.0;
    inline constexpr RhythmDuration JumpLength{5'000'000};
} // namespace replay_controls
