#pragma once

#include "PhantomCore.h"
#include "App/SkinSetSelection.h"

#include <cstdint>

// The SKIP button at the right under the lane (osu!'s SKIP). The game draws the skin image InGame Skip at its 1080p
// size as it is; its translucency is the image's own alpha. Skip.Hovered shows while the pointer is over the button when
// it comes from the same skin as Skip (SkinSetSelection::StateImage); otherwise Skip stays. It owns a Canvas under the pause menu, created on first Show. Display and pointer only: the
// controller decides when SKIP is possible and performs it.
class GameplaySkipButton final
{
  public:
    static constexpr std::uint32_t CanvasOrder = 8; // Below the loading settings (9) and the pause menu (10).

    // skin: the game client's selection, which outlives every Scene and the buttons they own.
    GameplaySkipButton(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin)
        : visuals_(visuals), skin_(skin)
    {
    }
    ~GameplaySkipButton()
    {
        Shutdown();
    }
    GameplaySkipButton(const GameplaySkipButton &) = delete;
    GameplaySkipButton &operator=(const GameplaySkipButton &) = delete;

    // Shows the button while available and hides it otherwise. True when the left button was pressed on the shown
    // button in this frame.
    [[nodiscard]] bool Update(const PhantomCore::InputState &input, bool available, std::uint32_t width,
                              std::uint32_t height);
    [[nodiscard]] bool Visible() const noexcept { return visible_; }
    void Hide() noexcept;
    void OnResize(std::uint32_t width, std::uint32_t height);
    void Shutdown() noexcept;

  private:
    void Create(std::uint32_t width, std::uint32_t height);
    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const SkinSetSelection> skin_; // The game client's (see the constructor).
    // The leased images; ended in Shutdown after the Canvas whose sprite draws them. hovered is empty without
    // Skip.Hovered.
    struct Images
    {
        PhantomCore::ImageLease normal, hovered;
    };
    Images images_;
    PhantomCore::ScreenCanvasHandle handle_;
    // handle_'s Canvas owns it; Shutdown forgets it before releasing the Canvas.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> button_;
    bool visible_{}, hovered_{};
    bool createFailed_{}; // The Canvas could not be created; Shutdown lets the next attempt try again.
};
