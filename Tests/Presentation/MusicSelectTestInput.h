#pragma once
#include "PhantomCore.h"
namespace PhantomCore
{
struct InputStateTestAccess
{
    static void Key(PhantomCore::InputState &input, std::uint16_t key, bool down)
    {
        input.SetKey(key, down, 1);
    }
    static void Begin(PhantomCore::InputState &input)
    {
        input.BeginUpdate();
    }
    static void Button(PhantomCore::InputState &input, bool down)
    {
        input.SetMouseButton(PhantomCore::MouseButton::Left, down, 1);
    }
    static void RightButton(PhantomCore::InputState &input, bool down)
    {
        input.SetMouseButton(PhantomCore::MouseButton::Right, down, 1);
    }
    static void AnyButton(PhantomCore::InputState &input, PhantomCore::MouseButton button, bool down)
    {
        input.SetMouseButton(button, down, 1);
    }
    static void AddWheel(PhantomCore::InputState &input, float turn)
    {
        input.AddMouseWheel(turn, 1);
    }
    // What the engine does when another program's window comes to the front.
    static void LoseWindow(PhantomCore::InputState &input)
    {
        input.Reset();
    }
    // A text event as the window's text input host records it while a field is focused.
    static void Text(PhantomCore::InputState &input, PhantomCore::TextInputEvent event)
    {
        input.SetTextRecording(true);
        input.PushTextEvent(std::move(event));
    }
    // The pointer at a window client pixel.
    static void Pixel(PhantomCore::InputState &input, PhantomCore::Point pixel)
    {
        input.SetMousePosition(static_cast<std::int32_t>(pixel.x), static_cast<std::int32_t>(pixel.y), true);
    }
    // The pointer outside the window.
    static void Leave(PhantomCore::InputState &input)
    {
        input.SetMousePosition(-1, -1, false);
    }
    static void Mouse(PhantomCore::InputState &input, PhantomCore::Point canvasPoint, float wheel)
    {
        input.SetMousePosition(static_cast<std::int32_t>(canvasPoint.x + 640),
                               static_cast<std::int32_t>(360 - canvasPoint.y), true);
        input.AddMouseWheel(wheel, 1);
    }
};
} // namespace PhantomCore
