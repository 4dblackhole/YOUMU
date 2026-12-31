#include "GameFlow/GameplaySessionController.h"
#include "GameFlow/Submodules/KeyboardInputSource.h"
#include "GameLog/GameLog.h"
#include "Records/LocalOffsetStore.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <utility>
using namespace PhantomCore;

namespace
{
    constexpr std::int64_t MicrosecondsPerSecond = 1'000'000;
}

GameplaySessionController::GameplaySessionController(GameplayLaunchRequest request, AudioPlaybackManager &playback,
                                                     const SkinSetSelection &skin, ChartLoadWorkers &workers,
                                                     const bool debug, std::unique_ptr<PlaySession> prepared,
                                                     std::unique_ptr<IPlayInputSource> input)
    : launchRequest_(std::move(request)), session_(std::move(prepared)),
      inputSource_(input ? std::move(input) : std::make_unique<KeyboardInputSource>()), sessionFactory_(workers),
      audio_(playback, skin), debugMode_(debug)
{
    // An auto play comes with its session and input (PlaySessionLoader); a chart opened here is for a player.
    launchRequest_.playOptions.autoPlay = false;
    audio_.SetKnownCues(inputSource_->KnownCues()); // inputSource_ is declared before audio_, so it outlives it.
}

void GameplaySessionController::InitializeSession()
{
    if (sessionInitialized_)
        return;
    GameplaySessionFactory::PrepareDebugLaunchRequest(launchRequest_, debugMode_);
    if (session_)
        UseSession(std::move(session_));
    else
        UseSession(GameplaySessionFactory::Create(launchRequest_, debugMode_));
}

void GameplaySessionController::UseSession(GameplaySessionFactory::Result opened)
{
    if (auto *const failed = std::get_if<ChartOpenError>(&opened))
    {
        chartError_ = std::move(*failed);
        return;
    }
    auto session = std::get<std::unique_ptr<PlaySession>>(std::move(opened));
    if (!session->CanEnterGameplay())
    {
        chartError_ = ChartOpenError{{}, "A chart with no playable notes cannot be played."};
        return;
    }
    automation_.reset();
    cueAutomation_.reset();
    session_ = std::move(session);
    automation_.emplace(*session_);
    cueAutomation_.emplace(*session_);
    playbackRate_ = session_->Options().accelerate;
    skipSpans_ = SkipSpans(*session_, playbackRate_);
    firstNoteTime_.reset();
    for (const Lane &lane : session_->Gear().Lanes())
    {
        if (lane.Notes().empty())
            continue;
        const RhythmTime first = lane.Notes().front().Timing();
        firstNoteTime_ = firstNoteTime_ ? std::min(*firstNoteTime_, first) : first;
    }
    time_ = initialTime_;
    sessionInitialized_ = true;
}

bool GameplaySessionController::PrepareSession()
{
    if (sessionInitialized_)
        return true;
    if (chartError_)
        return false;
    if (session_ || !launchRequest_.IsValid())
        InitializeSession();
    else if (auto opened = sessionFactory_.Poll(launchRequest_))
        UseSession(std::move(*opened));
    return sessionInitialized_;
}

void GameplaySessionController::RegisterAudio(AudioSystem &audio)
{
    audio_.Register(audio, *session_, launchRequest_);
}

