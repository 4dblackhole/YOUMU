#pragma once
#include "PhantomCore.h"
#include <string>

// Stops one playback in cleanup that must not fail (noexcept teardown and slot release). The engine reports a stop
// it could not make through its error text, which this drops: the manager keeps such a voice until it shuts down.
// No memory for that text ends the process (noexcept: std::terminate, then the crash dump).
inline void StopPlayback(PhantomCore::AudioPlaybackManager &playback, const PhantomCore::AudioPlaybackId id) noexcept
{
    static_cast<void>(playback.Stop(id));
}
