#pragma once

#include <algorithm>

// The player's volume settings in whole percent, saved in Option.ini. Each
// playback path multiplies its own gain by Music() or Effects(); Master scales
// both. The gain is linear in the percentage.
// Master goes from 0 to MasterMaximum, music and effects from 0 to LevelMaximum. Up to
// Unity each plays at its own percentage; when music or effects is above it, both are
// divided by the larger of the two, so the louder one plays at full and the other keeps
// its ratio to it.
struct AudioVolumes
{
    // One volume of the three, named by its member (&AudioVolumes::music).
    using Channel = int AudioVolumes::*;
    static constexpr int MasterMaximum = 100;
    static constexpr int LevelMaximum = 200; // Music and effects.
    // The percentage that plays at gain 1.
    static constexpr int Unity = 100;
    int master{Unity}, music{Unity}, effects{Unity};

    // The top of a channel's range; every range starts at 0.
    [[nodiscard]] static constexpr int MaximumOf(const Channel channel) noexcept
    {
        return channel == &AudioVolumes::master ? MasterMaximum : LevelMaximum;
    }
    [[nodiscard]] constexpr bool IsValid() const noexcept
    {
        return InRange(&AudioVolumes::master) && InRange(&AudioVolumes::music) && InRange(&AudioVolumes::effects);
    }
    // Song audio: gameplay music, song select preview, the title player and the editor's music.
    [[nodiscard]] constexpr float Music() const noexcept
    {
        return Gain(music);
    }
    // Every other sound: hit sounds, ticks, input feedback and the metronome.
    [[nodiscard]] constexpr float Effects() const noexcept
    {
        return Gain(effects);
    }
    friend constexpr bool operator==(const AudioVolumes &, const AudioVolumes &) = default;

  private:
    [[nodiscard]] constexpr bool InRange(const Channel channel) const noexcept
    {
        return this->*channel >= 0 && this->*channel <= MaximumOf(channel);
    }
    // Unity, or the louder of music and effects when it is above Unity.
    [[nodiscard]] constexpr int FullLevel() const noexcept
    {
        return std::max({Unity, music, effects});
    }
    [[nodiscard]] constexpr float Gain(const int percent) const noexcept
    {
        return static_cast<float>(master) * static_cast<float>(percent) /
               static_cast<float>(Unity * FullLevel());
    }
};
