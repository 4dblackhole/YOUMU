#pragma once
#include "PhantomCore.h"
#include "App/FileProgress.h"
#include "Presentation/ScreenImageRead.h"
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

// The chart BG of one play Scene, shown by its loading screen and its play screen. It is read for the window at
// ScreenImageFit, the fit song select reads it at, so the handle song select registered shows from the first loading
// frame and the registry holds one copy. A window that grows past the read's size step reads it again on the
// renderer's worker; the image on screen stays until the new one is registered. A smaller window keeps the read.
// One owner per handle: a handle this BG registered itself (its step was not in the registry) is released when it is
// replaced and when the Scene ends; one it found registered (song select's) is only borrowed and never released here.
class PlayBackground final
{
  public:
    // visuals: the game client's shared registry, which outlives every Scene. path: the launch's chart BG, or empty.
    PlayBackground(PhantomCore::ScreenVisual2DManager &visuals, std::filesystem::path path)
        : visuals_(visuals), path_(std::move(path))
    {
    }
    // Starts the read for the window; the next Update shows a BG song select already registered at this fit.
    // rendering: the engine's, which outlives every Scene.
    void Initialize(PhantomCore::Visual2DRenderSystem &rendering, PhantomCore::Size window);
    void SetWindow(PhantomCore::Size window);
    // Polls the read. True when Image() changed: the first image shown, or a larger read that replaced it.
    [[nodiscard]] bool Update();
    // The first read finished (shown or failed), or there is no BG.
    [[nodiscard]] bool Settled() const noexcept { return path_.empty() || settled_; }
    // The BG counts one file on the loading bar.
    [[nodiscard]] FileProgress Progress() const noexcept
    {
        return {Settled() && !path_.empty() ? 1U : 0U, path_.empty() ? 0U : 1U};
    }
    // The image shown, with a drawable size; empty while none is.
    [[nodiscard]] PhantomCore::ImageHandle Image() const noexcept { return image_; }
    [[nodiscard]] PhantomCore::Size ImageSize() const noexcept { return imageSize_; }
    // Why the BG could not be shown (the screens keep their plain colour), or nothing.
    [[nodiscard]] const std::optional<std::string> &Warning() const noexcept { return warning_; }
    // Drops every decoded picture of the BG this Scene asked for and never registered.
    void ReleasePrepared(PhantomCore::Visual2DRenderSystem &rendering) const;
    // Forgets the read and the shown image, releasing the image if this BG registered it.
    void Reset() noexcept;

  private:
    // Registers the finished read and puts it on screen in place of the one shown; false when it cannot be shown.
    bool Show();
    // Releases image_ when this BG registered it; a borrowed one stays with its owner.
    void ReleaseOwned() noexcept;

    PhantomCore::ScreenVisual2DManager &visuals_; // The game client's (see the constructor).
    std::filesystem::path path_;
    ScreenImageRead read_;
    PhantomCore::ImageHandle image_{};
    // Whether this BG registered image_ (and so releases it), rather than borrowing a handle already registered.
    bool ownsImage_{};
    PhantomCore::Size imageSize_{};
    std::optional<std::string> warning_;
    bool settled_{};
};
