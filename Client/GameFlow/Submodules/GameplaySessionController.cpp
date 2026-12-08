#include "GameFlow/GameplaySessionController.h"
#include "Records/LocalOffsetStore.h"
#include <algorithm>
using namespace PhantomCore;

namespace
{
    bool IsKeyDownBeforeExit(const InputState &input, std::uint16_t key, bool beforeExit)
    {
        bool down = input.IsKeyDown(key);
        if (!beforeExit)
            return down;
        // The InputState snapshot includes the whole frame. Undo edges after
        // ESC so later releases cannot fail a Buzz tick at the exit time.
        const auto events = input.Events();
        for (auto event = events.rbegin(); event != events.rend(); ++event)
        {
            if (event->Type() == InputEventType::KeyPressed && event->Key() == VK_ESCAPE)
                break;
            if (event->Key() != key)
                continue;
            if (event->Type() == InputEventType::KeyPressed)
                down = false;
            else if (event->Type() == InputEventType::KeyReleased)
                down = true;
        }
        return down;
    }
} // namespace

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
    session_ = std::move(session);
    heldKeys_.reserve(session_->InputMapping().size());
    playbackRate_ = session_->Options().accelerate;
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
    static_cast<void>(PrepareAudioResources(services.audio));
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
    // A closed lifecycle: the helpers below change state_ in the middle of their work (restart, ESC, a Debug
    // freeze, a resume that starts at once) and re-read it right away, so they stay controller members.
    switch (state_)
    {
    case PlayState::Loading:
        UpdateLoading(context);
        break;
    case PlayState::Gameplay:
        UpdateGameplay(context);
        break;
    case PlayState::Pause:
        UpdatePause(context);
        break;
    case PlayState::Ending:
        break;
    }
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
    const auto exitTicks = ExitTicks(context.input);
    ProcessRhythmInput(context, exitTicks);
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
    UpdateSession(context.input, time_, exitTicks.has_value());
    audio_.ApplyAutomation(session_->EvaluateAutomation(time_));
    if (!exitTicks && timer_.CurrentState() == RhythmTimer::State::Running)
        audio_.ScheduleMetronome(session_->metronomeBeats, time_, playbackRate_, timer_);
    if (exitTicks)
    {
        if (IsPatternComplete())
            EnterEnding(PlayEndReason::Completed);
        else
            PauseAt(*exitTicks, true);
        return;
    }
    UpdateCompletion(context.deltaSeconds);
}
std::optional<std::int64_t> GameplaySessionController::ExitTicks(const InputState &input) const
{
    for (const auto &event : input.Events())
        if (event.Type() == InputEventType::KeyPressed && event.Key() == VK_ESCAPE &&
            event.performanceCounterTicks >= gameplayStartTicks_)
            return event.performanceCounterTicks;
    return std::nullopt;
}
void GameplaySessionController::UpdateCompletion(const double deltaSeconds)
{
    // Completion is only detected while the song clock runs without the pause menu.
    if (pauseMenuOpen_ || timer_.CurrentState() != RhythmTimer::State::Running)
        return;
    if (debugMode_ || !IsPatternComplete())
        return;
    completedElapsedSeconds_ += deltaSeconds;
    if (completedElapsedSeconds_ >= 3.0)
        EnterEnding(PlayEndReason::Completed);
}
std::string_view GameplaySessionController::ErrorMessage() const noexcept
{
    if (chartError_)
        return chartError_->cause;
    if (session_ && !session_->AutomationError().empty())
        return session_->AutomationError();
    return audio_.Error();
}
GameplayErrorSource GameplaySessionController::ErrorSource() const noexcept
{
    if (chartError_)
        return GameplayErrorSource::Chart;
    if (session_ && !session_->AutomationError().empty())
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
    // (start, resume, rewind, retry) runs ahead of chart time by the accumulated change.
    const RhythmDuration delta{static_cast<std::int64_t>(applied) * 1000};
    audio_.SetMusicLead(audio_.MusicLead() + delta);
    if (state_ == PlayState::Gameplay)
    {
        timer_.ShiftTimeline(-delta);
        time_ -= delta;
    }
    ++offsetRevision_;
    return true;
}

void GameplaySessionController::UpdateSession(const InputState &input,
                                              const RhythmTime time, bool beforeExit)
{
    heldKeys_.clear();
    // Capacity was reserved when the session was initialized.
    for (const auto &[key, action] : session_->InputMapping())
        if (IsKeyDownBeforeExit(input, key, beforeExit))
            heldKeys_.push_back(key);
    ConsumeResult(session_->Update(time, heldKeys_));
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

void GameplaySessionController::ConsumeResult(NoteProcessResult result, bool pressed)
{
    auto *const probe = launchRequest_.timingProbe;
    if (probe != nullptr)
        probe->BeforeImmediateCues(result.audioCues);
    audio_.PlayNow(result.audioCues);
    if (probe != nullptr)
        probe->AfterImmediateCues(result.audioCues);
    feedback_.push_back(GameplayNoteFeedback{pressed, std::move(result)});
}
