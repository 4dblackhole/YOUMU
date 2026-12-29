#pragma once

#include "PhantomCore.h"

#include <cstdint>

// The line a failed play's screen is cut along (FAIL-01): through the middle of the screen, rising to the right by
// this much for each unit across. The screen's two pictures, the pictures of the word and the view that moves them all
// follow it.
inline constexpr float ScreenCutRise = 430.0F / 1280.0F;

// A screen as it stands, as two pictures: what lies above the cut line and what lies below it. Each covers the whole
// screen and is see-through on the other side of the line, so the two can be moved apart.
// The screen's Canvas is drawn once into a picture of its own, and that picture is drawn twice more in strips that end at
// the line. Nothing is read back from the graphics device: the halves can be shown from the second Update after Begin.
// A renderer without pictures (a test's) gives none, and the screen then stays as it is.
class ScreenCut final
{
  public:
    explicit ScreenCut(PhantomCore::ScreenVisual2DManager &visuals) : visuals_(visuals)
    {
    }
    // Takes the picture of `screen` now, at the size it is shown in.
    void Begin(const PhantomCore::Visual2DCanvas &screen);
    // Call once a frame after Begin: makes the halves once the screen's picture has been asked for.
    void Update();
    [[nodiscard]] bool Begun() const noexcept { return begun_; }
    // Both halves can be drawn.
    [[nodiscard]] bool Ready() const noexcept { return static_cast<bool>(upper_) && static_cast<bool>(lower_); }
    [[nodiscard]] PhantomCore::ImageHandle Upper() const noexcept { return upper_.Get(); }
    [[nodiscard]] PhantomCore::ImageHandle Lower() const noexcept { return lower_.Get(); }
    // Lets the pictures go.
    void Reset() noexcept;

    // The screen's picture is drawn in strips this many pixels wide; the line's step from one to the next is a third of
    // that.
    static constexpr std::uint32_t StripPixels = 2;

  private:
    // The part of the screen's picture above or below the line, as a picture.
    [[nodiscard]] PhantomCore::ImageLease MakeHalf(bool upper) const;

    PhantomCore::Borrowed<PhantomCore::ScreenVisual2DManager> visuals_;
    // The screen's picture stays while the halves do: they are drawn from it in a later frame.
    PhantomCore::ImageLease whole_, upper_, lower_;
    std::uint32_t width_{}, height_{};
    bool begun_{};
};
