#include "GameplayHpView.h"
#include "Presentation/HpGaugeColors.h"
#include "Presentation/SkinVisualComponent.h"
#include "App/AssetPaths.h"
#include <algorithm>

using namespace PhantomCore;

namespace
{
    // Logical sizes of the 1080p parts (x 2/3).
    constexpr float FrameWidth = 490, FrameHeight = 24, FrameGap = 16;
    // The white cell starts after the 32-wide lock rest and is 454x18.
    constexpr Rect Cell{32, 3, 454, 18};
    constexpr Size ClearMarkerSize{10, 27.333F}, LockSize{30, 30};
    // The marker's triangle rises 6 above the frame.
    constexpr float ClearMarkerRise = 6;
} // namespace

void GameplayHpView::Initialize(ScreenVisual2DManager &visuals, const SkinSetSelection &skin, Visual2DNode &parent)
{
    const auto image = [&visuals, &skin](const wchar_t *key)
    { return LeaseSkinImage(visuals, skin, InGame(skin, key)); };
    images_ = {image(L"Hud.HpGauge.FillLow"), image(L"Hud.HpGauge.FillClear"), image(L"Hud.HpGauge.Fill"),
               image(L"Hud.HpGauge.Frame"), image(L"Hud.HpGauge.ClearMarker"), image(L"Hud.HpGauge.Lock")};
    frame_ = CreateSprite(parent, {0, 0, FrameWidth, FrameHeight}, images_.frame.Get(), "Hud.HP.Frame");
    frame_->SetZIndex(5);
    // Under the shown gauge's fill, so it is seen where it reaches further.
    behindFill_ = CreateSprite(*frame_, {}, images_.low.Get(), "Hud.HP.FillBehind");
    fill_ = CreateSprite(*frame_, {}, images_.low.Get(), "Hud.HP.Fill");
    clearMarker_ = CreateSprite(*frame_, {}, images_.clearMarker.Get(), "Hud.HP.ClearMarker");
    clearMarker_->SetZIndex(1);
    lock_ = CreateSprite(*frame_, {1, (FrameHeight - LockSize.height) * 0.5F, LockSize.width, LockSize.height},
                          images_.lock.Get(), "Hud.HP.Lock");
    lock_->SetZIndex(2);
    Apply();
}
void GameplayHpView::SetLayout(float logicalWidth, float gearTop)
{
    if (!frame_)
        return;
    // The frame starts at the left screen edge like the timing guide below the gear.
    frame_->SetBounds({-logicalWidth * 0.5F, gearTop + FrameGap, FrameWidth, FrameHeight});
    Apply();
}
void GameplayHpView::Update(const GameplayHpState &state)
{
    state_ = state;
    Apply();
}
void GameplayHpView::Apply()
{
    if (!frame_)
        return;
    const HpGaugeState &gauge = state_.shown.gauge;
    Fill(*fill_, gauge, 1.0F);
    // A gauge of nothing is not visible.
    Fill(*behindFill_, state_.shown.behind.value_or(HpGaugeState{}), HpGaugeBehindOpacity);
    const std::optional<double> clearPercent = HpClearPercentOf(gauge.kind);
    const auto clear = static_cast<float>(std::clamp(clearPercent.value_or(0.0) / 100.0, 0.0, 1.0));
    clearMarker_->SetVisible(clearPercent.has_value());
    clearMarker_->SetBounds({Cell.x + Cell.width * clear - ClearMarkerSize.width * 0.5F,
                             FrameHeight + ClearMarkerRise - ClearMarkerSize.height, ClearMarkerSize.width,
                             ClearMarkerSize.height});
    lock_->SetVisible(state_.locked);
}
void GameplayHpView::Fill(Visual2DNode &node, const HpGaugeState &gauge, const float opacity) const
{
    const auto fraction = static_cast<float>(std::clamp(gauge.percent / 100.0, 0.0, 1.0));
    // The fill is the cell-sized picture cropped from the left, never stretched.
    node.SetVisible(fraction > 0);
    node.SetBounds({Cell.x, Cell.y, Cell.width * fraction, Cell.height});
    auto &sprite = *node.GetComponent<SpriteVisualComponent>();
    const std::optional<double> clearPercent = HpClearPercentOf(gauge.kind);
    const bool belowClear = clearPercent && gauge.percent < *clearPercent;
    const HpGaugeFill look = HpGaugeFillOf(gauge.kind);
    const std::optional<Color> tint = belowClear ? look.low : look.clear;
    const ImageHandle ownPicture = belowClear ? images_.low.Get() : images_.clear.Get();
    sprite.SetImage(tint ? images_.plain.Get() : ownPicture);
    sprite.SetTint(ui_colors::Faded(tint.value_or(ui_colors::White), opacity));
    sprite.SetUvTransform({fraction, 1.0F}, {});
}
