#pragma once

#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Presentation/UiColors.h"

#include <cstdint>

// The SKIP button at the right under the lane (osu!'s SKIP). The game draws the skin image InGame Skip at its 1080p
// size as it is; its translucency is the image's own alpha. Skip.Hovered shows while the pointer is over the button when
// it comes from the same skin as Skip (SkinSetSelection::StateImage); otherwise Skip stays. It owns a Canvas under the pause menu, created on first Show. Display and pointer only: the
// controller decides when SKIP is possible and performs it.
class GameplaySkipButton final
{
  public:
    static constexpr std::uint32_t CanvasOrder = 8; // Below the loading settings (9) and the pause menu (10).
    // A hold (PAUSE-01.12): the button is HoldGrowth larger once the hold is full, and its shape fills with HoldFill
    // from the left. The fill draws the button image's dark (the strip) in yellow and its light (the label) in ink,
    // so the label reads on the fill; the levels sit between the two, and a strip half transparent fills solid.
    static constexpr float HoldGrowth = 0.05F;
    static constexpr PhantomCore::ImageDuotone HoldFill{ui_colors::theme::Sun, ui_colors::theme::Ink, 0.25F, 0.75F, 0.5F};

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

    // What the pointer does with the shown button in this frame.
    struct Pointer
    {
        bool pressed{}; // The left button went down on it.
        bool held{};    // The left button went down on it and has stayed down on it since.
    };
    // Shows the button while available and hides it otherwise.
    [[nodiscard]] Pointer Update(const PhantomCore::InputState &input, bool available, std::uint32_t width,
                                 std::uint32_t height);
    // 0..1 of a hold being counted: the button grows slightly and fills from its left edge, full at 1. 0 shows it as
    // it is.
    void ShowHold(double progress);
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
    // handle_'s Canvas owns them; Shutdown forgets them before releasing the Canvas. fill_ is button_'s child: the
    // button's shape in the hold colour, clipped to the part of the hold reached.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> button_, fill_;
    bool visible_{}, hovered_{};
    bool pressedOn_{};   // The left button went down on the button and has not left it or gone up since.
    double shownHold_{}; // What ShowHold last drew.
    bool createFailed_{}; // The Canvas could not be created; Shutdown lets the next attempt try again.
};
