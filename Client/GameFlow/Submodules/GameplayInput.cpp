#include "GameFlow/GameplaySessionController.h"
#include "App/ControlKeys.h"
#include <algorithm>
#include <cmath>
#include <iterator>

using namespace PhantomCore;

void GameplaySessionController::ResetTimeline()
{
    feedback_.push_back(GameplayVisualReset{});
    restartHold_.reset();
    skipHold_.reset();
    session_->Reset();
    audio_.PauseMusicAndStopSamples();
    audio_.ResetAutomation();
    timer_.Stop();
    time_ = initialTime_;
    state_ = PlayState::Loading;
    attemptStarted_ = false;
    ++restarts_;
    result_.reset();
    playbackStart_.reset();
    playbackRequested_ = true;
    pauseMenuOpen_ = false;
    completedElapsedSeconds_ = 0;
    audio_.ResetPollDeadline();
}

namespace
{
// The restart key (the options' choice, frozen in the launch request) restarts the attempt, but only
// after it has been held for half a second.
constexpr std::chrono::milliseconds RestartHoldTime{500};
// The local offset keys step by 5 ms, finely (Ctrl) by 1 and coarsely (Shift) by 20.
constexpr std::int32_t LocalOffsetStepMilliseconds = 5, LocalOffsetFineStepMilliseconds = 1,
                       LocalOffsetCoarseStepMilliseconds = 20;
// The paused timeline moves while 1 or 2 is held and by one tap of 3 or 4.
constexpr double MicrosecondsPerSecond = 1'000'000.0;
constexpr std::int64_t TimelineTapMicroseconds = 1000;

// How much of holdTime a control that went down at QPC `start` has been held at `now`, 0..1.
[[nodiscard]] double HeldFraction(const std::int64_t start, const AudioClockSnapshot &now,
                                  const std::chrono::milliseconds holdTime) noexcept
{
    const auto heldTicks = now.performanceCounterTicks - start;
    const auto holdTicks = std::max<std::int64_t>(now.performanceCounterFrequency * holdTime.count() / 1000, 1);
    return std::clamp(static_cast<double>(heldTicks) / static_cast<double>(holdTicks), 0.0, 1.0);
}
} // namespace

bool GameplaySessionController::RestartHoldCompleted(const UpdateContext &context)
{
    const auto &input = context.input;
    const auto restartKey = launchRequest_.restartKey;
    // Follow the ordered press/release edges so the hold starts at the physical press time.
    for (const auto &event : input.Events())
    {
        if (event.Key() != restartKey)
            continue;
        if (event.Type() == InputEventType::KeyReleased)
        {
            restartHold_.reset();
            continue;
        }
        if (event.Type() != InputEventType::KeyPressed || restartHold_)
            continue;
        // A key still held from the previous restart, or from before the clock started, never counts.
        if (event.performanceCounterTicks <= restartHoldIgnoreTicks_)
            continue;
        if (state_ == PlayState::Gameplay && event.performanceCounterTicks < gameplayStartTicks_)
            continue;
        restartHold_ = ControlHold{event.performanceCounterTicks};
    }
    if (!restartHold_ || !input.IsKeyDown(restartKey))
    {
        restartHold_.reset();
        return false;
    }
    const auto now = context.audio.CaptureClockSnapshot();
    restartHold_->progress = HeldFraction(restartHold_->start, now, RestartHoldTime);
    if (restartHold_->progress < 1.0)
        return false;
    // Holding the key on after the restart must not restart again until it is released and pressed anew.
    restartHoldIgnoreTicks_ = now.performanceCounterTicks;
    restartHold_.reset();
    return true;
}

void GameplaySessionController::ProcessControlKeys(const UpdateContext &context)
{
    ProcessLocalOffsetKeys(context.input);
    if (RestartHoldCompleted(context))
        ResetTimeline();
}

