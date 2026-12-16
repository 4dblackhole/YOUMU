#include "GameFlow/GameplaySessionController.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace PhantomCore;

namespace
{
    // A resume counts in for at most 3 seconds.
    constexpr RhythmDuration MaximumResumeLeadIn{3'000'000};
} // namespace

void GameplaySessionController::OpenPauseMenu(const UpdateContext &context)
{
    if (pauseMenuOpen_ || state_ == PlayState::Ending)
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
    // Transient samples are discarded, never resumed as background music.
    audio_.PauseMusicAndStopSamples();
}
bool GameplaySessionController::ResumeFromPause(const UpdateContext &context, RhythmDuration leadIn)
{
    if (leadIn < RhythmDuration{} || leadIn > MaximumResumeLeadIn)
        throw std::invalid_argument("Resume lead-in must be between 0 and 3 seconds.");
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
    audio_.ApplyAutomation(session_->EvaluateAutomation(target));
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
    if (attemptStarted_ && state_ != PlayState::Ending)
        StopClockAt(context.audio.CaptureClockSnapshot().performanceCounterTicks);
}
void GameplaySessionController::Continue(const UpdateContext &context)
{
    if (attemptStarted_ && CanContinue())
        static_cast<void>(ContinueAt(context, time_));
}
void GameplaySessionController::MoveTo(const UpdateContext &context, const RhythmTime time, const bool play)
{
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
bool GameplaySessionController::RewindFromPause(const UpdateContext &context, std::size_t measures)
{
    if (!pauseMenuOpen_ || !CanContinue())
        return false;
    if (measures == 0)
        throw std::invalid_argument("Rewind requires at least one measure.");
    const auto &spans = session_->Timeline().MeasureSpans();
    RhythmTime target = std::min(initialTime_, time_);
    if (!spans.empty() && time_ >= spans.front().begin)
    {
        const auto next = std::ranges::upper_bound(spans, time_, {}, &MusicalTimeline::MeasureTimeSpan::begin);
        const auto index = static_cast<std::size_t>(std::distance(spans.begin(), next) - 1);
        target = spans[index > measures ? index - measures : 0].begin;
    }
    // Use compiled measure starts, not a fixed duration or the current BPM.
    session_->Rewind(time_, target);
    return ContinueAt(context, target);
}
std::optional<RhythmTime> GameplaySessionController::SkipTarget() const noexcept
{
    if (!firstNoteTime_ || *firstNoteTime_ < SkipMinimumFirstNote)
        return std::nullopt;
    if (state_ != PlayState::Gameplay || timer_.CurrentState() != RhythmTimer::State::Running)
        return std::nullopt;
    const auto target = *firstNoteTime_ - SkipLeadIn;
    if (time_ >= target)
        return std::nullopt;
    return target;
}
bool GameplaySessionController::Skip(const UpdateContext &context)
{
    return SkipAt(context, context.audio.CaptureClockSnapshot().performanceCounterTicks);
}
bool GameplaySessionController::CanSkipAt(const std::int64_t ticks) const
{
    // SkipTarget looks at the last frame's clock; the press itself must also come before the target.
    const auto target = SkipTarget();
    return target && timer_.Now(ticks) < *target;
}
bool GameplaySessionController::SkipAt(const UpdateContext &context, const std::int64_t ticks)
{
    if (!CanSkipAt(ticks))
        return false;
    const auto target = *SkipTarget();
    StopClockAt(ticks);
    // Nothing is judged between here and the target: every note is at least SkipLeadIn later.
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
