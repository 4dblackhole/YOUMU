#pragma once

// Finds the engine's window of this test process, for tests that send it what Windows would.

#include <Windows.h>

// This process's engine window; null when it has none. Another program running the engine (the game, another test)
// has a window of the same class, so the class alone does not find this one.
[[nodiscard]] inline HWND FindOwnEngineWindow()
{
    constexpr wchar_t ClassName[] = L"PhantomCore.D3D12.Window";
    for (HWND window = FindWindowExW(nullptr, nullptr, ClassName, nullptr); window != nullptr;
         window = FindWindowExW(nullptr, window, ClassName, nullptr))
    {
        DWORD process{};
        GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId())
            return window;
    }
    return nullptr;
}
