#include "GameFlow/Submodules/KeyboardInputSource.h"
#include "Mode/Submodules/PlaySession.h"
#include "Time/RhythmTimer.h"
#include <map>
#include <ranges>

using namespace PhantomCore;

namespace
{
    using InputMapping = std::map<PhysicalKey, NoteAction>;

    // Raw Input's snapshot is after the entire message batch. Undo the edges from the event on to recover the play
    // keys held just before it, including keys already held during Loading/Pause.
    [[nodiscard]] PhysicalKeySet HeldBefore(const InputState &input, const std::size_t event,
                                            const InputMapping &mapping)
    {
        PhysicalKeySet held;
        for (const auto &[key, action] : mapping)
            if (input.IsKeyDown(key))
                held.Insert(key);
        for (const auto &later : input.Events().subspan(event) | std::views::reverse)
        {
            const auto key = later.Key();
            if (!key || !mapping.contains(*key))
                continue;
            if (later.Type() == InputEventType::KeyPressed)
                held.Erase(*key);
            else
                held.Insert(*key);
        }
        return held;
    }

    [[nodiscard]] PlayKeyState KeysOf(const InputState &input, const InputMapping &mapping)
    {
        PlayKeyState keys;
        for (const auto &[key, action] : mapping)
        {
            if (input.IsKeyDown(key))
                keys.held.Insert(key);
            if (input.WasKeyPressed(key))
                keys.pressed.Insert(key);
        }
        return keys;
    }
} // namespace

void KeyboardInputSource::Judge(const PlayStretch &stretch, PlaySession &session, IPlayStepReceiver &receiver)
{
    const auto &input = stretch.input;
    const auto &mapping = session.InputMapping();
    keys_ = KeysOf(input, mapping);
    const auto events = input.Events();
    bool synchronized = false;
    for (std::size_t index = stretch.firstEvent; index < stretch.endEvent; ++index)
    {
        const auto &event = events[index];
        // Only key presses and releases carry a key.
        const auto key = event.Key();
        if (!key || event.performanceCounterTicks < stretch.startTicks)
            continue;
        if (!mapping.contains(*key))
            continue;
        const auto time = stretch.timer.Now(event.performanceCounterTicks);
        if (!synchronized)
        {
            receiver.Receive(session.UpdateHolding(time - RhythmDuration{1}, HeldBefore(input, index, mapping)), false);
            synchronized = true;
        }
        const bool pressed = event.Type() == InputEventType::KeyPressed;
        receiver.Receive(session.ProcessInput(*key, pressed ? InputEdge::Pressed : InputEdge::Released, time), pressed);
    }
    receiver.Receive(session.UpdateHolding(stretch.until, HeldBefore(input, stretch.heldBeforeEvent, mapping)), false);
}
