#pragma once
#include "GameFlow/Submodules/AudioDriftLog.h"
#include "GameFlow/Submodules/GameplayAudioSession.h"
#include "GameFlow/SkipSpans.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include "GameFlow/GameplayFeedback.h"
#include "GameFlow/GameplayTimingProbe.h"
#include "GameFlow/PlayInputSource.h"
#include "Mode/Submodules/AutomationPlayback.h"
#include "Mode/Submodules/PlaySession.h"
#include "GameFlow/Submodules/GameplaySessionFactory.h"
#include "PhantomCore.h"
#include "Time/RhythmTimer.h"
#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

// What a gameplay diagnostic comes from: the chart, which could not be opened; an effect-file evaluation, which names
// its file and line; or the audio output and its music/hit-sound preparation.
enum class GameplayErrorSource
{
    None,
    Chart,
    Effect,
    Audio
};
// Tables indexed by the source have this many entries, in the order above.
inline constexpr std::size_t GameplayErrorSourceCount = static_cast<std::size_t>(GameplayErrorSource::Audio) + 1;

// Every gameplay Scene uses the same lifecycle, independent of its note rules.
enum class PlayState
{
    Loading,
    Gameplay,
    Pause,
    // The play failed (FAIL-01): its notes, clock and result stand still while the screen shows the failure, then it
    // goes on to Ending. The restart key starts the attempt over instead, and a recorded play may be moved elsewhere.
    Failing,
    Ending
};
// Tables indexed by the state have this many entries, in the order above.
inline constexpr std::size_t PlayStateCount = static_cast<std::size_t>(PlayState::Ending) + 1;

