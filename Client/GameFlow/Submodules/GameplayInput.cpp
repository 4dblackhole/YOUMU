#include "GameFlow/GameplaySessionController.h"
#include <algorithm>
#include <cmath>

using namespace PhantomCore;

void GameplaySessionController::ResetTimeline()
{
    feedback_.push_back(GameplayVisualReset{});
    restartHoldStart_.reset();
    session_->Reset();
    audio_.PauseMusicAndStopSamples();
    audio_.ResetAutomation();
    timer_.Stop();
    time_ = initialTime_;
    state_ = PlayState::Loading;
    attemptStarted_ = false;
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
constexpr std::int64_t RestartHoldDivisor = 2;
// Debug builds freeze and resume the clock with F9 (DEBUG-01). Space is the skip key's default, and F7 and F8 are
// taken (performance display, tests' restart key). A play key bound to F9 plays notes instead.
constexpr std::uint16_t DebugFreezeKey = VK_F9;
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
            restartHoldStart_.reset();
            continue;
        }
        if (event.Type() != InputEventType::KeyPressed || restartHoldStart_)
            continue;
        // A key still held from the previous restart, or from before the clock started, never counts.
        if (event.performanceCounterTicks <= restartHoldIgnoreTicks_)
            continue;
        if (state_ == PlayState::Gameplay && event.performanceCounterTicks < gameplayStartTicks_)
            continue;
        restartHoldStart_ = event.performanceCounterTicks;
    }
    if (!restartHoldStart_ || !input.IsKeyDown(restartKey))
    {
        restartHoldStart_.reset();
        return false;
    }
    const auto now = context.audio.CaptureClockSnapshot();
    const auto heldTicks = now.performanceCounterTicks - *restartHoldStart_;
    const auto holdTicks = std::max<std::int64_t>(now.performanceCounterFrequency / RestartHoldDivisor, 1);
    restartHoldProgress_ = std::clamp(static_cast<double>(heldTicks) / static_cast<double>(holdTicks), 0.0, 1.0);
    if (heldTicks < holdTicks)
        return false;
    // Holding the key on after the restart must not restart again until it is released and pressed anew.
    restartHoldIgnoreTicks_ = now.performanceCounterTicks;
    restartHoldStart_.reset();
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
    if (input.IsKeyDown(VK_LMENU) || input.IsKeyDown(VK_RMENU))
        return 1;
    if (input.IsKeyDown(VK_LSHIFT) || input.IsKeyDown(VK_RSHIFT))
        return 20;
    return 5;
}

void GameplaySessionController::ProcessLocalOffsetKeys(const InputState &input)
{
    for (const auto &event : input.Events())
    {
        const auto *press = std::get_if<InputEvent::KeyPress>(&event.kind);
        if (press == nullptr)
            continue;
        const std::uint16_t key = press->virtualKey;
        const bool plus = key == VK_OEM_PLUS || key == VK_ADD;
        const bool minus = key == VK_OEM_MINUS || key == VK_SUBTRACT;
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
        session_->RecordControl({PlayControlType::Pause, time_, time_});
    }
    else if (timer_.CurrentState() == State::Paused)
    {
        if (debugMode_)
        {
            timer_.Resume(ticks);
            const auto clock = context.audio.CaptureClockSnapshot();
            timer_.AnchorDspClock(timer_.Now(clock.performanceCounterTicks), clock.dspClock, clock.sampleRate);
            return;
        }
        // Keep accepting note input while frozen, but wait for music seek and
        // the shared QPC/DSP start deadline when returning to normal playback.
        state_ = PlayState::Pause;
        static_cast<void>(ContinueAt(context, time_, PlayControlType::Resume));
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
            static_cast<std::int64_t>(std::llround(deltaSeconds * 1'000'000.0));
    }
    if (input.IsKeyDown(static_cast<std::uint16_t>('2')))
    {
        deltaMicroseconds +=
            static_cast<std::int64_t>(std::llround(deltaSeconds * 1'000'000.0));
    }
    if (input.WasKeyPressed(static_cast<std::uint16_t>('3')))
    {
        deltaMicroseconds -= 1000;
    }
    if (input.WasKeyPressed(static_cast<std::uint16_t>('4')))
    {
        deltaMicroseconds += 1000;
    }
    if (deltaMicroseconds == 0)
    {
        return;
    }

    const auto before = timer_.Now(clock.performanceCounterTicks);
    const auto after = before + RhythmDuration{deltaMicroseconds};
    audio_.PauseMusicAndStopSamples();
    if (after < before)
    {
        feedback_.push_back(GameplayVisualReset{});
        session_->RewindJudgements(after);
        audio_.ResetAutomation();
    }
    timer_.Seek(after, clock.performanceCounterTicks);
    timer_.AnchorDspClock(after, clock.dspClock, clock.sampleRate);
    audio_.SeekMetronome(session_->metronomeBeats, after);
}

