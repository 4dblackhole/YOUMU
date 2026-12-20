#pragma once
#include "PhantomCore.h"
#include "YOUMUAssets.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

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

// The lease of an image the test's assets or the test itself wrote: an image that does not load fails the test with
// its reason.
[[nodiscard]] inline PhantomCore::ImageLease RequireImageLease(PhantomCore::ScreenVisual2DManager &visuals,
                                                               const std::filesystem::path &path,
                                                               const PhantomCore::ImageFit fit = {})
{
    std::variant<PhantomCore::ImageLease, std::string> leased = visuals.TryLeaseImage(path, fit);
    if (const auto *const failure = std::get_if<std::string>(&leased))
        throw std::runtime_error("Image " + path.string() + ": " + *failure);
    return std::get<PhantomCore::ImageLease>(std::move(leased));
}
