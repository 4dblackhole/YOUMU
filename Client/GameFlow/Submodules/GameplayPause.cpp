#include "GameFlow/GameplaySessionController.h"
#include "Contract/ContractFailure.h"
#include <algorithm>
#include <cmath>

using namespace PhantomCore;

namespace
{
    // A resume counts in for at most 3 seconds.
    constexpr RhythmDuration MaximumResumeLeadIn{3'000'000};

    void RequireLeadIn(const RhythmDuration leadIn) noexcept
    {
        if (leadIn < RhythmDuration{} || leadIn > MaximumResumeLeadIn)
            FailContract("Resume lead-in must be between 0 and 3 seconds.");
    }
} // namespace

void GameplaySessionController::OpenPauseMenu(const UpdateContext &context)
{
    // The play is over once it fails: no menu opens over the failure.
    const bool over = state_ == PlayState::Ending || state_ == PlayState::Failing;
    if (pauseMenuOpen_ || over)
        return;
    PauseAt(context.audio.CaptureClockSnapshot().performanceCounterTicks, true);
}
void GameplaySessionController::PauseAt(std::int64_t ticks, bool menuShown)
{
    StopClockAt(ticks);
    pauseMenuOpen_ = menuShown;
    session_->RecordPause(time_, menuShown);
}
void GameplaySessionController::StopClockAt(const std::int64_t ticks)
{
    if (state_ == PlayState::Gameplay)
    {
        time_ = timer_.Now(ticks);
        timer_.Pause(ticks);
    }
    state_ = PlayState::Pause;
    playbackRequested_ = false;
    playbackStart_.reset();
    // Release edges are not tracked while the pause menu owns the keyboard.
    restartHold_.reset();
    skipHold_.reset();
    // Transient samples are discarded, never resumed as background music.
    audio_.PauseMusicAndStopSamples();
}
bool GameplaySessionController::ResumeFromPause(const UpdateContext &context, RhythmDuration leadIn)
{
    RequireLeadIn(leadIn);
    if (!pauseMenuOpen_ || !CanContinue())
        return false;
    // Preserve note rules, judgement history and score. Only the transport moves; a zero lead-in
    // continues from the paused time.
    const auto target = time_ - leadIn;
    session_->RecordResume(time_, target);
    return ContinueAt(context, target);
}
void GameplaySessionController::MoveClock(const UpdateContext &context, const RhythmTime target)
{
    audio_.PauseMusicAndStopSamples();
    audio_.ResetAutomation();
    const auto clock = context.audio.CaptureClockSnapshot();
    timer_.Seek(target, clock.performanceCounterTicks);
    time_ = target;
    audio_.ApplyAutomation(automation_->Evaluate(target), target);
    feedback_.push_back(GameplayVisualReset{}); // Invalidate visuals only; Resume keeps domain state.
    completedElapsedSeconds_ = 0;
    playbackStart_.reset();
}
bool GameplaySessionController::ContinueAt(const UpdateContext &context, const RhythmTime target)
{
    MoveClock(context, target);
    playbackRequested_ = true;
    audio_.ResetPollDeadline();
    pauseMenuOpen_ = false;
    PrepareGameplay(context);
    return true; // Accepted once; seek completion is polled by the Pause state.
}
void GameplaySessionController::Stop(const UpdateContext &context)
{
    // A failure runs its own time: stopping the play does not stop it.
    const bool over = state_ == PlayState::Ending || state_ == PlayState::Failing;
    if (attemptStarted_ && !over)
        StopClockAt(context.audio.CaptureClockSnapshot().performanceCounterTicks);
}
void GameplaySessionController::Continue(const UpdateContext &context)
{
    if (attemptStarted_ && CanContinue())
        static_cast<void>(ContinueAt(context, time_));
}
void GameplaySessionController::MoveTo(const UpdateContext &context, const RhythmTime time, const bool play)
{
    LeaveFailing();
    Stop(context);
    if (!attemptStarted_ || !CanContinue())
        return;
    if (!inputSource_->MoveTo(*session_, time))
        return;
    MoveClock(context, time);
    if (play)
        Continue(context);
}
void GameplaySessionController::SetSpeed(const UpdateContext &context, const double speed)
{
    // Starting the music and the clock again together keeps them exactly in step; changing the pitch of the running
    // voice would move them apart by up to a mixer block each time.
    const bool playing = state_ == PlayState::Gameplay || playbackRequested_;
    if (playing)
        Stop(context);
    playbackRate_ = session_->Options().accelerate * speed;
    audio_.SetMusicSpeed(speed);
    if (playing)
        Continue(context);
}
bool GameplaySessionController::RewindFromPause(const UpdateContext &context, const std::size_t measures,
                                                const RhythmDuration leadIn)
{
    RequireLeadIn(leadIn);
    if (!pauseMenuOpen_ || !CanContinue())
        return false;
    if (measures == 0)
        FailContract("Rewind requires at least one measure.");
    const auto &starts = session_->Timing().measureStarts;
    RhythmTime target = std::min(initialTime_, time_);
    if (!starts.empty() && time_ >= starts.front())
    {
        const auto next = std::ranges::upper_bound(starts, time_);
        const auto index = static_cast<std::size_t>(std::distance(starts.begin(), next) - 1);
        target = starts[index > measures ? index - measures : 0];
    }
    // Use compiled measure starts, not a fixed duration or the current BPM.
    // The count-in before the target is that of a Resume from there, but never before the time a Rewind can go to.
    const auto start = std::max(target - leadIn, std::min({initialTime_, time_, target}));
    session_->Rewind(time_, target);
    if (start < target)
        session_->RecordResume(target, start);
    return ContinueAt(context, start);
}
const SkipSpan *GameplaySessionController::SkipSpanAt(const RhythmTime time) const noexcept
{
    if (state_ != PlayState::Gameplay || timer_.CurrentState() != RhythmTimer::State::Running)
        return nullptr;
    const SkipSpan *const span = skipSpans_.At(time);
    if (span == nullptr || !span->held)
        return span;
    // A hold that could not end before the target is not started, and the button does not ask for one.
    return time + skipSpans_.Hold() < span->target ? span : nullptr;
}
const SkipSpan *GameplaySessionController::SkipSpanAtTicks(const std::int64_t ticks) const noexcept
{
    // The clock is read only while it runs; SkipSpanAt answers for the other states.
    if (timer_.CurrentState() != RhythmTimer::State::Running)
        return nullptr;
    return SkipSpanAt(timer_.Now(ticks));
}
std::optional<RhythmTime> GameplaySessionController::SkipTarget() const noexcept
{
    if (skipHold_)
        return skipHold_->target;
    const SkipSpan *const span = SkipSpanAt(time_);
    return span != nullptr ? std::optional{span->target} : std::nullopt;
}
bool GameplaySessionController::Skip(const UpdateContext &context)
{
    const auto ticks = context.audio.CaptureClockSnapshot().performanceCounterTicks;
    const SkipSpan *const span = SkipSpanAtTicks(ticks);
    if (span == nullptr)
        return false;
    if (!span->held)
        return SkipTo(context, ticks, span->target);
    BeginSkipHold(ticks, *span, true);
    return false;
}
void GameplaySessionController::ReleaseSkipButton() noexcept
{
    if (skipHold_ && skipHold_->byButton)
        skipHold_.reset();
}
void GameplaySessionController::BeginSkipHold(const std::int64_t ticks, const SkipSpan &span,
                                              const bool byButton) noexcept
{
    if (!skipHold_)
        skipHold_ = SkipHold{{ticks, 0.0}, span.target, byButton};
}
bool GameplaySessionController::SkipTo(const UpdateContext &context, const std::int64_t ticks, const RhythmTime target)
{
    // Never backwards and never nowhere: the clock at the press or at the end of the hold may have reached the target.
    if (timer_.Now(ticks) >= target)
        return false;
    StopClockAt(ticks);
    // Nothing is judged between here and the target: every note before here has been judged and the next one is
    // SkipSpans::LeadIn after the target.
    session_->RecordSkip(time_, target);
    return ContinueAt(context, target);
}
void GameplaySessionController::RetryFromPause(const UpdateContext &)
{
    if (state_ != PlayState::Pause || retryFadeElapsed_)
        return;
    // The menu closes now; the attempt restarts once the screen has faded to black.
    pauseMenuOpen_ = false;
    retryFadeElapsed_ = 0.0;
}
bool GameplaySessionController::UpdatePendingRetry(const UpdateContext &context)
{
    if (!retryFadeElapsed_)
        return false;
    if (std::isfinite(context.deltaSeconds))
        *retryFadeElapsed_ += std::max(context.deltaSeconds, 0.0);
    if (*retryFadeElapsed_ < RetryFadeSeconds)
        return true;
    retryFadeElapsed_.reset();
    // Failed resources load again, and so does music the attempt dropped (it may read now).
    if (audio_.Resources() == AudioResourceState::Failed || audio_.MusicWarning())
    {
        RegisterAudio(context.audio);
        audio_.RestartResourcePolling();
    }
    ResetTimeline();
    return true;
}
void GameplaySessionController::RetireFromPause()
{
    if (state_ != PlayState::Pause)
        return;
    session_->RetireRemaining(time_);
    EnterEnding(PlayEndReason::Interrupted);
}