void GameplaySessionController::ProcessRhythmInput(const UpdateContext &context,
                                                   std::optional<std::int64_t> exitTicks)
{
    const auto &input = context.input;
    bool synchronized = false;
    const auto events = input.Events();
    for (std::size_t eventIndex = 0; eventIndex < events.size(); ++eventIndex)
    {
        const auto &event = events[eventIndex];
        if (event.performanceCounterTicks < gameplayStartTicks_)
            continue;
        if (exitTicks && event.performanceCounterTicks > *exitTicks)
            break;
        if (event.Type() == InputEventType::KeyPressed && event.Key() == VK_ESCAPE)
            break;
        // Only key presses and releases carry a key.
        const auto key = event.Key();
        if (!key)
        {
            continue;
        }
        const bool pressed = event.Type() == InputEventType::KeyPressed;
        if (pressed && *key == launchRequest_.skipKey && CanSkipAt(event.performanceCounterTicks))
        {
            // Judge earlier edges on the running clock; later edges wait for the seek, as after Resume.
            UpdateBeforeInput(input, eventIndex, timer_.Now(event.performanceCounterTicks));
            static_cast<void>(SkipAt(context, event.performanceCounterTicks));
            break;
        }
        if constexpr (ReferenceTimeDebug)
        {
            if (pressed && *key == DebugFreezeKey && !session_->InputMapping().contains(*key))
            {
                // Process earlier edges on the running clock before freezing;
                // later edges in this batch use the exact frozen chart time.
                UpdateBeforeInput(input, eventIndex, timer_.Now(event.performanceCounterTicks));
                ToggleDebugTimeline(context, event.performanceCounterTicks);
                synchronized = false;
                if (state_ != PlayState::Gameplay)
                    break;
                continue;
            }
        }
        if (!session_->InputMapping().contains(*key))
            continue;
        const auto edge = event.Type() == InputEventType::KeyPressed
                              ? InputEdge::Pressed
                              : InputEdge::Released;
        const auto eventTime = timer_.Now(event.performanceCounterTicks);
        if (!synchronized)
        {
            UpdateBeforeInput(input, eventIndex, eventTime);
            synchronized = true;
        }
        NoteProcessResult result = session_->ProcessInput(*key, edge, eventTime);
        ConsumeResult(std::move(result), edge == InputEdge::Pressed);
    }
}

void GameplaySessionController::UpdateBeforeInput(const InputState &input,
                                                  const std::size_t eventIndex,
                                                  const RhythmTime time)
{
    // Raw Input's snapshot is after the entire message batch. Undo this edge
    // and every later edge to recover the physical state immediately before
    // the first judged input, including keys already held during Loading/Pause.
    heldKeys_.clear();
    const auto remaining = input.Events().subspan(eventIndex);
    for (const auto &[key, action] : session_->InputMapping())
    {
        bool down = input.IsKeyDown(key);
        for (auto event = remaining.rbegin(); event != remaining.rend(); ++event)
            if (event->Key() == key)
            {
                if (event->Type() == InputEventType::KeyPressed)
                    down = false;
                else if (event->Type() == InputEventType::KeyReleased)
                    down = true;
            }
        if (down)
            heldKeys_.push_back(key);
    }
    if (time != RhythmTime::min())
        ConsumeResult(session_->Update(time - RhythmDuration{1}, heldKeys_));
}
