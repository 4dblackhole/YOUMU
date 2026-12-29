#pragma once
#include "Common/RhythmTypes.h"
#include "Model/Submodules/TimedChart.h"
#include <optional>
#include <vector>

// A note of a chart as play builds it, without the player's options: what a look at the whole chart needs (the
// difficulty measurement, YOUMU.Difficulty).
struct PlayedNote
{
    RhythmTime time{};
    // The mode's note type, as the pattern keeps it (PatternNote::keyType).
    int keyType{};
    // Where a long note ends; empty for any other note.
    std::optional<RhythmTime> end;
    friend bool operator==(const PlayedNote &, const PlayedNote &) = default;
};

// The notes of a chart read without a player's options, in time order; notes of one time keep the chart's order.
[[nodiscard]] std::vector<PlayedNote> PlayedNotesOf(const TimedChart &chart);