std::int32_t GameplaySessionController::LocalOffsetStepMs(const InputState &input) noexcept
{
    if (input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL))
        return LocalOffsetFineStepMilliseconds;
    if (input.IsKeyDown(VK_LSHIFT) || input.IsKeyDown(VK_RSHIFT))
        return LocalOffsetCoarseStepMilliseconds;
    return LocalOffsetStepMilliseconds;
}

void GameplaySessionController::ProcessLocalOffsetKeys(const InputState &input)
{
    for (const auto &event : input.Events())
    {
        const auto *press = std::get_if<InputEvent::KeyPress>(&event.kind);
        if (press == nullptr)
            continue;
        const std::uint16_t key = press->virtualKey;
        const bool plus = HasKey(LocalOffsetPlusKeys, key);
        const bool minus = HasKey(LocalOffsetMinusKeys, key);
        if (!plus && !minus)
            continue;
        // A key bound to the mode plays notes instead.
        if (session_->InputMapping().contains(key))
            continue;
        const auto step = LocalOffsetStepMs(input);
        static_cast<void>(AdjustLocalOffset(plus ? step : -step));
    }
}

void GameplaySessionController::ToggleDebugTimeline(const UpdateContext &context,
                                                    std::int64_t ticks)
{
    if constexpr (!ReferenceTimeDebug)
        return;
    using State = RhythmTimer::State;
    if (timer_.CurrentState() == State::Running)
    {
        time_ = timer_.Now(ticks);
        timer_.Pause(ticks);
        audio_.PauseMusicAndStopSamples();
        session_->RecordPause(time_, false);
    }
    else if (timer_.CurrentState() == State::Paused)
    {
        if (debugMode_)
        {
            timer_.Resume(ticks);
            const auto clock = context.audio.CaptureClockSnapshot();
            time_ = timer_.Now(clock.performanceCounterTicks);
            timer_.AnchorDspClock(time_, clock.dspClock, clock.sampleRate);
            SeekScheduledSounds(); // The freeze stopped what was waiting.
            return;
        }
        // Keep accepting note input while frozen, but wait for music seek and
        // the shared QPC/DSP start deadline when returning to normal playback.
        state_ = PlayState::Pause;
        session_->RecordResume(time_, time_);
        static_cast<void>(ContinueAt(context, time_));
    }
}

void GameplaySessionController::ProcessDebugTimeline(const InputState &input,
                                                     const AudioClockSnapshot &clock,
                                                     const double deltaSeconds)
{
    if constexpr (!ReferenceTimeDebug)
        return;
    if (timer_.CurrentState() != RhythmTimer::State::Paused)
        return;

    std::int64_t deltaMicroseconds{};
    if (input.IsKeyDown(static_cast<std::uint16_t>('1')))
    {
        deltaMicroseconds -=
            static_cast<std::int64_t>(std::llround(deltaSeconds * MicrosecondsPerSecond));
    }
    if (input.IsKeyDown(static_cast<std::uint16_t>('2')))
    {
        deltaMicroseconds +=
            static_cast<std::int64_t>(std::llround(deltaSeconds * MicrosecondsPerSecond));
    }
    if (input.WasKeyPressed(static_cast<std::uint16_t>('3')))
    {
        deltaMicroseconds -= TimelineTapMicroseconds;
    }
    if (input.WasKeyPressed(static_cast<std::uint16_t>('4')))
    {
        deltaMicroseconds += TimelineTapMicroseconds;
    }
    if (deltaMicroseconds == 0)
    {
        return;
    }

    const auto before = timer_.Now(clock.performanceCounterTicks);
    const auto after = before + RhythmDuration{deltaMicroseconds};
    audio_.PauseMusicAndStopSamples();
    session_->DropReplay();
    if (after < before)
    {
        feedback_.push_back(GameplayVisualReset{});
        session_->RewindJudgements(after);
        audio_.ResetAutomation();
    }
    timer_.Seek(after, clock.performanceCounterTicks);
    timer_.AnchorDspClock(after, clock.dspClock, clock.sampleRate);
    audio_.SeekMetronome(session_->metronomeBeats, after);
    audio_.SeekKnownCues(after);
}

