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
// The BG holds a lease of the image it shows (song select's picture counts once more): replacing it or the Scene's end
// ends that lease, and the picture stays while song select still leases it.
class PlayBackground final
{
  public:
    // visuals: the game client's shared registry, which outlives every Scene. path: the launch's chart BG, if any.
    PlayBackground(PhantomCore::ScreenVisual2DManager &visuals, std::optional<std::filesystem::path> path)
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
    [[nodiscard]] bool Settled() const noexcept { return !path_ || settled_; }
    // The BG counts one file on the loading bar.
    [[nodiscard]] FileProgress Progress() const noexcept
    {
        return {Settled() && path_ ? 1U : 0U, path_ ? 1U : 0U};
    }
    // The image shown, with a drawable size; empty while none is.
    [[nodiscard]] PhantomCore::ImageHandle Image() const noexcept
    {
        return shown_ ? shown_->image.Get() : PhantomCore::ImageHandle{};
    }
    // The shown image's size; none while no image is shown.
    [[nodiscard]] std::optional<PhantomCore::Size> ImageSize() const noexcept
    {
        return shown_ ? std::optional{shown_->size} : std::nullopt;
    }
    // Why the BG could not be shown (the screens keep their plain colour), or nothing.
    [[nodiscard]] const std::optional<std::string> &Warning() const noexcept { return warning_; }
    // Drops every decoded picture of the BG this Scene asked for and never registered.
    void ReleasePrepared(PhantomCore::Visual2DRenderSystem &rendering) const;
    // Forgets the read and ends the shown image's lease. The screens that drew it are gone or let go of it first.
    void Reset() noexcept;

  private:
    // Registers the finished read and puts it on screen in place of the one shown; false when it cannot be shown.
    bool Show();

    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_; // The game client's (see the constructor).
    std::optional<std::filesystem::path> path_;
    ScreenImageRead read_;
    // The image on screen and its drawable size, from the first BG shown until Reset.
    struct Shown
    {
        PhantomCore::ImageLease image;
        PhantomCore::Size size;
    };
    std::optional<Shown> shown_;
    std::optional<std::string> warning_;
    bool settled_{};
};
