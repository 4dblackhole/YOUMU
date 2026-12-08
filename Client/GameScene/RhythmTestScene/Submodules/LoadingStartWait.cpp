#include "LoadingStartWait.h"

#include "App/ControlKeys.h"

#include <Windows.h>
#include <algorithm>
#include <array>
#include <variant>

using namespace PhantomCore;

namespace
{
    struct KeyRange
    {
        std::uint16_t first, last;
    };
    // Kept keys besides Esc and the play screen's own (IsPlayScreenKey), as Virtual-Key ranges.
    constexpr std::array KeptKeys{
        KeyRange{VK_TAB, VK_TAB},             // Alt+Tab
        KeyRange{VK_SHIFT, VK_CAPITAL},       // Shift, Ctrl (the offset steps), Alt, Pause, Caps Lock
        KeyRange{VK_KANA, VK_IME_OFF},        // Han/Eng, Junja, Final, Hanja and the IME on/off keys
        KeyRange{VK_CONVERT, VK_MODECHANGE},  // The Japanese IME keys
        KeyRange{VK_SNAPSHOT, VK_SNAPSHOT},   // PrintScreen
        KeyRange{VK_LWIN, VK_APPS},           // Windows keys, the menu key
        KeyRange{VK_SLEEP, VK_SLEEP},
        KeyRange{VK_F7, VK_F8},               // The performance display, the Debug test restart
        KeyRange{VK_F12, VK_F12},             // The screenshot
        KeyRange{VK_NUMLOCK, VK_SCROLL},      // Num Lock, Scroll Lock
        KeyRange{VK_LSHIFT, VK_LAUNCH_APP2},  // Left and right modifiers, browser, volume, media and launch keys
        KeyRange{VK_PROCESSKEY, VK_PROCESSKEY}, // A key the IME took
        KeyRange{VK_OEM_ATTN, VK_OEM_BACKTAB}, // The Japanese keyboard's Eisu, Katakana and Hankaku/Zenkaku keys
    };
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
    const auto kept = [key](const KeyRange &range) { return key >= range.first && key <= range.last; };
    return key == VK_ESCAPE || IsPlayScreenKey(key) || std::ranges::any_of(KeptKeys, kept);
}

bool LoadingStartWait::StartsAttempt(const std::uint16_t key) const noexcept
{
    return playKeys_.Contains(key) || !KeepsWaiting(key);
}

// A new press of a start key. Events are edges, so a key held since the song select is none.
bool LoadingStartWait::StartKeyPressed(const InputState &input) const noexcept
{
    for (const auto &event : input.Events())
    {
        const auto *press = std::get_if<InputEvent::KeyPress>(&event.kind);
        if (press != nullptr && StartsAttempt(press->virtualKey))
            return true;
    }
    return false;
}

// Moving the mouse, a button or the wheel, or pressing a key that keeps the wait (an offset change). Letting go is not.
bool LoadingStartWait::Activity(const InputState &input) const noexcept
{
    for (const auto &event : input.Events())
    {
        if (const auto *press = std::get_if<InputEvent::KeyPress>(&event.kind))
        {
            if (!StartsAttempt(press->virtualKey))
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
