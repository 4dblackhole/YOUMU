#pragma once
#include "PhantomCore.h"
#include "Modes/IEditorAudioSource.h"
#include "Time/RhythmTimer.h"
#include <algorithm>
#include <optional>
#include <string>
#include <variant>

// Editor-only transport/audio owner. Sources and cues come from the mode;
// no chart parsing, document mutation, or screen nodes live here.
// The transport calls return why they could not act (a rate out of range, an audio backend failure) and Update
// keeps a failure in Error() after it pauses; only real exceptions from the engine still throw.
class EditorPlayback final
{
  public:
    static constexpr double MinimumRate = .25, MaximumRate = 2.0;
    // A native failure while playing pauses before it returns; the rate stays the last one applied.
    [[nodiscard]] std::optional<EditorMessage> SetRate(double rate);
    double Rate() const noexcept
    {
        return rate_;
    }
    ~EditorPlayback()
    {
        Shutdown();
    }
    void Initialize(PhantomCore::AudioSystem &audio) noexcept
    {
        audio_ = PhantomCore::Borrowed<PhantomCore::AudioSystem>(audio);
    }
    // The player's volume at editor entry: music for the song, effects for hit sounds and the metronome.
    void SetVolumes(float music, float effects) noexcept
    {
        musicVolume_ = std::max(music, 0.0F);
        effectsVolume_ = std::max(effects, 0.0F);
    }
    // How music loaded from now on is loaded (MusicLoadMode of the player's option).
    void SetMusicMode(const PhantomCore::AudioLoadMode mode) noexcept { musicMode_ = mode; }
    [[nodiscard]] std::optional<EditorMessage> Toggle();
    void Pause() noexcept;
    [[nodiscard]] std::optional<EditorMessage> Seek(RhythmTime time);
    void Update(const std::map<std::string, std::filesystem::path> &files, std::uint64_t filesRevision,
                const std::vector<AudioMarker> &markers, std::uint64_t documentRevision,
                RhythmTime chartEnd);
    void Shutdown() noexcept;
    [[nodiscard]] bool Active() const noexcept
    {
        return wanted_;
    }
    [[nodiscard]] RhythmTime Position() const noexcept
    {
        return position_;
    }
    [[nodiscard]] std::optional<RhythmTime> MusicDuration() const noexcept
    {
        return musicDuration_;
    }
    // What stopped playback, until it starts again; none while nothing failed.
    [[nodiscard]] const std::optional<EditorMessage> &Error() const noexcept
    {
        return error_;
    }
    // Why playback goes on without the Music file (it did not load, decode or start); the hit sounds still play on
    // the same clock. Reset when the files change.
    [[nodiscard]] const std::optional<EditorMessage> &MusicWarning() const noexcept
    {
        return musicWarning_;
    }
    // The music of these files was let go (MusicWarning); false for other files, which playback has not read yet.
    [[nodiscard]] bool DroppedMusicOf(const std::uint64_t filesRevision) const noexcept
    {
        return musicWarning_.has_value() && filesRevision_ == filesRevision;
    }

