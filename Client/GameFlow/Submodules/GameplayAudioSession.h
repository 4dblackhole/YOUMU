#pragma once

#include "App/SkinSetSelection.h"
#include "Audio/GameplayAudioRouter.h"
#include "Audio/TimelineCursor.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include "Mode/Submodules/AutomationPlayback.h"
#include "Mode/Submodules/PlaySession.h"
#include "PhantomCore.h"
#include "Time/RhythmTimer.h"

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Owns one play session's audio: the router, sound registration, resource
// readiness, music preparation and the cursors of the sounds known beforehand. The controller owns
// the transport (state, timer and start deadline) and tells this object when
// playback pauses, seeks or starts.
class GameplayAudioSession final
{
  public:
    // skin: the game client's selection (hit sounds and the metronome), which outlives every play session.
    GameplayAudioSession(PhantomCore::AudioPlaybackManager &playback, const SkinSetSelection &skin)
        : router_(playback), skin_(skin)
    {
    }

    // The hit sounds of a recorded play (IPlayInputSource::KnownCues), lent for this object's life: they are scheduled
    // by ScheduleKnownCues, each with the chart's volume of its own time. Set before Register; none for a player's play.
    void SetKnownCues(std::span<const AudioCueRequest> cues) noexcept { knownCues_ = cues; }

    // Registers mode hit sounds, chart samples, the optional metronome and the
    // music track, then applies play options. The buses start at the request's volumes, or at the ones SetVolumes
    // took since: registering again (Retry after a failed load) keeps what the player set.
    // Hit-sound registration failures are kept as Error(); resources fail to prepare until Register is called again.
    // Music that does not load is not an error: the session plays on without it and MusicWarning says why (an
    // unreadable file is like no file).
    void Register(PhantomCore::AudioSystem &audio, const PlaySession &session, const GameplayLaunchRequest &request);
    [[nodiscard]] bool Registered() const noexcept { return registered_; }

    // Unthrottled readiness check before the Scene starts.
    [[nodiscard]] AudioResourceState PollResourcesNow();
    // Sound files ready at the last poll, for the loading bar.
    [[nodiscard]] FileProgress LoadedFiles() const noexcept { return router_.LoadedFiles(); }
    // Throttled per-frame readiness check. Ready and Failed are latched until
    // RestartResourcePolling.
    [[nodiscard]] AudioResourceState PollResources(double totalSeconds);
    [[nodiscard]] AudioResourceState Resources() const noexcept { return resources_; }
    void RestartResourcePolling() noexcept;
    // The next throttled poll runs on the next frame.
    void ResetPollDeadline() noexcept { nextPoll_ = 0; }

    // Throttled music seek before a start. Ready also when there is no music
    // to prepare (debug playback or a session without a music track).
    [[nodiscard]] AudioResourceState PrepareMusicAt(double totalSeconds, RhythmTime time,
                                                                    bool skipMusic);
    // Starts the music at the timer's anchored deadline; true without music.
    [[nodiscard]] bool StartPreparedMusic(RhythmTime time, const RhythmTimer &timer);
    // How far the music source runs ahead of chart time (a local offset changed after the
    // session was compiled). Music is prepared and started at chart time + lead.
    void SetMusicLead(RhythmDuration lead) noexcept { musicLead_ = lead; }
    [[nodiscard]] RhythmDuration MusicLead() const noexcept { return musicLead_; }

    void SeekMetronome(std::span<const MetronomeBeat> beats, RhythmTime time) noexcept;
    // Schedules the beats up to TimelineCursor::Horizon ahead at most once each.
    void ScheduleMetronome(std::span<const MetronomeBeat> beats, RhythmTime time, double playbackRate,
                           const RhythmTimer &timer);
    void SeekKnownCues(RhythmTime time) noexcept;
    // Schedules the known cues up to TimelineCursor::Horizon ahead at most once each. automation evaluates the chart's
    // effects at their times, ahead of the play, so it is not the one the screen follows.
    void ScheduleKnownCues(RhythmTime time, double playbackRate, const RhythmTimer &timer,
                           AutomationPlayback &automation);
    // Takes back every beat and known cue the mixer has not reached, to be scheduled again by the timer's next mapping.
    // Call before the timer's mapping changes.
    void ReschedulePending(std::span<const MetronomeBeat> beats, const RhythmTimer &timer);