AudioResourceState GameplaySessionController::PrepareAudioResources(AudioSystem &audio)
{
    if (!audio_.Registered())
        RegisterAudio(audio);
    return audio_.PollResourcesNow();
}
void GameplaySessionController::Start(const EngineServices &services,
                                      const RhythmTime initialTime)
{
    initialTime_ = initialTime;
    session_->SetResultInitialTime(initialTime);
    if (state_ == PlayState::Ending)
        return;
    static_cast<void>(PrepareAudioResources(*services.audio));
    time_ = initialTime_;
    audio_.RestartResourcePolling();
    playbackRequested_ = state_ == PlayState::Loading;
}
void GameplaySessionController::Update(const UpdateContext &context)
{
    feedback_.clear();
    // While a chosen Retry fades the screen out, the paused attempt takes no input.
    if (UpdatePendingRetry(context))
    {
        audio_.Update();
        return;
    }
    const auto previousState = state_;
    // In PlayState order. A closed lifecycle: the helpers below change state_ in the middle of their work (restart,
    // ESC, a Debug freeze, a resume that starts at once) and re-read it right away, so they stay controller members.
    using StateUpdate = void (GameplaySessionController::*)(const UpdateContext &);
    static constexpr std::array<StateUpdate, PlayStateCount> updates{
        &GameplaySessionController::UpdateLoading, &GameplaySessionController::UpdateGameplay,
        &GameplaySessionController::UpdatePause, &GameplaySessionController::UpdateFailing,
        &GameplaySessionController::UpdateEnding};
    (this->*updates[static_cast<std::size_t>(state_)])(context);
    // Keep events timestamped after the scheduled start even when this is the
    // update that finishes Loading/Pause. Earlier preparation input is ignored.
    if (previousState != PlayState::Gameplay && state_ == PlayState::Gameplay)
        UpdateGameplay(context);
    // The music fades with the screen while the restart key is held, and returns when it is released.
    audio_.SetMusicFade(static_cast<float>(1.0 - ScreenFade()));
    audio_.Update();
}
void GameplaySessionController::UpdateGameplay(const UpdateContext &context)
{
    const auto clock = context.audio.CaptureClockSnapshot();
    ProcessControlKeys(context);
    if (state_ != PlayState::Gameplay)
        return;
    ProcessDebugTimeline(context.input, clock, context.deltaSeconds);
    // Freeze gameplay at ESC's timestamp, not at the later frame
    // clock. Inputs after ESC must not turn unfinished notes into hits/misses.
    const auto &input = context.input;
    const auto exitTicks = ExitTicks(input);
    const auto end = EventsBeforeExit(input, exitTicks);
    const auto judged = ProcessTransportKeys(context, end);
    if (state_ != PlayState::Gameplay)
    {
        // A Debug freeze resume or SKIP can start asynchronous music preparation before ESC
        // later in this same batch. Keep ESC's request instead of losing it.
        if (exitTicks && state_ == PlayState::Pause)
            PauseAt(*exitTicks, true);
        return;
    }
    time_ = timer_.Now(exitTicks.value_or(clock.performanceCounterTicks));
    if (launchRequest_.timingProbe != nullptr && !exitTicks)
        launchRequest_.timingProbe->OnGameplayClock(clock, time_);
    if (!exitTicks)
        WatchAudioDrift(clock);
    // At an exit the held keys are the ones before ESC, so later releases cannot fail a Buzz tick at the exit time.
    JudgeInput(input, judged, end, time_);
    if (FailWhenHpRanOut())
        return;
    audio_.ApplyAutomation(automation_->Evaluate(time_), time_);
    if (!exitTicks && timer_.CurrentState() == RhythmTimer::State::Running)
        ScheduleSounds();
    if (exitTicks)
    {
        if (IsPatternComplete())
            Finish(PlayEndReason::Completed, session_->HpFailed());
        else
            PauseAt(*exitTicks, true);
        return;
    }
    UpdateSkipHold(context, clock);
    if (state_ != PlayState::Gameplay)
        return;
    UpdateCompletion(context.deltaSeconds);
}
void GameplaySessionController::WatchAudioDrift(const AudioClockSnapshot &clock)
{
    // Debug playback moves chart time by hand, and chart time stands still while the timer is paused.
    const bool tied = timer_.HasDspAnchor() && timer_.CurrentState() == RhythmTimer::State::Running;
    if (debugMode_ || !tied || clock.performanceCounterFrequency <= 0)
        return;
    // Chart time passes playbackRate_ times as fast as the sound is heard.
    const RhythmDuration chartAhead = timer_.FromDspClock(clock.dspClock) - time_;
    const std::chrono::microseconds soundAhead{
        static_cast<std::chrono::microseconds::rep>(static_cast<double>(chartAhead.count()) / playbackRate_)};
    const std::int64_t frequency = clock.performanceCounterFrequency, ticks = clock.performanceCounterTicks;
    const std::chrono::microseconds now{ticks / frequency * MicrosecondsPerSecond +
                                        ticks % frequency * MicrosecondsPerSecond / frequency};
    if (const auto line = audioDrift_.Observe(soundAhead, time_, now))
        game_log::Write(*line);
}
void GameplaySessionController::SeekScheduledSounds()
{
    audio_.SeekMetronome(session_->metronomeBeats, time_);
    audio_.SeekKnownCues(time_);
}
void GameplaySessionController::ScheduleSounds()
{
    audio_.ScheduleMetronome(session_->metronomeBeats, time_, playbackRate_, timer_);
    audio_.ScheduleKnownCues(time_, playbackRate_, timer_, *cueAutomation_);
}
std::optional<std::int64_t> GameplaySessionController::ExitTicks(const InputState &input) const
{
    for (const auto &event : input.Events())
        if (IsEscapePress(event) && event.performanceCounterTicks >= gameplayStartTicks_)
            return event.performanceCounterTicks;
    return std::nullopt;
}
bool GameplaySessionController::FailWhenHpRanOut()
{
    // A Debug play is stopped by hand only.
    if (debugMode_ || !session_->HpRanOut())
        return false;
    // Where the chosen gauge ended, at once: no wait after the last note, and no ESC or SKIP of this Update.
    Finish(PlayEndReason::Completed, true);
    return true;
}
void GameplaySessionController::UpdateCompletion(const double deltaSeconds)
{
    // Completion is only detected while the song clock runs without the pause menu.
    if (pauseMenuOpen_ || timer_.CurrentState() != RhythmTimer::State::Running)
        return;
    if (const auto end = inputSource_->End())
    {
        if (time_ >= end->time)
            Finish(end->reason, end->failed);
        return;
    }
    if (debugMode_ || !IsPatternComplete())
        return;
    completedElapsedSeconds_ += deltaSeconds;
    if (completedElapsedSeconds_ >= std::chrono::duration<double>(PlaySession::CompletionDelay).count())
        Finish(PlayEndReason::Completed, session_->HpFailed());
}
std::string_view GameplaySessionController::ErrorMessage() const noexcept
{
    if (chartError_)
        return chartError_->cause;
    if (automation_ && !automation_->Error().empty())
        return automation_->Error();
    return audio_.Error();
}
GameplayErrorSource GameplaySessionController::ErrorSource() const noexcept
{
    if (chartError_)
        return GameplayErrorSource::Chart;
    if (automation_ && !automation_->Error().empty())
        return GameplayErrorSource::Effect;
    return audio_.Error().empty() ? GameplayErrorSource::None : GameplayErrorSource::Audio;
}
void GameplaySessionController::Shutdown() noexcept
{
    timer_.Stop();
    state_ = PlayState::Ending;
    result_.reset();
    continuingMusic_.reset();
    playbackStart_.reset();
    playbackRequested_ = false;
    audio_.Shutdown();
    automation_.reset();
    cueAutomation_.reset();
    session_.reset();
    sessionInitialized_ = false;
    feedback_.clear();
    pauseMenuOpen_ = false;
    attemptStarted_ = false;
    completedElapsedSeconds_ = 0;
}
std::unique_ptr<IPlayResult> GameplaySessionController::TakeResult()
{
    return std::move(result_);
}

