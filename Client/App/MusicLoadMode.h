#pragma once
#include "App/MusicLoading.h"
#include "PhantomCore.h"

// The engine's load mode for the player's choice.
[[nodiscard]] constexpr PhantomCore::AudioLoadMode MusicLoadMode(const MusicLoading loading) noexcept
{
    return loading == MusicLoading::DoubleBuffer ? PhantomCore::AudioLoadMode::StreamAsyncBuffered
                                                 : PhantomCore::AudioLoadMode::StreamAsyncAccurate;
}
