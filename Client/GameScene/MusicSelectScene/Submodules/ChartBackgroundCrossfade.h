#pragma once
#include "PhantomCore.h"
#include <filesystem>
#include <optional>

// A decoded chart BG as one full-screen sprite of song select draws it. It holds its own lease of the image (the same
// handle the recent-picture list leases), so the image stays while a layer draws it or it waits to, whatever that
// list keeps.
struct ChartBackgroundPicture
{
    std::filesystem::path path;
    PhantomCore::ImageLease image;
    PhantomCore::Size size{};
    // The chart's authored offset, in ChartBackgroundReferenceHeight units.
    PhantomCore::Point offset{};
};

// Song select's chart BG change, as osu! does it: the shown BG stays until the next one is decoded, then the next one
// fades in over it. Two layers, bottom to top Previous and Current, sit over a black backdrop (see
// CreateChartBackdrop). What comes in waits for everything above it to settle; what goes waits for anything above it
// to come in and anything under it to go. So the board never shows through two half-faded parts and never dims.
// Owns only the pictures and alphas: SongBackgroundPreview draws them.
class ChartBackgroundCrossfade final
{
  public:
    // Seconds one step (one part fading fully in or out) takes.
    static constexpr double FadeSeconds = 0.5;

    // A full-screen sprite: the picture it draws and how far it is faded in (0 to 1).
    struct Layer
    {
        std::optional<ChartBackgroundPicture> picture;
        float alpha{};
    };

    // The selected chart's decoded BG. The top layer that already draws its path takes it in place (a larger read,
    // or the selection came back while it faded out). The BG wholly under a fading-in one trades places with it.
    // Otherwise it fades in on top once a layer is free; until then it waits, replacing any picture waiting before.
    void Show(ChartBackgroundPicture picture);
    // The selected chart has no BG: the shown one fades to the skin background and a waiting one is dropped.
    void Hide() noexcept;
    // The selection changed: a picture waiting for the one before is dropped; the shown ones stay.
    void DropNext() noexcept { next_.reset(); }
    // A new authored offset for every held picture of path.
    void SetOffset(const std::filesystem::path &path, PhantomCore::Point offset) noexcept;
    // Advances the fades by seconds (a negative or non-finite time advances nothing). covers: whether Current, as
    // laid out, covers the whole screen, so nothing under it shows. True when a layer or alpha changed.
    bool Advance(double seconds, bool covers);
    // Whether path is the selected chart's BG, shown on top or waiting.
    [[nodiscard]] bool Holds(const std::filesystem::path &path) const noexcept;
    [[nodiscard]] const Layer &Current() const noexcept { return current_; }
    [[nodiscard]] const Layer &Previous() const noexcept { return previous_; }
    [[nodiscard]] const std::optional<ChartBackgroundPicture> &Next() const noexcept { return next_; }
    // How far the black backdrop under both layers is faded in.
    [[nodiscard]] float Backdrop() const noexcept { return backdrop_; }
    // Ends every lease.
    void Clear() noexcept;

  private:
    // Puts the waiting picture on top once a layer shows nothing; true when it did.
    bool StartNext();
    // Lets go of the pictures that have faded out; true when it let go of one.
    bool DropFadedOut() noexcept;

    // The top layer: the selected chart's BG, or the last one while the selected one is read or it fades away.
    Layer current_;
    // Under current_: the BG it fades in over, which fades out after it.
    Layer previous_;
    // A decoded BG of the selected chart waiting for a layer; only the newest waits.
    std::optional<ChartBackgroundPicture> next_;
    float backdrop_{};
    // Whether current_ is the selected chart's BG (it fades in) or one the selection left (it fades out).
    bool showCurrent_{};
};
