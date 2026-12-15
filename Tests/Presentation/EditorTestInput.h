#pragma once

// Fills an InputState as the window does, for tests that drive the editor view one Update at a time.

#include "PhantomCore.h"

#include <cstddef>
#include <cstdint>

namespace PhantomCore
{
struct InputStateTestAccess
{
    static void Wheel(InputState &input, float delta)
    {
        Reset(input);
        input.AddMouseWheel(delta, 1);
    }
    // Moves the pointer without clearing what the frame already holds (a wheel turn).
    static void Move(InputState &input, int x, int y) { input.SetMousePosition(x, y, true); }
    static void WheelAt(InputState &input, float delta, int x, int y)
    {
        Wheel(input, delta);
        input.SetMousePosition(x, y, true);
    }
    // Holds a key down in the frame as it is (a press with Alt or Ctrl held).
    static void Hold(InputState &input, std::uint16_t key) { input.SetKey(key, true, 1); }
    static void Key(InputState &input, std::uint16_t key)
    {
        Reset(input);
        input.SetKey(key, true, 1);
    }
    // A new frame's input, as the window starts one: no key, press or text event is left from the last.
    static void Reset(InputState &input)
    {
        input.Reset();
        input.textEvents_.clear();
    }
    // A key pressed as the window reports it: its state and the edit key an open list or menu reads.
    static void EditKey(InputState &input, std::uint16_t key)
    {
        Reset(input);
        input.SetKey(key, true, 1);
        input.SetTextRecording(true);
        input.PushTextEvent(TextInputEvent{TextInputEvent::EditKey{key, false, false, false}});
    }
    static void Chord(InputState &input, std::uint16_t modifier, std::uint16_t key)
    {
        Reset(input);
        input.SetKey(modifier, true, 1);
        input.SetKey(key, true, 2);
    }
    static void RightClick(InputState &input, int x, int y)
    {
        Reset(input);
        input.SetMousePosition(x, y, true);
        input.SetMouseButton(MouseButton::Right, true, 1);
    }
    static void Click(InputState &input, int x, int y)
    {
        Reset(input);
        input.SetMousePosition(x, y, true);
        input.SetMouseButton(MouseButton::Left, true, 1);
    }
    // A left press stamped with QPC ticks, for double-click timing.
    static void ClickAt(InputState &input, int x, int y, std::int64_t ticks, std::int64_t frequency)
    {
        Reset(input);
        input.SetPerformanceCounterFrequency(frequency);
        input.SetMousePosition(x, y, true);
        input.SetMouseButton(MouseButton::Left, true, ticks);
    }
    // A frame with the left button still held over the point (no press, no release).
    static void Hold(InputState &input, int x, int y)
    {
        Reset(input);
        input.SetMousePosition(x, y, true);
        input.mouseButtonsDown_[static_cast<std::size_t>(MouseButton::Left)] = true;
    }
    // The frame after Click: the button comes up over the same point.
    // A right press and its release in the same frame over the point.
    static void RightTap(InputState &input, int x, int y)
    {
        Reset(input);
        input.SetMousePosition(x, y, true);
        input.SetMouseButton(MouseButton::Right, true, 1);
        input.SetMouseButton(MouseButton::Right, false, 2);
    }
    // The right button let go over the point (a right press's end).
    static void RightRelease(InputState &input, int x, int y)
    {
        Reset(input);
        input.SetMousePosition(x, y, true);
        input.mouseButtonsDown_[static_cast<std::size_t>(MouseButton::Right)] = true;
        input.SetMouseButton(MouseButton::Right, false, 2);
    }
    static void Release(InputState &input, int x, int y)
    {
        Reset(input);
        input.SetMousePosition(x, y, true);
        input.mouseButtonsDown_[static_cast<std::size_t>(MouseButton::Left)] = true;
        input.SetMouseButton(MouseButton::Left, false, 2);
    }
};
} // namespace PhantomCore
