#pragma once
#include "Common/RhythmTypes.h"
#include <optional>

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
