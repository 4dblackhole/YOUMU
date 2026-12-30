#pragma once
#include "Common/RhythmTypes.h"
#include <cstddef>
#include <variant>

// The values the pause menu's Resume and Rewind rows show.
struct GameplayPauseChoice
{
    RhythmDuration leadIn{500'000};
    std::size_t measures{4};
};
// What the pause menu asks its scene to do.
struct GameplayPauseCommand final
{
    struct Resume { RhythmDuration leadIn; };
    struct Rewind { std::size_t measures; RhythmDuration leadIn; };
    struct Retry {};
    struct Retire {};
    using Any = std::variant<Resume, Rewind, Retry, Retire>;
};
