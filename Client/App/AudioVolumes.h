#pragma once

#include <algorithm>

// The player's volume settings in whole percent, saved in Option.ini. Each
// playback path multiplies its own gain by Music() or Effects(); Master scales
// both. The gain is linear in the percentage.
// Master is 0..100%. Music and effects are 0..300%: up to 100% each plays at its own
// percentage; when either is above 100%, both are divided by the larger of the two, so
// the louder one plays at full and the other keeps its ratio to it.
struct AudioVolumes
{
    static constexpr int Maximum = 100;
    static constexpr int LevelMaximum = 300; // Music and effects.
    int master{Maximum}, music{Maximum}, effects{Maximum};

    [[nodiscard]] static constexpr bool IsValidPercent(const int percent) noexcept
    {
        return percent >= 0 && percent <= Maximum;
    }
    [[nodiscard]] static constexpr bool IsValidLevel(const int percent) noexcept
    {
        return percent >= 0 && percent <= LevelMaximum;
    }
    [[nodiscard]] constexpr bool IsValid() const noexcept
    {
        return IsValidPercent(master) && IsValidLevel(music) && IsValidLevel(effects);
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
    // 100%, or the louder of music and effects when it is above 100%.
    [[nodiscard]] constexpr int FullLevel() const noexcept
    {
        return std::max({Maximum, music, effects});
    }
    [[nodiscard]] constexpr float Gain(const int percent) const noexcept
    {
        return static_cast<float>(master) * static_cast<float>(percent) /
               static_cast<float>(Maximum * FullLevel());
    }
};
