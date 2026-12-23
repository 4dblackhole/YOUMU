#pragma once
#include "Texts/GameIdentity.h"
#include <string>
#include <string_view>

// The game window's title: the name and the version (ID-01.6), then "[mode]" when the run has a mode the player should
// see (the watch mode); empty for a normal run.
[[nodiscard]] inline std::wstring GameWindowTitle(const std::wstring_view mode)
{
    std::wstring title = std::wstring(GameName) + L" " + GameVersion;
    if (!mode.empty())
        title.append(L" [").append(mode).append(L"]");
    return title;
}
