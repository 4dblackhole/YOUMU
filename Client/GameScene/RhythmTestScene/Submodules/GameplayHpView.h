#pragma once
#include "PhantomCore.h"
#include "App/SkinSetSelection.h"

// HP gauge of the redesign (UI-02), five skin parts: a constant frame, a fill
// that switches from Low to Clear at the gauge's clear threshold, a clear marker
// at that threshold and a lock shown once the attempt's HP has been disabled.
// No number is displayed; the gauge rules stay in the domain.
struct GameplayHpState
{
    double percent{};
    double clearPercent{60.0};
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
    // The gauge's images; Shutdown keeps them (see GameplayPresenter). The fill shows low or clear.
    struct Images
    {
        PhantomCore::ImageLease low, clear, frame, clearMarker, lock;
    };
    Images images_;
    GameplayHpState state_{};
};
