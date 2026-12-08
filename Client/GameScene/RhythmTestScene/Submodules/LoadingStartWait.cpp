#include "LoadingStartWait.h"

#include "App/ControlKeys.h"

#include <Windows.h>
#include <algorithm>
#include <array>
#include <variant>

using namespace PhantomCore;

namespace
{
    // The offset keys' step modifiers (Alt 1 ms, Shift 20 ms; Ctrl and Win are kept with them), and the tool keys:
    // F7 the performance display, F8 the Debug test restart, F12 the screenshot.
    constexpr std::array<std::uint16_t, 14> KeptKeys{
        VK_SHIFT, VK_LSHIFT, VK_RSHIFT, VK_CONTROL, VK_LCONTROL, VK_RCONTROL, VK_MENU,
        VK_LMENU, VK_RMENU,  VK_LWIN,   VK_RWIN,    VK_F7,       VK_F8,      VK_F12};
}

void LoadingStartWait::Begin(const bool idleWait) noexcept
{
    idleSeconds_ = 0;
    idleWait_ = idleWait;
    released_ = false;
}

void LoadingStartWait::Interrupt() noexcept
{
    idleSeconds_ = 0;
}

bool LoadingStartWait::Update(const InputState &input, const Frame &frame) noexcept
{
    // A start key starts at once, also over the plate, and stays decided for this loading screen.
    if (StartKeyPressed(input))
        released_ = true;
    if (released_)
        return false;
    if (!idleWait_)
        return frame.onPlate;
    const bool busy = !frame.windowActive || frame.onPlate;
    if (busy || Activity(input))
    {
        idleSeconds_ = 0;
        return true;
    }
    idleSeconds_ += frame.deltaSeconds;
    return idleSeconds_ < IdleSeconds;
}

bool LoadingStartWait::KeepsWaiting(const std::uint16_t key) noexcept
{
    return key == VK_ESCAPE || IsPlayScreenKey(key) || std::ranges::find(KeptKeys, key) != KeptKeys.end();
}

// A new press of a key that does not keep the wait. Events are edges, so a key held since the song select is none.
bool LoadingStartWait::StartKeyPressed(const InputState &input) noexcept
{
    for (const auto &event : input.Events())
    {
        const auto *press = std::get_if<InputEvent::KeyPress>(&event.kind);
        if (press != nullptr && !KeepsWaiting(press->virtualKey))
            return true;
    }
    return false;
}

// Moving the mouse, a button or the wheel, or pressing a key that keeps the wait (an offset change). Letting go is not.
bool LoadingStartWait::Activity(const InputState &input) noexcept
{
    for (const auto &event : input.Events())
    {
        if (const auto *press = std::get_if<InputEvent::KeyPress>(&event.kind))
        {
            if (KeepsWaiting(press->virtualKey))
                return true;
            continue;
        }
        const auto type = event.Type();
        const bool release = type == InputEventType::KeyReleased || type == InputEventType::MouseButtonReleased;
        if (!release)
            return true;
    }
    return false;
}
