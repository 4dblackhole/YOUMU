#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

// Gameplay control keys that are not play inputs, as Win32 Virtual-Keys.
// Holding the restart key for half a second restarts the attempt. The player may choose it in the
// options; it can be neither a play key, a fixed game control (IsReservedGameControlKey) nor a play-screen key.
inline constexpr std::uint16_t DefaultRestartKey = 0xC0; // VK_OEM_3: backquote (`)
// The skip key moves an attempt whose first note is far from the start to two seconds before that note (osu!'s
// SKIP). The player may choose it in Option.ini; Space is a fixed game control that no play key can take, so it is
// the default. Another choice follows the restart key's rules and differs from the restart key.
inline constexpr std::uint16_t DefaultSkipKey = 0x20; // VK_SPACE

// Keys the play screen itself uses when no play key takes them: the local offset's -/+ on the main row and the
// numeric pad, and the Debug build's clock freeze (DEBUG-01; F7 is the performance display, F8 a test restart key).
inline constexpr std::array<std::uint16_t, 2> LocalOffsetMinusKeys{0xBD, 0x6D}; // VK_OEM_MINUS, VK_SUBTRACT
inline constexpr std::array<std::uint16_t, 2> LocalOffsetPlusKeys{0xBB, 0x6B};  // VK_OEM_PLUS, VK_ADD
inline constexpr std::uint16_t DebugFreezeKey = 0x78;                           // VK_F9

// True when keys holds key.
[[nodiscard]] constexpr bool HasKey(const std::array<std::uint16_t, 2> &keys, const std::uint16_t key) noexcept
{
    return std::ranges::find(keys, key) != keys.end();
}
// True for a key the play screen uses itself, which neither the restart key nor the skip key may take.
[[nodiscard]] constexpr bool IsPlayScreenKey(const std::uint16_t key) noexcept
{
    return HasKey(LocalOffsetMinusKeys, key) || HasKey(LocalOffsetPlusKeys, key) || key == DebugFreezeKey;
}
