#pragma once
#include "App/MusicLoading.h"
#include "Audio/ContinuingMusic.h"
#include "PhantomCore.h"
#include "MusicPlayerState.h"
#include <array>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

// Plays the one song the title player and song select share, identified by its
// audio path so a refreshed catalog never interrupts it. Two slots cross-fade
// between songs; MusicPlayerState carries the transport the voice mirrors.
class SongPreviewController final
{
    struct PreviewSlot
    {
        // Shared with the engine voice AudioPlaybackManager::Play starts from it; when the slot lets go,
        // DiscardClip hands it to the audio system until its native work settles.
        std::shared_ptr<PhantomCore::AudioClip> clip;
        // Empty until the slot's voice starts and after it stops.
        std::optional<PhantomCore::AudioPlaybackId> playbackId;
        std::filesystem::path audioPath;
        float volume{};
        float targetVolume{};
        // A voice started or restarted away from the file start stays paused until its seek is prepared.
        bool awaitingPreparation{};
        // The Music bus of a completed play's song this slot took over (Adopt): it eases the play's YME effects back.
        // Dropped with the slot, after the voice stops.
        std::optional<ReleasedMusicBus> carriedBus;
    };

  public:
    enum class EndBehavior : std::uint8_t
    {
        Repeat,
        Report,
    };
    // Repeat waits this long after a song ends before it starts it again.
    static constexpr double RepeatPauseSeconds = 1.0;

    explicit SongPreviewController(PhantomCore::AudioPlaybackManager &playback)
        : audioPlayback_(playback)
    {
    }
    ~SongPreviewController()
    {
        StopPreviewAudio();
    }
    SongPreviewController(const SongPreviewController &) = delete;
    SongPreviewController &operator=(const SongPreviewController &) = delete;

    void Initialize(PhantomCore::AudioSystem &audio)
    {
        audioSystem_ = PhantomCore::Borrowed<PhantomCore::AudioSystem>(audio);
    }
    // Makes audioPath the current song; none (no song, or one without a sound) leaves nothing to play.
    // startMicroseconds is where it starts and repeats: song select's chosen chart
    // preview position, 0 on the title. A different song starts there; the same song keeps its transport and takes
    // startMicroseconds only for its next start (a repeat, a restart, a play after a stop). resume plays it if it was
    // paused or stopped. A start at or past the song's end plays from the beginning and is logged once.
    void SyncTrack(const std::optional<std::filesystem::path> &audioPath, bool resume, std::uint64_t startMicroseconds);
    // Takes startMicroseconds for the current song's next start without changing the song (a screen's first frame).
    void SetStartPosition(std::uint64_t startMicroseconds) noexcept;
    // Starts the current song again from its start position, even when it is the same file.
    void RestartTrack();
    // Takes over the music a completed play left playing: its voice goes on without a break at its rate (Accelerate)
    // and position, its YME effects ease back, and the player's volume moves from the bus to the voice in the same
    // frame. It becomes the current song; at its end Repeat waits RepeatPauseSeconds and plays the song from its start
    // position at normal speed. A restart, seek or stop of it opens the file afresh at normal speed. Music that has
    // just ended starts the song from its start position at once. Without an audio system the music is dropped.
    void Adopt(ContinuingMusic music);
    void Play();
    void Pause();
    void TogglePlay();
    void Stop();
    void Seek(std::uint64_t positionMicroseconds);
    // How songs opened from now on are loaded.
    void SetLoading(const MusicLoading loading) noexcept { loading_ = loading; }
    // The player's music volume; voices follow it on the next update, fades included.
    void SetVolumeScale(float scale) noexcept;
    // Advances fades and the transport. Returns true once when the current song played to its end
    // under EndBehavior::Report; Repeat starts it again instead.
    bool UpdatePreviewAudio(double deltaSeconds, EndBehavior endBehavior);
    // Releases every voice but remembers the song, stopped; playing it again starts at its start position.
    void ReleaseAudio() noexcept;
    // ReleaseAudio, then waits until the audio system closed every file the preview's clips read, so the song's files
    // can be deleted next.
    void CloseAudioFiles();
    // Releases every voice and forgets the song.
    void StopPreviewAudio() noexcept;
    // Hands clips that are still busy to the audio system before it shuts down.
    void Shutdown() noexcept;

    // The current song's audio file; none without one.
    [[nodiscard]] const std::optional<std::filesystem::path> &CurrentTrack() const noexcept { return trackPath_; }
    [[nodiscard]] const MusicPlayerState &State() const noexcept { return transport_; }
    [[nodiscard]] bool TrackFailed() const noexcept { return trackFailed_; }

  private:
    void BeginTrack(const std::optional<std::filesystem::path> &audioPath);
    // The current song's transport starts again at its start position (a repeat or a restart).
    void BeginTransport();
    // The start position where a voice can start in the song's known length, or else 0 (and the game log says so
    // once).
    [[nodiscard]] std::uint64_t ResolveStartPosition();
    // rejectedMicroseconds: the position a voice could not start at; durationMicroseconds: empty when unknown.
    void ReportStartPastEnd(std::uint64_t rejectedMicroseconds, std::optional<std::uint64_t> durationMicroseconds);
    void LoadTrack();
    // The current song's audio did not open, load, start or seek: it stays stopped until the selection changes or the
    // player asks again, and the game log gets one line saying why.
    void FailTrack(std::string_view reason);
    void PollPendingTrack();
    void PlayPendingPreview(std::size_t slotIndex);
    [[nodiscard]] bool RestartVoice(PreviewSlot &slot);
    [[nodiscard]] bool UpdatePreparation(PreviewSlot &slot);
    void FadeOutCurrent() noexcept;
    void ReleaseSlots() noexcept;
    void StopPreviewSlot(PreviewSlot &slot) noexcept;
    [[nodiscard]] PreviewSlot *CurrentSlot() noexcept;
    // The slot's voice, or null when it has none or the manager dropped it.
    [[nodiscard]] PhantomCore::AudioVoice *FindVoice(const PreviewSlot &slot) noexcept;

    PhantomCore::Borrowed<PhantomCore::AudioPlaybackManager> audioPlayback_;
    PhantomCore::Borrowed<PhantomCore::AudioSystem> audioSystem_;
    std::array<PreviewSlot, 2> previewSlots_{};
    std::optional<std::size_t> currentPreviewSlot_;
    std::optional<std::size_t> pendingPreviewSlot_;
    std::optional<std::filesystem::path> trackPath_;
    MusicPlayerState transport_;
    // Where the current song starts and repeats (SyncTrack).
    std::uint64_t startMicroseconds_{};
    // Source time per second of the current voice: the carried song's Accelerate, otherwise 1.
    double transportRate_{1.0};
    // Seconds left before Repeat starts the ended song again; empty unless waiting.
    std::optional<double> repeatWait_;
    // The start lay past the song's end and was logged; reset when the start or the song changes.
    bool startPastEndReported_{};
    float volumeScale_{1.0F}, appliedVolumeScale_{1.0F};
    MusicLoading loading_{MusicLoading::WholeFile};
    // A failed file is retried on Play, another song or a scene entry, never every Update.
    bool trackFailed_{};
};
