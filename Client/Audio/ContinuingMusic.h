#pragma once

#include "PhantomCore.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>

// The Music bus a finished play hands on, with the YME effects on it. Over EaseSeconds it brings the song back to its
// original sound: the low-pass cutoff rises to the top of hearing, the high-pass cutoff falls to the bottom, the reverb
// send goes silent (each effect is then bypassed), and the bus volume automation returns to 1. The playback rate is the
// voice's and stays.
class ReleasedMusicBus final
{
  public:
    static constexpr double EaseSeconds = 0.3;
    // Where an eased filter ends before it is bypassed: open (a reverb ends silent, audio_effects::SilentReverbDb).
    static constexpr float OpenLowPassHz = 22'000.0F, OpenHighPassHz = 10.0F;

    struct Effect
    {
        std::unique_ptr<PhantomCore::AudioEffect> effect;
        // The parameter it had (cutoff in Hz, reverb wet level in dB); meaningful only while active.
        float from{};
        // Not bypassed: it changes the sound and eases out.
        bool active{};
    };

    // bus: the play's Music bus, shared with the playback manager while a voice plays through it.
    // automationVolume: the bus volume automation it had (1 without one), times any restart-key fade.
    ReleasedMusicBus(std::shared_ptr<PhantomCore::AudioBus> bus,
                     std::map<PhantomCore::AudioEffectType, Effect> effects, double automationVolume);

    // Advances the ease and applies it.
    void Update(double deltaSeconds);
    // The bus volume is the easing automation times this (the player's music volume, or 1 when the voice takes it).
    void SetPlayerVolume(float volume);
    [[nodiscard]] bool Eased() const noexcept { return progress_ >= 1.0; }
    [[nodiscard]] double AutomationVolume() const noexcept;

  private:
    void Apply();

    // Shared with the playback manager, which keeps the bus of a voice until that voice ends.
    std::shared_ptr<PhantomCore::AudioBus> bus_;
    std::map<PhantomCore::AudioEffectType, Effect> effects_;
    double automationFrom_{1.0};
    // 0 at the hand-over, 1 once eased.
    double progress_{};
    float playerVolume_{1.0F};
};

// Music a finished play leaves playing, carried to the result screen and on to song select (osu! does the same). It
// owns the voice (its id in the shared playback manager), the clip the voice plays, and the Music bus with its
// effects. A value moves from the play session to the game client's PlayResultSlot and on to the song preview; dropping
// it stops the voice.
class ContinuingMusic final
{
  public:
    struct Parts
    {
        // Shared with the engine voice, like a song preview's clip; dropped through AudioSystem::DiscardClip.
        std::shared_ptr<PhantomCore::AudioClip> clip;
        PhantomCore::AudioPlaybackId voice{};
        ReleasedMusicBus bus;
        std::filesystem::path audioPath;
        // The source position at the hand-over, counted on by Update.
        std::uint64_t positionMicroseconds{};
        // Accelerate: source time per second.
        double rate{1.0};
    };

    // playback, audio: the game client's manager and the engine's audio system; both outlive every value (the game
    // client drops its slot before the engine shuts audio down).
    ContinuingMusic(PhantomCore::AudioPlaybackManager &playback, PhantomCore::AudioSystem &audio, Parts parts);
    ContinuingMusic(ContinuingMusic &&other) noexcept;
    // Stops its own voice, then owns other's.
    ContinuingMusic &operator=(ContinuingMusic &&other) noexcept;
    ContinuingMusic(const ContinuingMusic &) = delete;
    ContinuingMusic &operator=(const ContinuingMusic &) = delete;
    ~ContinuingMusic();

    // Eases the bus, applies the player's music volume and counts the position at the rate. False once the voice
    // has played out (the manager dropped it).
    [[nodiscard]] bool Update(double deltaSeconds, float musicVolume);
    [[nodiscard]] std::filesystem::path AudioPath() const;
    [[nodiscard]] std::uint64_t PositionMicroseconds() const noexcept;
    [[nodiscard]] bool Playing() const noexcept;
    // Hands every part to a new owner (the song preview); this value then owns nothing and stops nothing. Empty when it
    // owned nothing already.
    [[nodiscard]] std::optional<Parts> TakeParts() noexcept;

  private:
    // Stops the voice and lets the clip go; afterwards it owns nothing.
    void Stop() noexcept;

    // The game client's and the engine's (see the constructor); borrows, so the value can move.
    PhantomCore::Borrowed<PhantomCore::AudioPlaybackManager> playback_;
    PhantomCore::Borrowed<PhantomCore::AudioSystem> audio_;
    // Empty once taken or moved from.
    std::optional<Parts> parts_;
};