    void PlayNow(std::span<const AudioCueRequest> cues) { router_.PlayNow(cues); }
    void ApplyAutomation(std::span<const AutomationValue> values, RhythmTime time)
    {
        router_.ApplyAutomation(values, time);
    }
    // Player volumes changed while playing (Alt+wheel); the automation keeps multiplying on top. A later Register
    // starts from them.
    void SetVolumes(const AudioVolumes &volumes)
    {
        volumes_ = volumes;
        router_.SetVolumes(volumes.Music(), volumes.Effects());
    }
    void ResetAutomation() { router_.ResetAutomation(); }
    void SetMusicFade(float fade) { router_.SetMusicFade(fade); }
    // A replay's speed on top of Accelerate; the music takes it when it is prepared next.
    void SetMusicSpeed(double speed) noexcept { router_.SetMusicSpeed(speed); }
    void PauseMusicAndStopSamples() { router_.PauseMusicAndStopSamples(); }
    // The play failed (FAIL-01): the sounds of the play stop, the music fades out over MusicFailFadeSeconds, and the
    // skin's failure sound plays once, at the effects volume.
    void Fail();
    // Short enough to be heard as a stop, long enough that the music does not end in a click.
    static constexpr double MusicFailFadeSeconds = 0.05;
    void StopAllVoices() noexcept { router_.StopAllVoices(); }
    // A completed play's music, still playing at chart time `time` and `rate` (Accelerate), leaves the session to go on
    // into the result screen; empty without playing music. The session then has no music.
    [[nodiscard]] std::optional<ContinuingMusic> ReleaseMusic(RhythmTime time, double rate);
    void Update() { router_.Update(); }
    [[nodiscard]] std::string_view Error() const noexcept;
    // Why this attempt plays without the chart's music file (it did not load, prepare or start); none while it plays
    // or when the chart has no music. Register clears it.
    [[nodiscard]] const std::optional<std::string> &MusicWarning() const noexcept { return musicWarning_; }
    void Shutdown() noexcept;

  private:
    static constexpr double PollIntervalSeconds = 0.002;

    // One game log line: how the router ended this session's cues (GameplayAudioRouter::CueCounts).
    void LogCueCounts() const noexcept;

    // Drops the music and keeps the first reason as MusicWarning; the attempt goes on silent.
    void PlayWithoutMusic(std::string reason);
    // Polls the resources once; music that failed to load in that poll is dropped, so only hit sounds fail them.
    [[nodiscard]] AudioResourceState PrepareResourcesWithoutFailedMusic();

    GameplayAudioRouter router_;
    // The game client's; it outlives the session (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    std::string error_;
    bool registered_{};
    bool musicRegistered_{};
    // The music's whole path, which the continuing music names its song by (and MusicWarning by its file name);
    // none for a song without music.
    std::optional<std::filesystem::path> musicPath_;
    std::optional<std::string> musicWarning_;
    // The volumes the player set during the play (SetVolumes); none until then, when the launch request's apply.
    std::optional<AudioVolumes> volumes_;
    AudioResourceState resources_{AudioResourceState::Loading};
    double nextPoll_{};
    TimelineCursor metronomeCursor_, knownCursor_;
    std::span<const AudioCueRequest> knownCues_; // style-allow(reference-member): domain type: no anchor (SetKnownCues)
    // Built once: a beat only sets the time, so scheduling one copies no sound name. Their names are this audio
    // session's own (not a play session's, which a retry replaces); the router finds them by text.
    InternedNameTable metronomeNames_;
    AudioCueRequest metronomeAccent_{.sound = metronomeNames_.Intern("Gameplay.Metronome.Accent"),
                                     .bus = metronomeNames_.Intern("UI")};
    AudioCueRequest metronomeBeat_{.sound = metronomeNames_.Intern("Gameplay.Metronome.Beat"),
                                   .bus = metronomeNames_.Intern("UI")};
    AudioCueRequest fail_{.sound = metronomeNames_.Intern("Gameplay.Fail"), .bus = metronomeNames_.Intern("UI")};
    RhythmDuration musicLead_{};
};
