#include "GameFlow/GameplaySessionController.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace PhantomCore;

namespace
{
    // Playing starts 20 ms (1/50 s) after the schedule, the same on the performance counter and the DSP clock.
    constexpr std::uint64_t StartReserveDivisor = 50;
} // namespace

bool GameplaySessionController::PrepareResources(const UpdateContext &context)
{
    // Ready and Failed are latched; only the transition is handled here.
    const auto previous = audio_.Resources();
    if (previous != AudioResourceState::Loading)
        return previous == AudioResourceState::Ready;
    const auto prepared = audio_.PollResources(context.totalSeconds);
    if (prepared == AudioResourceState::Failed)
    {
        FailPlaybackPreparation();
        return false;
    }
    return prepared == AudioResourceState::Ready;
}

void GameplaySessionController::UpdateLoading(const UpdateContext &context)
{
    if (context.input.WasKeyPressed(VK_ESCAPE))
    {
        OpenPauseMenu(context);
        return;
    }
    if (sessionInitialized_)
        ProcessLocalOffsetKeys(context.input);
    if (PrepareResources(context))
        PrepareGameplay(context);
}

void GameplaySessionController::UpdatePause(const UpdateContext &context)
{
    if (!PrepareResources(context))
        return;
    if (playbackRequested_)
    {
        // ESC cancels the pending start at its frozen target. Record the newly
        // shown menu too, including a Debug freeze resume or SKIP that was not yet practice.
        if (context.input.WasKeyPressed(VK_ESCAPE))
        {
            PauseAt(context.audio.CaptureClockSnapshot().performanceCounterTicks, true);
            return;
        }
        PrepareGameplay(context);
    }
    else if (!pauseMenuOpen_)
    {
        if (context.input.WasKeyPressed(VK_ESCAPE))
            OpenPauseMenu(context);
        else
            ProcessControlKeys(context);
    }
}

void GameplaySessionController::PrepareGameplay(const UpdateContext &context)
{
    using Preparation = AudioResourceState;
    if (!playbackRequested_)
        return;
    if (playbackStart_)
    {
        const auto now = context.audio.CaptureClockSnapshot();
        if (now.performanceCounterTicks < playbackStart_->performanceCounterTicks)
            return;
        // QPC and DSP were scheduled for the same future instant. Frames that
        // arrive after it retain the actual elapsed time rather than restarting.
        const auto startTicks = playbackStart_->performanceCounterTicks;
        timer_.Resume(startTicks);
        EnterGameplay(startTicks);
        return;
    }
    const auto prepared = audio_.PrepareMusicAt(context.totalSeconds, time_, debugMode_);
    if (prepared == Preparation::Loading)
        return;
    if (prepared == Preparation::Failed)
    {
        FailPlaybackPreparation();
        return;
    }
    if (startHeld_)
        return;
    ScheduleGameplay(context);
}

void GameplaySessionController::FailPlaybackPreparation()
{
    playbackRequested_ = false;
    playbackStart_.reset();
    audio_.StopAllVoices();
    state_ = PlayState::Pause;
    pauseMenuOpen_ = true;
    session_->RecordPause(time_, true);
}

