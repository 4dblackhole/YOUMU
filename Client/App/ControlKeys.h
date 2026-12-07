#pragma once

#include <cstdint>

// Gameplay control keys that are not play inputs, as Win32 Virtual-Keys.
// Holding the restart key for half a second restarts the attempt. The player may choose it in the
// options; it can be neither a play key nor a fixed game control (IsReservedGameControlKey).
inline constexpr std::uint16_t DefaultRestartKey = 0xC0; // VK_OEM_3: backquote (`)
// The skip key moves an attempt whose first note is far from the start to two seconds before that note (osu!'s
// SKIP). The player may choose it in Option.ini; Space is a fixed game control that no play key can take, so it is
// the default. It can be neither a play key, Escape, F7 nor the restart key.
inline constexpr std::uint16_t DefaultSkipKey = 0x20; // VK_SPACE
