#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"
#include "Gauge/HpGaugeKind.h"

// HP gauge of the redesign (UI-02), six skin parts: a constant frame, a fill, a clear marker at the gauge's clear line
// when it has one, and a lock shown once the attempt's HP has been disabled. The fill of a gauge with a colour of its
// own (HpGaugeTint: Hard, Lunatic) is the plain picture in that colour; the others switch from the Low picture to the
// Clear one at the clear line.
// No number is displayed; the gauge rules stay in the domain.
struct GameplayHpState
{
    double percent{};
    // The gauge on screen, which Floating changes during a play.
    HpGaugeKind kind{HpGaugeKind::Legacy};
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
        fill_.Reset();
        clearMarker_.Reset();
        lock_.Reset();
        state_ = {};
    }

  private:
    void Apply();
    // Nodes of GameplayPresenter's Canvas, which owns them; the presenter calls Shutdown before releasing it.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> frame_, fill_, clearMarker_, lock_;
    // The gauge's images; Shutdown keeps them (see GameplayPresenter).
    struct Images
    {
        PhantomCore::ImageLease low, clear, plain, frame, clearMarker, lock;
    };
    Images images_;
    GameplayHpState state_{};
};
