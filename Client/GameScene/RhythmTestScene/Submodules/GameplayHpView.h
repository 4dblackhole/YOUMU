#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Gauge/IHpGaugeSet.h"

// HP gauge of the redesign (UI-02), six skin parts: a constant frame, the fills, a clear marker at the gauge's clear line
// when it has one, and a lock shown once the attempt's HP has been disabled. HpGaugeFillOf says how the gauge on screen
// is filled below its clear line and from it: the plain picture in a colour, or the skin's Low and Clear pictures. The
// gauge behind it is filled the same way and seen through (HpGaugeBehindOpacity); which gauges these are is the play's.
// No number is displayed; the gauge rules stay in the domain.
struct GameplayHpState
{
    HpShown shown;
    // Set after the pause menu or Rewind disabled HP for this attempt.
    bool locked{};
};
class GameplayHpView final
{
  public:
    void Initialize(PhantomCore::ScreenVisual2DManager &visuals, const SkinSetSelection &skin,
                    PhantomCore::Visual2DNode &parent);
    // gearTop is the Canvas y of the gear's upper edge; the frame sits 16 above it.
    void SetLayout(float logicalWidth, float gearTop);
    void Update(const GameplayHpState &state);
    void Shutdown() noexcept
    {
        frame_.Reset();
        behindFill_.Reset();
        fill_.Reset();
        clearMarker_.Reset();
        lock_.Reset();
        state_ = {};
    }

  private:
    void Apply();
    // Shows the gauge on a fill node, cropped at its percent.
    void Fill(PhantomCore::Visual2DNode &node, const HpGaugeState &gauge, float opacity) const;
    // Nodes of GameplayPresenter's Canvas, which owns them; the presenter calls Shutdown before releasing it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> frame_, behindFill_, fill_, clearMarker_, lock_;
    // The gauge's images; Shutdown keeps them (see GameplayPresenter).
    struct Images
    {
        PhantomCore::ImageLease low, clear, plain, frame, clearMarker, lock;
    };
    Images images_;
    GameplayHpState state_{};
};