bool GameplaySessionController::IsEscapePress(const InputEvent &event) noexcept
{
    return event.Type() == InputEventType::KeyPressed && event.Key() == VK_ESCAPE;
}

std::size_t GameplaySessionController::EventsBeforeExit(const InputState &input,
                                                        const std::optional<std::int64_t> exitTicks) const
{
    const auto events = input.Events();
    if (!exitTicks)
        return events.size();
    const auto exit = std::ranges::find_if(events, [&](const InputEvent &event) {
        if (event.performanceCounterTicks < gameplayStartTicks_)
            return false;
        return event.performanceCounterTicks > *exitTicks || IsEscapePress(event);
    });
    return static_cast<std::size_t>(std::distance(events.begin(), exit));
}

void GameplaySessionController::JudgeInput(const InputState &input, const std::size_t first, const std::size_t end,
                                           const RhythmTime until)
{
    inputSource_->Judge({input, first, end, timer_, gameplayStartTicks_, until}, *session_, *this);
}

std::size_t GameplaySessionController::ProcessTransportKeys(const UpdateContext &context, const std::size_t end)
{
    const auto &input = context.input;
    const auto events = input.Events();
    std::size_t judged = 0;
    // Judge earlier edges on the running clock, up to just before the control key.
    const auto judgeUntil = [&](const std::size_t index) {
        const auto time = timer_.Now(events[index].performanceCounterTicks);
        JudgeInput(input, judged, index, time - RhythmDuration{1});
        judged = index + 1;
    };
    for (std::size_t index = 0; index < end; ++index)
    {
        const auto &event = events[index];
        const auto ticks = event.performanceCounterTicks;
        if (ticks < gameplayStartTicks_)
            continue;
        const auto key = event.Key();
        if (event.Type() == InputEventType::KeyReleased)
        {
            // The skip key went up before its hold was full.
            if (key == launchRequest_.skipKey && skipHold_ && !skipHold_->byButton)
                skipHold_.reset();
            continue;
        }
        if (event.Type() != InputEventType::KeyPressed)
            continue;
        const SkipSpan *const span = key == launchRequest_.skipKey ? SkipSpanAtTicks(ticks) : nullptr;
        if (span != nullptr && !span->held)
        {
            // Later edges wait for the seek, as after Resume.
            judgeUntil(index);
            static_cast<void>(SkipTo(context, ticks, span->target));
            break;
        }
        // Only a press inside the rest counts; a key that was already down does not.
        if (span != nullptr)
            BeginSkipHold(ticks, *span, false);
        if constexpr (ReferenceTimeDebug)
        {
            if (key == DebugFreezeKey && !session_->InputMapping().contains(DebugFreezeKey))
            {
                // Later edges in this batch use the exact frozen chart time.
                judgeUntil(index);
                ToggleDebugTimeline(context, ticks);
                if (state_ != PlayState::Gameplay)
                    break;
            }
        }
    }
    return judged;
}

void GameplaySessionController::UpdateSkipHold(const UpdateContext &context, const AudioClockSnapshot &clock)
{
    if (!skipHold_)
        return;
    const bool down = skipHold_->byButton || context.input.IsKeyDown(launchRequest_.skipKey);
    const bool running = timer_.CurrentState() == RhythmTimer::State::Running; // Not in the Debug freeze.
    // time_ is this frame's clock, and every note before it has been judged.
    if (!down || !running || time_ >= skipHold_->target)
    {
        skipHold_.reset();
        return;
    }
    skipHold_->hold.progress = HeldFraction(skipHold_->hold.start, clock, SkipSpans::HoldTime);
    if (skipHold_->hold.progress < 1.0)
        return;
    const RhythmTime target = skipHold_->target;
    skipHold_.reset();
    static_cast<void>(SkipTo(context, clock.performanceCounterTicks, target));
}