class GameplaySessionController final : private IPlayStepReceiver
{
  public:
    // workers: the game client's chart load workers, used when no validated session came with the request.
    // skin: the game client's selection, lent to the audio session; it outlives every Scene.
    // input: what plays the notes; the player's keys unless given.
    GameplaySessionController(GameplayLaunchRequest request, PhantomCore::AudioPlaybackManager &playback,
                              const SkinSetSelection &skin, ChartLoadWorkers &workers, bool debug,
                              std::unique_ptr<PlaySession> prepared = {},
                              std::unique_ptr<IPlayInputSource> input = {});
    ~GameplaySessionController()
    {
        Shutdown();
    }
    // Opens the chart now. SessionReady says whether it opened; ChartError says why it did not.
    void InitializeSession();
    // Opens the chart on a worker unless one came with the request; true once it is open. Never waits.
    bool PrepareSession();
    // Why the chart cannot be played, or nothing. The attempt then stays in Loading; leaving is all that remains.
    [[nodiscard]] const std::optional<ChartOpenError> &ChartError() const noexcept { return chartError_; }
    bool SessionReady() const noexcept { return sessionInitialized_; }
    AudioResourceState PrepareAudioResources(PhantomCore::AudioSystem &audio);
    // Sound files ready at the last PrepareAudioResources, for the loading bar.
    [[nodiscard]] FileProgress LoadedAudioFiles() const noexcept { return audio_.LoadedFiles(); }
    void Start(const PhantomCore::EngineServices &services, RhythmTime initialTime);
    void Update(const PhantomCore::UpdateContext &context);
    double PlaybackRate() const noexcept { return playbackRate_; }
    PlayState CurrentState() const noexcept
    {
        return state_;
    }
    // The start is set on both clocks and only its reserve is left to pass (ScheduleGameplay); the state is still the
    // one before it.
    [[nodiscard]] bool StartScheduled() const noexcept { return playbackStart_.has_value(); }
    void OpenPauseMenu(const PhantomCore::UpdateContext &context);
    // true means the command was accepted once. CurrentState remains Pause
    // until background-music preparation and the shared start deadline finish.
    bool ResumeFromPause(const PhantomCore::UpdateContext &context, RhythmDuration leadIn);
    // A recorded play's transport (IPlayInputSource::MoveTo), with no pause menu and nothing judged or recorded by it.
    // Stop freezes the clock now; Continue goes on from there once the music is there again; MoveTo goes to another
    // time and then does the same, or stays stopped without `play`. Each does nothing before the attempt started.
    void Stop(const PhantomCore::UpdateContext &context);
    void Continue(const PhantomCore::UpdateContext &context);
    void MoveTo(const PhantomCore::UpdateContext &context, RhythmTime time, bool play);
    // How fast the play runs, beside Accelerate; the music's pitch follows. A running play goes on from its time now.
    void SetSpeed(const PhantomCore::UpdateContext &context, double speed);
    // How far the music is ahead of chart time: a replay's (ReplayMusicLead), then each local offset change adds to it.
    void SetMusicLead(const RhythmDuration lead) noexcept { audio_.SetMusicLead(lead); }
    [[nodiscard]] RhythmDuration MusicLead() const noexcept { return audio_.MusicLead(); }
    // Undoes the judgements from the start of the measure `measures` back, then continues leadIn before it, as a Resume
    // there would: the stretch up to it counts in (PAUSE-01.13).
    bool RewindFromPause(const PhantomCore::UpdateContext &context, std::size_t measures, RhythmDuration leadIn);
    // Closes the menu and fades the screen to black for RetryFadeSeconds before the attempt restarts.
    void RetryFromPause(const PhantomCore::UpdateContext &context);
    // Advances a chosen Retry's fade and restarts at its end; true while one is pending. Update calls
    // it; the Scene also calls it while the play screen is still being prepared.
    bool UpdatePendingRetry(const PhantomCore::UpdateContext &context);
    // True while a chosen Retry fades out; the screen takes no input then.
    [[nodiscard]] bool RetryPending() const noexcept { return retryFadeElapsed_.has_value(); }
    // How many times this session started over (a Retry, also from a failed preparation, or the restart key); each
    // shows the loading screen again.
    [[nodiscard]] std::uint32_t Restarts() const noexcept { return restarts_; }
    void RetireFromPause();
    // SKIP (osu!'s): a running attempt may leave a stretch without notes early (SkipSpans): the wait before a late
    // first note by one press, a long rest between notes by holding the skip key or the SKIP button for
    // SkipSpans::HoldTime. It takes the seek of Resume and Rewind (clock, DSP anchor, music preparation), records a
    // Skip control and changes no judgement, score or HP.
    // Where SKIP would move the clock now, or nothing while it cannot: no span holds the clock, the clock does not
    // run (Loading, Pause, a pending start, the Debug freeze), or a hold begun now would end at or after the target.
    // A hold being counted keeps its target until it ends.
    [[nodiscard]] std::optional<RhythmTime> SkipTarget() const noexcept;
    // 0..1 of the hold being counted in a rest; 0 without one.
    [[nodiscard]] double SkipHoldProgress() const noexcept { return skipHold_ ? skipHold_->hold.progress : 0.0; }
    // The SKIP button went down. Before the first note it skips at this frame's clock; true when it moved. In a rest
    // it starts the hold, which ends when it is full or at ReleaseSkipButton. Update takes the skip key in input
    // order.
    bool Skip(const PhantomCore::UpdateContext &context);
    // The SKIP button is not down: ends a hold it started.
    void ReleaseSkipButton() noexcept;
    // Black over the whole screen, 0..1: the restart key's hold progress, or a chosen Retry's fade.
    // The music volume follows it down. A completed restart drops it to 0 at once.
    [[nodiscard]] double ScreenFade() const noexcept
    {
        if (retryFadeElapsed_)
            return std::min(*retryFadeElapsed_ / RetryFadeSeconds, 1.0);
        return restartHold_ ? restartHold_->progress : 0.0;
    }
    static constexpr double RetryFadeSeconds = 0.3;
    // Re-applies the player volumes to the running attempt's buses (Alt+wheel during play).
    void SetVolumes(const AudioVolumes &volumes) { audio_.SetVolumes(volumes); }
    bool PauseMenuOpen() const noexcept
    {
        return pauseMenuOpen_;
    }
    bool CanContinue() const noexcept
    {
        return state_ == PlayState::Pause && audio_.Resources() == AudioResourceState::Ready &&
               !playbackRequested_;
    }
    void Shutdown() noexcept;
    const PlaySession &Session() const
    {
        return *session_;
    }
    // The session's effects in this attempt; the views borrow it while they draw.
    [[nodiscard]] AutomationPlayback &Automation() { return *automation_; }
    [[nodiscard]] const AutomationPlayback &Automation() const { return *automation_; }
    void SetHp(HpGaugeSet *hp) noexcept { session_->SetHp(hp); }
    // True once the pause menu or Rewind disabled HP for this attempt.
    [[nodiscard]] bool HpDisabled() const noexcept { return session_ && session_->HpDisabled(); }
    RhythmTime Time() const noexcept
    {
        return time_;
    }
    // The play keys to light; they follow the frames judged while Gameplay runs.
    [[nodiscard]] const PlayKeyState &Keys() const noexcept { return inputSource_->Keys(); }
    std::span<const GameplayFeedback> Feedback() const noexcept
    {
        return feedback_;
    }
    std::string_view ErrorMessage() const noexcept;
    GameplayErrorSource ErrorSource() const noexcept;
    // Why the attempt plays without its music file; it does not stop play (see GameplayAudioSession).
    [[nodiscard]] const std::optional<std::string> &MusicWarning() const noexcept
    {
        return audio_.MusicWarning();
    }
    // False from Loading until this attempt's clock first runs; Retry clears it again. The Scene keeps
    // the loading screen while it is false, including a pause menu opened before the start.
    bool AttemptStarted() const noexcept
    {
        return attemptStarted_;
    }
    // The attempt's music or hit sounds failed to load: only Retry (reload) or Retire remain.
    bool PreparationFailed() const noexcept
    {
        return state_ == PlayState::Pause && audio_.Resources() == AudioResourceState::Failed;
    }
    bool ShouldShowResult() const noexcept
    {
        return state_ == PlayState::Ending && result_ != nullptr;
    }
    // Seconds since the play failed, which the failure on screen is drawn by; 0 in every other state.
    [[nodiscard]] double FailingSeconds() const noexcept
    {
        return state_ == PlayState::Failing ? failingElapsed_ : 0.0;
    }
    // How long Failing lasts before the result, unless it is skipped (Esc, Enter).
    static constexpr double FailingDuration = 1.8;
    // Transfer an already finalized Ending result once; never retain play objects.
    std::unique_ptr<IPlayResult> TakeResult();
    // The music a completed play left playing (not a retired one), taken once with the result.
    [[nodiscard]] std::optional<ContinuingMusic> TakeContinuingMusic() noexcept;

