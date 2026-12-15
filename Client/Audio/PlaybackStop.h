#pragma once
#include "PhantomCore.h"
#include <string>

// Stops one playback in cleanup that must not fail (noexcept teardown and slot release). The engine reports a stop
// it could not make through its error text, which this drops: the manager keeps such a voice until it shuts down.
inline void StopPlayback(PhantomCore::AudioPlaybackManager &playback, const PhantomCore::AudioPlaybackId id) noexcept
{
    try
    {
        std::string ignoredError;
        static_cast<void>(playback.Stop(id, ignoredError));
    }
    catch (...) // style-allow(catch): the engine's error text may fail to allocate; the cleanup goes on.
    {
    }
}
