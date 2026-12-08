#pragma once
#include "Common/RhythmTypes.h"
#include <cstddef>

enum class PlayControlType
{
    Pause,
    Resume,
    Rewind,
    Retire,
    // SKIP moved the clock forward from a running start to two seconds before a late first note. It neither shows
    // the pause menu nor changes judgements, so it keeps HP and records.
    Skip
};
// The largest PlayControlType; a saved record with a larger value is refused. New types go after it and move it.
inline constexpr PlayControlType LastPlayControlType = PlayControlType::Skip;
// Ordered markers for a future replay view. Chart time can move backwards;
// inputIndex ties each marker to the append-only physical input history.
struct PlayControlEvent
{
    PlayControlType type{};
    RhythmTime from{}, to{};
    std::size_t inputIndex{};
    bool pauseMenuShown{};
};
