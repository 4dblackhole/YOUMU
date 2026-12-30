#include "Gauge/YoumuHpGaugeSet.h"
#include <algorithm>
#include <array>

namespace
{
constexpr std::array Choice{HpGaugeKind::Floating, HpGaugeKind::Easy, HpGaugeKind::Normal, HpGaugeKind::Hard,
                            HpGaugeKind::Lunatic};
constexpr std::array FloatingGauges{HpGaugeKind::Lunatic, HpGaugeKind::Hard, HpGaugeKind::Normal, HpGaugeKind::Easy};
} // namespace

std::span<const HpGaugeKind> YoumuHpGaugeSet::Choices() const noexcept
{
    return Choice;
}

std::span<const HpGaugeKind> YoumuHpGaugeSet::Counted(const HpGaugeKind chosen) const noexcept
{
    if (chosen == HpGaugeKind::Floating)
        return FloatingGauges;
    const auto alone = std::ranges::find(Choice, chosen);
    return alone == Choice.end() ? std::span<const HpGaugeKind>{} : std::span<const HpGaugeKind>{alone, 1};
}

HpShown YoumuHpGaugeSet::Shown(const std::span<const HpGaugeState> states, const bool notesLeft) const noexcept
{
    if (!notesLeft)
        return {states[Judged(states)], std::nullopt};
    // A gauge that ends when empty is over when it has not passed.
    const auto lasting = std::ranges::find_if(
        states, [](const HpGaugeState &state) { return state.passed || !HpEndsWhenEmpty(state.kind); });
    if (lasting == states.end())
        return {states.back(), std::nullopt};
    const bool fallsBack = !HpEndsWhenEmpty(lasting->kind) && std::next(lasting) != states.end();
    return {*lasting, fallsBack ? std::optional{states.back()} : std::nullopt};
}

std::size_t YoumuHpGaugeSet::Judged(const std::span<const HpGaugeState> states) const noexcept
{
    const auto passed = std::ranges::find_if(states, &HpGaugeState::passed);
    return passed == states.end() ? states.size() - 1 : static_cast<std::size_t>(passed - states.begin());
}