void GameplaySessionController::ScheduleGameplay(const UpdateContext &context)
{
    // A device the game asked for alone and let go of while its window was behind another program's is taken again
    // before the clocks are read: the reserve below then runs on the stream that plays the chart, not across the gap of
    // opening it. Its result is the audio system's to tell (the shared output plays on when the device cannot be held).
    if (!context.audio.ExclusiveOutputHeld())
        static_cast<void>(context.audio.SetExclusiveOutputHeld(true));
    audio_.ApplyAutomation(automation_->Evaluate(time_), time_);
    auto start = context.audio.CaptureClockSnapshot();
    // Reserve the same time on both clocks; a DSP-only lead makes music late.
    if (!debugMode_)
    {
        start.performanceCounterTicks += start.performanceCounterFrequency / StartReserveDivisor;
        start.dspClock += static_cast<std::uint64_t>(std::max(start.sampleRate, 0)) / StartReserveDivisor;
    }
    timer_.Start(start.performanceCounterTicks, start.performanceCounterFrequency, time_, playbackRate_);
    timer_.Pause(start.performanceCounterTicks);
    timer_.AnchorDspClock(time_, start.dspClock, start.sampleRate);
    audioDrift_.Reset();
    if (launchRequest_.timingProbe != nullptr)
        launchRequest_.timingProbe->OnClockAnchored(start, time_, playbackRate_);
    SeekScheduledSounds();
    ScheduleSounds();
    if (!debugMode_ && !audio_.StartPreparedMusic(time_, timer_))
    {
        FailPlaybackPreparation();
        return;
    }
    if (debugMode_)
    {
        if (!ReferenceTimeDebug)
            timer_.Resume(start.performanceCounterTicks);
        EnterGameplay(start.performanceCounterTicks);
    }
    else
        playbackStart_ = start;
}

void GameplaySessionController::EnterGameplay(const std::int64_t startTicks)
{
    // Input before the clock started (during Loading or Pause) is never judged.
    gameplayStartTicks_ = startTicks;
    playbackStart_.reset();
    playbackRequested_ = false;
    pauseMenuOpen_ = false;
    state_ = PlayState::Gameplay;
    attemptStarted_ = true;
}

void GameplaySessionController::Finish(const PlayEndReason reason, const bool failed)
{
    if (failed && reason == PlayEndReason::Completed && !debugMode_)
        EnterFailing();
    else
        EnterEnding(reason);
}

void GameplaySessionController::EnterFailing()
{
    state_ = PlayState::Failing;
    failingElapsed_ = 0;
    playbackRequested_ = false;
    playbackStart_.reset();
    pauseMenuOpen_ = false;
    // A restart key already held goes on counting; a rest's skip does not.
    skipHold_.reset();
    // time_ stays where the play failed; nothing is judged from here on.
    timer_.Stop();
    audio_.Fail();
}

void GameplaySessionController::LeaveFailing()
{
    if (state_ != PlayState::Failing)
        return;
    state_ = PlayState::Pause;
    restartHold_.reset();
    audio_.PauseMusicAndStopSamples();
}

void GameplaySessionController::UpdateFailing(const UpdateContext &context)
{
    // As in a play: held for its time, the restart key starts the attempt over, and the failed one leaves no result.
    if (RestartHoldCompleted(context))
    {
        ResetTimeline();
        return;
    }
    if (std::isfinite(context.deltaSeconds))
        failingElapsed_ += std::max(context.deltaSeconds, 0.0);
    const bool skipped = context.input.WasKeyPressed(VK_ESCAPE) || context.input.WasKeyPressed(VK_RETURN);
    // A restart key that is being held is not cut off by the end of the failure.
    const bool over = failingElapsed_ >= FailingDuration && !restartHold_;
    if (skipped || over)
        EnterEnding(PlayEndReason::Completed);
}

void GameplaySessionController::EnterEnding(PlayEndReason reason)
{
    if (state_ == PlayState::Ending)
        return;
    // The music of a play that failed was cut where it failed.
    const bool failed = state_ == PlayState::Failing;
    state_ = PlayState::Ending;
    playbackRequested_ = false;
    playbackStart_.reset();
    pauseMenuOpen_ = false;
    // A completed play's music goes on into the result screen; a retired one was paused and stops with the rest, and so
    // do a replay at another speed than the song's and a play that failed.
    const bool ownSpeed = playbackRate_ == session_->Options().accelerate;
    const bool playedThrough = reason == PlayEndReason::Completed && !failed;
    if (playedThrough && ownSpeed)
        continuingMusic_ = audio_.ReleaseMusic(time_, playbackRate_);
    audio_.StopAllVoices();
    // Preserve the displayed end time, while stopping the judgement clock.
    timer_.Stop();
    result_ = session_->TakeResult(reason, time_, LocalOffsetOf(offsetChangeMs_));
}
