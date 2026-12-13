#pragma once
#include "PhantomCore.h"
#include <filesystem>
#include <optional>
#include <string>

// What one ScreenImageRead::Update found.
struct ScreenImageReadOutcome
{
    // The read finished: the caller registers Request() now.
    bool ready{};
    // The read failed, with the decoder's reason; the caller keeps what it shows.
    std::optional<std::string> failure;
};

// One file image read for the screen pixels it covers (ImageFit), decoded on the renderer's worker. The read follows
// the screen upward only: when a larger screen needs a larger size step (ImageFitGrew) the file is read again, and
// the caller keeps showing its image until Update reports the new read ready. A smaller screen keeps the read.
// Song select, the loading screen and the play screen read chart BGs through it at ScreenImageFit, so one window
// size step is one handle in the shared registry.
class ScreenImageRead final
{
  public:
    // The renderer decodes on its worker. It is the engine's, which outlives every Scene view. Without one (tests),
    // every read is ready at once.
    void Initialize(PhantomCore::Visual2DRenderSystem &rendering) noexcept
    {
        rendering_ = PhantomCore::Borrowed<PhantomCore::Visual2DRenderSystem>(rendering);
    }
    // The screen pixels the image covers; Update reads again when it needs a larger step than the read.
    void SetScreen(PhantomCore::ImageFit screen) noexcept { screen_ = screen; }
    // Reads path for the screen, dropping a read of another picture still being decoded.
    void Start(const std::filesystem::path &path);
    // Reads again when the screen grew past the read's step, then polls the read.
    [[nodiscard]] ScreenImageReadOutcome Update();
    // The picture and the fit it is read for (or was last read for); none before a Start and after Clear. It is there
    // whenever Update reports ready.
    [[nodiscard]] const std::optional<PhantomCore::ImageRequest> &Request() const noexcept { return request_; }
    // Forgets a read still being decoded; its decoded pixels are dropped.
    void DropPending() noexcept;
    // Forgets the picture too.
    void Clear() noexcept;
    // Forgets the picture and lets the renderer go, when the owner shuts down; Initialize lends one again.
    void Release() noexcept
    {
        Clear();
        rendering_.Reset();
    }

  private:
    std::optional<PhantomCore::ImageRequest> request_;
    PhantomCore::ImageFit screen_{};
    // The engine's, borrowed (see Initialize); null in tests.
    PhantomCore::Borrowed<PhantomCore::Visual2DRenderSystem> rendering_;
    // Whether request_ is being decoded, to be reported once ready.
    bool pending_{};
};