std::optional<ContinuingMusic> GameplaySessionController::TakeContinuingMusic() noexcept
{
    std::optional<ContinuingMusic> music = std::move(continuingMusic_);
    continuingMusic_.reset();
    return music;
}

bool GameplaySessionController::CanAdjustLocalOffset() const noexcept
{
    if (!sessionInitialized_ || debugMode_ || !launchRequest_.IsValid())
        return false;
    // Once the music start is scheduled for a future instant it can no longer be re-prepared.
    if (playbackStart_)
        return false;
    const bool clockState = state_ == PlayState::Gameplay || state_ == PlayState::Loading;
    return clockState && (!firstNoteTime_ || time_ < *firstNoteTime_);
}

bool GameplaySessionController::AdjustLocalOffset(const std::int32_t milliseconds)
{
    if (!CanAdjustLocalOffset())
        return false;
    const auto current = LocalOffsetMs();
    const auto next = std::clamp(current + milliseconds, -LocalOffsetStore::Limit, LocalOffsetStore::Limit);
    const auto applied = next - current;
    if (applied == 0)
        return false;
    offsetChangeMs_ += applied;
    // A positive offset plays the notes later against the music. The music keeps playing as
    // scheduled; the chart clock moves back by the change and every later music preparation
    // (start, resume, rewind, retry) runs ahead of chart time by the accumulated change. Beats and known hit sounds
    // still waiting go with the notes.
    const RhythmDuration delta = LocalOffsetOf(applied);
    audio_.SetMusicLead(audio_.MusicLead() + delta);
    if (state_ == PlayState::Gameplay)
    {
        audio_.ReschedulePending(session_->metronomeBeats, timer_);
        timer_.ShiftTimeline(-delta);
        time_ -= delta;
    }
    ++offsetRevision_;
    return true;
}

bool GameplaySessionController::IsPatternComplete() const noexcept
{
    if (session_ == nullptr || session_->Gear().Lanes().empty())
    {
        return false;
    }
    return std::ranges::all_of(session_->Gear().Lanes(), [](const Lane &lane)
                               { return lane.CurrentNote() == nullptr; });
}

void GameplaySessionController::Receive(NoteProcessResult result, const bool pressed)
{
    auto *const probe = launchRequest_.timingProbe;
    if (probe != nullptr)
        probe->BeforeImmediateCues(result.audioCues);
    audio_.PlayNow(result.audioCues);
    if (probe != nullptr)
        probe->AfterImmediateCues(result.audioCues);
    feedback_.push_back(GameplayNoteFeedback{pressed, std::move(result)});
}