  private:
    struct SoundTrack
    {
        // Shared with voices_, which holds the clip of every voice it plays (AudioPlaybackManager::Play).
        std::shared_ptr<PhantomCore::AudioClip> clip;
        std::vector<RhythmTime> times;
        std::size_t cursor{};
        // Empty while this track has no voice in voices_.
        std::optional<PhantomCore::AudioPlaybackId> voice;
        std::optional<std::uint64_t> scheduledDspClock;
    };
    // Where a started playback is anchored: the source position it started from and the DSP clock it maps to.
    struct PlaybackAnchor
    {
        RhythmTime startPosition{};
        std::uint64_t dspClock{};
    };
    // The steps of one Update; each returns why it stopped, or nothing.
    [[nodiscard]] std::optional<EditorMessage> Advance(const std::map<std::string, std::filesystem::path> &files,
                                                       std::uint64_t filesRevision,
                                                       const std::vector<AudioMarker> &markers,
                                                       std::uint64_t documentRevision, RhythmTime chartEnd);
    [[nodiscard]] std::optional<EditorMessage> LoadSources(const std::map<std::string, std::filesystem::path> &files,
                                                           std::uint64_t revision);
    [[nodiscard]] std::optional<EditorMessage> UpdateCues(const std::vector<AudioMarker> &markers,
                                                          std::uint64_t revision);
    [[nodiscard]] std::optional<EditorMessage> PrimeMusic();
    // Whether playback started (false: the music is still preparing), or why it could not.
    [[nodiscard]] std::variant<bool, EditorMessage> BeginPreparedPlayback();
    void UpdatePosition();
    [[nodiscard]] RhythmTime PositionAtDsp(const PlaybackAnchor &, std::uint64_t dspClock) const noexcept;
    [[nodiscard]] std::uint64_t DspClockAt(const PlaybackAnchor &, RhythmTime time) const noexcept;
    // SetRate while playing: re-anchors at the current source position and retimes the voices.
    [[nodiscard]] std::optional<EditorMessage> Retime(double rate);
    [[nodiscard]] std::optional<EditorMessage> AdjustTrackRates(double rate, std::uint64_t mixedDspClock);
    [[nodiscard]] std::optional<EditorMessage> ScheduleHitSounds();
    void StopVoices() noexcept;
    [[nodiscard]] std::optional<EditorMessage> PauseVoices();
    void ClearSources() noexcept;
    // Readies the paused music voice at the position: true when ready, false while the clip loads, or why the music
    // cannot play.
    [[nodiscard]] std::variant<bool, EditorMessage> PrepareMusicVoice();
    // Stops and discards the music and keeps the first reason as MusicWarning; playback goes on without it.
    void DropMusic(EditorMessage reason);
    // The music voice covers the position, so it sounds when the transport starts.
    [[nodiscard]] bool MusicSounds() const noexcept
    {
        return musicVoice_ && position_ < musicDuration_.value_or(RhythmTime{});
    }
    // Seeks the paused music voice to the position: true when it is prepared, false while it seeks, or why not.
    [[nodiscard]] std::variant<bool, EditorMessage> PositionMusicVoice();
    // Unpauses the music voice so it sounds from the anchor; why it cannot.
    [[nodiscard]] std::optional<EditorMessage> StartMusicVoice(const PlaybackAnchor &anchor);

    // The engine's (EngineServices), lent by Initialize; the editor Scene calls Shutdown, which clears it, before the
    // engine shuts its services down. Empty before Initialize and after Shutdown.
    PhantomCore::Borrowed<PhantomCore::AudioSystem> audio_;
    PhantomCore::AudioPlaybackManager voices_;
    // Shared with voices_ while the music voice plays; ClearSources hands it to AudioSystem::DiscardClip, which keeps
    // a clip still loading until its native I/O settles.
    std::shared_ptr<PhantomCore::AudioClip> music_;
    // Empty while no music voice is prepared or playing.
    std::optional<PhantomCore::AudioPlaybackId> musicVoice_;
    std::map<std::filesystem::path, SoundTrack> tracks_;
    std::map<std::string, std::filesystem::path> soundPaths_;
    std::optional<std::uint64_t> filesRevision_, cueRevision_;
    std::optional<RhythmTime> musicDuration_;
    RhythmTimer clock_;
    RhythmTime position_{}, end_{};
    // Set while the transport runs (from BeginPreparedPlayback until a pause or stop).
    std::optional<PlaybackAnchor> anchor_;
    double rate_{1};
    float musicVolume_{1}, effectsVolume_{1};
    PhantomCore::AudioLoadMode musicMode_{PhantomCore::AudioLoadMode::StreamAsyncAccurate};
    bool wanted_{}, primed_{}, musicPositioned_{};
    std::optional<EditorMessage> error_;
    std::optional<EditorMessage> musicWarning_;
};
