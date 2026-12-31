#pragma once
#include "Gauge/HpGaugeKind.h"
#include "Presentation/UiColors.h"
#include <array>
#include <optional>

// How a gauge's fill is drawn on the play screen: below its clear line, and from it (a gauge without a clear line is
// never below one). A colour is put on the skin's plain Fill picture. Without one the skin's own picture shows as it
// is: FillLow below the line, FillClear from it.
struct HpGaugeFill
{
    std::optional<PhantomCore::Color> low, clear;
};

// How strongly the fill of the gauge behind the one on screen shows (HpShown::behind).
inline constexpr float HpGaugeBehindOpacity = .45F;

// Easy is green below its clear line and the skin's gold from it; Normal and a record played before today's gauges
// are the skin's blue and gold; Hard is red and Lunatic purple. Floating is never a gauge on screen.
[[nodiscard]] constexpr HpGaugeFill HpGaugeFillOf(const HpGaugeKind kind) noexcept
{
    using namespace ui_colors::theme;
    // In HpGaugeKind order.
    constexpr std::array<HpGaugeFill, HpGaugeDescriptions.size()> fills{{{},
                                                                         {},
                                                                         {EasyGauge, std::nullopt},
                                                                         {},
                                                                         {HardGauge, HardGauge},
                                                                         {LunaticGauge, LunaticGauge}}};
    const auto index = static_cast<std::size_t>(kind);
    return index < fills.size() ? fills[index] : HpGaugeFill{};
}

// The colour of a gauge's curve and of its name on the result screen: the colour its fill has of its own, and the
// graph's colour for a gauge that has none.
[[nodiscard]] constexpr PhantomCore::Color HpGaugeColor(const HpGaugeKind kind) noexcept
{
    return HpGaugeFillOf(kind).low.value_or(ui_colors::theme::Curve);
}
