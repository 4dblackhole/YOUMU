#pragma once

#include "App/SkinSetSelection.h"
#include "PhantomCore.h"
#include "Presentation/Gameplay/ScreenCut.h"

#include <array>
#include <cstdint>
#include <vector>

// A play's failure on screen (FAIL-01), drawn by the seconds since the play failed: the screen dims, a blade's streak
// crosses it, the cut stands still for a moment, then the two halves of the screen slide apart along the line while
// they darken, bits fly off the line, the word comes in cut the same way, and at the end everything goes dark.
// What is cut is the play screen's own Canvas, as it stood when the play failed (ScreenCut); the Canvases above it
// (a replay's controls, the error line, toasts, the volume) stay as they are. The view owns a Canvas above the play
// screen, made on first use.
class GameplayFailView final
{
  public:
    static constexpr std::uint32_t CanvasOrder = 6; // Above the play screen (0), below a replay's controls (7).
    // The pictures' skin keys, for the play screen's list of images to read before the play.
    static constexpr std::array<const wchar_t *, 4> ImageNames{L"Fail.Slash", L"Fail.Line", L"Fail.WordUpper",
                                                               L"Fail.WordLower"};

    // skin: the game client's selection, which outlives every Scene.
    GameplayFailView(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin)
        : visuals_(visuals), skin_(skin), cut_(visuals)
    {
    }
    ~GameplayFailView()
    {
        Shutdown();
    }
    GameplayFailView(const GameplayFailView &) = delete;
    GameplayFailView &operator=(const GameplayFailView &) = delete;

    // Shows the failure as it is `seconds` after the play failed.
    void Present(double seconds);
    // Once the play screen shows the moment the play failed: takes its picture, at the first call after Present began.
    void Capture(const PhantomCore::Visual2DCanvas &screen);
    // No failure is shown; the pictures of the screen go.
    void Hide() noexcept;
    [[nodiscard]] bool Shown() const noexcept { return shown_; }
    void Shutdown() noexcept;

  private:
    // How many bits fly off the line.
    static constexpr std::size_t BitCount = 46;
    // A node placed and turned by its own corner; what it shows is a child laid out around that corner.
    struct Turned
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> pivot, picture;
    };
    struct Images
    {
        PhantomCore::ImageLease slash, line, wordUpper, wordLower;
    };
    // One side of the cut: the screen's half, the line along its edge and the word's half.
    struct Side
    {
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> screen;
        Turned line, word;
    };
    void Create();
    [[nodiscard]] Turned CreateTurned(PhantomCore::Visual2DNode &parent, PhantomCore::ImageHandle image, const char *name);
    void PresentSide(Side &side, bool upper, float seconds, PhantomCore::Size screen);
    void PresentSlash(float seconds, float screenWidth);
    void PresentBits(float seconds, float screenWidth);

    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    ScreenCut cut_;
    Images images_;
    PhantomCore::ScreenCanvasHandle handle_;
    // handle_'s Canvas owns the nodes; Shutdown forgets them before releasing it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> root_, cover_, dim_, flash_, fade_;
    Side upper_, lower_;
    Turned slash_;
    std::vector<Turned> bits_;
    bool shown_{};
};