    // The pattern's local offset (osu!-style), adjustable before the first note reaches the
    // judgement line. The session was compiled with the launch request's offset; a later
    // change moves the chart clock and the music lead instead of recompiling.
    [[nodiscard]] std::int32_t LocalOffsetMs() const noexcept { return launchRequest_.localOffsetMs + offsetChangeMs_; }
    [[nodiscard]] bool LocalOffsetChanged() const noexcept { return offsetChangeMs_ != 0; }
    // Advances whenever the local offset changes, so the screen can show the new value.
    [[nodiscard]] std::uint64_t LocalOffsetRevision() const noexcept { return offsetRevision_; }
    [[nodiscard]] bool CanAdjustLocalOffset() const noexcept;
    // Adds milliseconds, clamped to LocalOffsetStore::Limit; false when not allowed or unchanged.
    bool AdjustLocalOffset(std::int32_t milliseconds);
    // A local offset in chart time.
    [[nodiscard]] static constexpr RhythmDuration LocalOffsetOf(const std::int32_t milliseconds) noexcept
    {
        return RhythmDuration{static_cast<std::int64_t>(milliseconds) * 1000};
    }
    // The local offset step of one -/+ press: 5 ms, 1 ms with Ctrl (also with Shift), 20 ms with Shift, on either side;
    // Alt changes nothing. Raw Input reports VK_LCONTROL/VK_RCONTROL and VK_LSHIFT/VK_RSHIFT, never VK_CONTROL or
    // VK_SHIFT.
    [[nodiscard]] static std::int32_t LocalOffsetStepMs(const PhantomCore::InputState &input) noexcept;
    // Each -/+ press (and the numeric pad's) of input changes the local offset by LocalOffsetStepMs when
    // CanAdjustLocalOffset; a key bound to the mode plays notes instead. A play reads them itself; a replay's Scene, whose
    // play reads no keyboard, passes them on.
    void ProcessLocalOffsetKeys(const PhantomCore::InputState &input);
    // While held (the pointer rests on the loading screen's play settings), a prepared attempt
    // waits before scheduling its start; the music stays prepared.
    void SetStartHeld(bool held) noexcept { startHeld_ = held; }

