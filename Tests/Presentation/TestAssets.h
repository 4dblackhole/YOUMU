#pragma once
#include "YOUMUAssets.h"

#include <stdexcept>
#include <string>
#include <utility>

// The built-in assets for one test, owned by that test the way wWinMain owns the game's: a test declares it before
// the skin selection, fonts, texts and options that borrow it. Installing again finds the per-user cache complete
// and only checks it, so every test can make its own and nothing is shared between tests.
[[nodiscard]] inline BuiltInAssets InstallTestAssets()
{
    std::string error;
    std::optional<BuiltInAssets> assets = BuiltInAssets::Install(error);
    if (!assets)
        throw std::runtime_error("Built-in assets: " + error);
    return std::move(*assets);
}
