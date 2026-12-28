#pragma once
#include "Gauge/HpGaugeKind.h"
#include "Presentation/UiColors.h"
#include <array>
#include <optional>

// The one colour a gauge is drawn in, where it has one: Hard red, Lunatic purple. Easy, Normal and a record played
// before today's gauges have none: on the play screen their fill is the skin's own two pictures (one below the clear
// line, one from it), and on the result screen their curve is the graph's own colour. Floating is never a gauge on
// screen.
[[nodiscard]] constexpr std::optional<PhantomCore::Color> HpGaugeTint(const HpGaugeKind kind) noexcept
{
    using namespace ui_colors::theme;
    // In HpGaugeKind order.
    constexpr std::array<std::optional<PhantomCore::Color>, HpGaugeDescriptions.size()> tints{
        std::nullopt, std::nullopt, std::nullopt, std::nullopt, HardGauge, LunaticGauge};
    const auto index = static_cast<std::size_t>(kind);
    return index < tints.size() ? tints[index] : std::nullopt;
}

// The colour of a gauge's curve and of its name on the result screen.
[[nodiscard]] constexpr PhantomCore::Color HpGaugeColor(const HpGaugeKind kind) noexcept
{
    return HpGaugeTint(kind).value_or(ui_colors::theme::Curve);
}