  private:
#if defined(_DEBUG)
    static constexpr bool ReferenceTimeDebug = true;
#else
    static constexpr bool ReferenceTimeDebug = false;
#endif
    void RegisterAudio(PhantomCore::AudioSystem &audio);
    void UpdateLoading(const PhantomCore::UpdateContext &context);
    void UpdateGameplay(const PhantomCore::UpdateContext &context);
    void UpdatePause(const PhantomCore::UpdateContext &context);
    // Counts the failure's time; the restart key, and Esc or Enter to skip, are the only keys it takes.
    void UpdateFailing(const PhantomCore::UpdateContext &context);
    // Ending takes no input: the Scene takes the result.
    void UpdateEnding(const PhantomCore::UpdateContext &) {}
    bool PrepareResources(const PhantomCore::UpdateContext &context);
    void PrepareGameplay(const PhantomCore::UpdateContext &context);
    void ScheduleGameplay(const PhantomCore::UpdateContext &context);
    void FailPlaybackPreparation();
    // The scheduled start (startTicks, QPC) has come: the clock runs and input from then on is judged.
    void EnterGameplay(std::int64_t startTicks);
    void EnterEnding(PlayEndReason reason);
    // The one place a play that went to its end, or to where its gauge ended, leaves Gameplay: a failed one (never a
    // Debug play, which is stopped by hand) goes to Failing, any other to Ending.
    void Finish(PlayEndReason reason, bool failed);
    // The clock stops where the play failed, its sounds stop, the music fades out and the failure sound plays. The
    // result is not taken yet (Ending takes it, with nothing changed since), so the restart key can start over.
    void EnterFailing();
    // A recorded play that is moved elsewhere leaves its failure: the play stands stopped, as after Stop.
    void LeaveFailing();
    void PauseAt(std::int64_t ticks, bool menuShown);
    // Stops the running clock at ticks and enters Pause without a menu or a control record (PauseAt and SKIP).
    void StopClockAt(std::int64_t ticks);
    // The span SKIP may leave at chart time `time` while the clock runs: the clock is inside it and, for a rest, a
    // hold begun then would still end before the target.
    [[nodiscard]] const SkipSpan *SkipSpanAt(RhythmTime time) const noexcept;
    // SkipSpanAt for the clock at QPC ticks; nothing while the clock does not run.
    [[nodiscard]] const SkipSpan *SkipSpanAtTicks(std::int64_t ticks) const noexcept;
    // Starts counting the hold of a rest from QPC ticks, unless one is being counted already.
    void BeginSkipHold(std::int64_t ticks, const SkipSpan &span, bool byButton) noexcept;
    // Counts the hold at this frame's clock and skips when it is full. A hold whose control went up, or whose target
    // the clock reached first, ends without moving.
    void UpdateSkipHold(const PhantomCore::UpdateContext &context, const PhantomCore::AudioClockSnapshot &clock);
    // Moves from the clock at QPC ticks to a target ahead of it and records the Skip control; true when it moved.
    bool SkipTo(const PhantomCore::UpdateContext &context, std::int64_t ticks, RhythmTime target);
    // Moves the stopped clock to target; the play stays stopped.
    void MoveClock(const PhantomCore::UpdateContext &context, RhythmTime target);
    // Moves the stopped clock to target and plays on once the music is there. The caller records the control first.
    bool ContinueAt(const PhantomCore::UpdateContext &context, RhythmTime target);
    void ResetTimeline();
    void ProcessControlKeys(const PhantomCore::UpdateContext &context);
    // True once the launch request's restart key has been held for half a second.
    bool RestartHoldCompleted(const PhantomCore::UpdateContext &context);
    void ToggleDebugTimeline(const PhantomCore::UpdateContext &context, std::int64_t ticks);
    void ProcessDebugTimeline(const PhantomCore::InputState &input, const PhantomCore::AudioClockSnapshot &clock,
                              const double deltaSeconds);
    // QPC time of this frame's first ESC press since the clock started, if any.
    [[nodiscard]] std::optional<std::int64_t> ExitTicks(const PhantomCore::InputState &input) const;
    [[nodiscard]] static bool IsEscapePress(const PhantomCore::InputEvent &event) noexcept;
    // Ends a running attempt at its known end (IPlayInputSource::End), or PlaySession::CompletionDelay after
    // its last note (never in Debug).
    void UpdateCompletion(double deltaSeconds);
    // The one place a play leaves Gameplay because its chosen gauge ended (HP-01.11): the notes left are missed
    // already (PlaySession::HpRanOut) and the play fails here (Finish), as a completed one whose result says it was
    // ended by HP (PlayResultSummary::EndedByHp). True when it did.
    [[nodiscard]] bool FailWhenHpRanOut();
    // How many of this frame's events come before ESC; all of them without an exit.
    [[nodiscard]] std::size_t EventsBeforeExit(const PhantomCore::InputState &input,
                                               std::optional<std::int64_t> exitTicks) const;
    // Takes SKIP and the Debug freeze among the first `end` events, each after judging what came before it. Returns
    // the index of the first event not judged yet.
    std::size_t ProcessTransportKeys(const PhantomCore::UpdateContext &context, std::size_t end);
    // The sounds known beforehand (the metronome's beats, a recorded play's hit sounds): from time_ on again, and the
    // next of them on the mixer's clock.
    void SeekScheduledSounds();
    void ScheduleSounds();
    // Has the input source judge the events [first, end) and the clock up to `until`.
    void JudgeInput(const PhantomCore::InputState &input, std::size_t first, std::size_t end, RhythmTime until);
    bool IsPatternComplete() const noexcept;
    // Plays a judged step's sounds at once and keeps it for the screen.
    void Receive(NoteProcessResult result, bool pressed) override;
    GameplayLaunchRequest launchRequest_;
    std::unique_ptr<PlaySession> session_;
    // Borrows session_: made with it, and declared after it so it goes first.
    std::optional<AutomationPlayback> automation_;
    // The effects at the times of the known cues, ahead of the clock; borrows session_ like automation_.
    std::optional<AutomationPlayback> cueAutomation_;
    std::unique_ptr<IPlayInputSource> inputSource_;
    GameplaySessionFactory sessionFactory_;
    // Takes the opened chart for this attempt, or remembers why it cannot be played.
    void UseSession(GameplaySessionFactory::Result opened);
    // Compares the mixer clock of this update with chart time (time_, just read from the same QPC).
    void WatchAudioDrift(const PhantomCore::AudioClockSnapshot &clock);
    bool sessionInitialized_{};
    std::optional<ChartOpenError> chartError_;
    RhythmTimer timer_;
    GameplayAudioSession audio_;
    // Writes a game log line when the mixer clock has left chart time (WatchAudioDrift, at every running update).
    AudioDriftLog audioDrift_;
    std::vector<GameplayFeedback> feedback_;
    RhythmTime time_{};
    RhythmTime initialTime_{-2'000'000};
    PlayState state_{PlayState::Loading};
    std::unique_ptr<IPlayResult> result_;
    // Set by a completed ending, until TakeContinuingMusic.
    std::optional<ContinuingMusic> continuingMusic_;
    std::optional<PhantomCore::AudioClockSnapshot> playbackStart_;
    std::int64_t gameplayStartTicks_{};
    // A control hold being counted: the QPC time the control went down and the fraction of the hold reached.
    struct ControlHold
    {
        std::int64_t start{};
        double progress{};
    };
    std::optional<ControlHold> restartHold_; // The restart key's.
    // The hold that leaves a rest: where it goes, and whether the SKIP button started it rather than the skip key.
    struct SkipHold
    {
        ControlHold hold;
        RhythmTime target{};
        bool byButton{};
    };
    std::optional<SkipHold> skipHold_;
    // The latest restart; presses at or before it are ignored.
    std::int64_t restartHoldIgnoreTicks_{};
    std::optional<double> retryFadeElapsed_; // Seconds since a pause-menu Retry was chosen.
    double completedElapsedSeconds_{};
    double failingElapsed_{}; // Seconds in Failing.
    std::int32_t offsetChangeMs_{}; // Local offset change since the session was compiled.
    bool startHeld_{};
    std::uint64_t offsetRevision_{};
    std::optional<RhythmTime> firstNoteTime_; // None for a chart without notes.
    SkipSpans skipSpans_; // Of session_, at its Accelerate.
    double playbackRate_{1.0};
    bool playbackRequested_{};
    const bool debugMode_;
    bool pauseMenuOpen_{};
    bool attemptStarted_{};
    std::uint32_t restarts_{};
};
