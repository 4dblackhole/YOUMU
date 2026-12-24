#pragma once
#include "PhantomCore.h"
#include <filesystem>
#include <optional>
#include <string>

// What one ScreenImageRead::Update found.
struct ScreenImageReadOutcome
{
    // The read finished: Request()'s image, which draws from this frame on. The lease is the caller's now. Empty
    // otherwise.
    PhantomCore::ImageLease image;
    // The read failed, with the reader's reason; the caller keeps what it shows.
    std::optional<std::string> failure;
};

// One file image read for the screen pixels it covers (ImageFit). The renderer reads the file on its worker, and a
// leased image draws nothing until then, so the read keeps the lease to itself until the image is there: the caller
// keeps showing its picture until Update hands the new one over. The read follows the screen upward only: when a
// larger screen needs a larger size step (ImageFitGrew) the file is read again. A smaller screen keeps the read.
// Song select, the loading screen and the play screen read chart BGs through it at ScreenImageFit, so one window
// size step is one handle in the shared registry.
class ScreenImageRead final
{
  public:
    // visuals: the registry the image is leased from. It outlives this read (the game client's shared one, or the
    // screens an owner draws on).
    explicit ScreenImageRead(PhantomCore::ScreenVisual2DManager &visuals) noexcept : visuals_(visuals) {}
    // The screen pixels the image covers; Update reads again when it needs a larger step than the read.
    void SetScreen(PhantomCore::ImageFit screen) noexcept { screen_ = screen; }
    // Reads path for the screen, dropping a read of another picture still under way.
    void Start(const std::filesystem::path &path);
    // Reads again when the screen grew past the read's step, then polls the read.
    [[nodiscard]] ScreenImageReadOutcome Update();
    // The picture and the fit it is read for (or was last read for); none before a Start and after Clear. It is there
    // whenever Update hands an image over.
    [[nodiscard]] const std::optional<PhantomCore::ImageRequest> &Request() const noexcept { return request_; }
    // Forgets a read still under way: its lease ends, which cancels the read unless another screen holds the image.
    void DropPending() noexcept;
    // Forgets the picture too.
    void Clear() noexcept;

  private:
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_; // See the constructor.
    std::optional<PhantomCore::ImageRequest> request_;
    PhantomCore::ImageFit screen_{};
    // The lease of request_ while the renderer reads it; empty before the first Update after a Start.
    PhantomCore::ImageLease reading_;
    // Whether request_ is still to be handed over or reported failed.
    bool pending_{};
};
