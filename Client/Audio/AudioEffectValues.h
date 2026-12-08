#pragma once

#include "PhantomCore.h"

#include <algorithm>

// How a YME effect value becomes a bus effect's parameter, in one place for the play router and the music it hands on.
namespace audio_effects
{
    // The reverb wet level of a send of 0: silent.
    inline constexpr float SilentReverbDb = -80.0F;

    // The parameter an effect takes: the wet level for the reverb, the cutoff for the filters.
    [[nodiscard]] constexpr PhantomCore::AudioEffectParameter ParameterOf(const PhantomCore::AudioEffectType type) noexcept
    {
        return type == PhantomCore::AudioEffectType::Reverb ? PhantomCore::AudioEffectParameter::WetLevelDb
                                                            : PhantomCore::AudioEffectParameter::CutoffHz;
    }

    // A 0..1 reverb send as a -80..0 dB wet level.
    [[nodiscard]] constexpr float ReverbWetLevelDb(const double send) noexcept
    {
        return static_cast<float>(SilentReverbDb * (1.0 - std::clamp(send, 0.0, 1.0)));
    }

    // An automation value as the effect's parameter: the reverb's send in dB, a filter's cutoff in Hz as written.
    [[nodiscard]] constexpr float ParameterValue(const PhantomCore::AudioEffectType type, const double value) noexcept
    {
        return type == PhantomCore::AudioEffectType::Reverb ? ReverbWetLevelDb(value) : static_cast<float>(value);
    }
} // namespace audio_effects
