#include "Gauge/YoumuHpGaugeSet.h"
#include <algorithm>
#include <array>
#include <functional>

namespace
{
// Every gauge set of the game; the first is the default. The objects hold the behaviour.
[[nodiscard]] std::span<const std::reference_wrapper<const IHpGaugeSet>> Sets() noexcept
{
    static const YoumuHpGaugeSet youmu;
    static const std::array<std::reference_wrapper<const IHpGaugeSet>, 1> sets{youmu};
    return sets;
}
} // namespace

const IHpGaugeSet &HpGaugeSetOf(const HpGaugeKind kind) noexcept
{
    const auto offers = [kind](const IHpGaugeSet &set) {
        const auto choices = set.Choices();
        return std::ranges::find(choices, kind) != choices.end();
    };
    const auto sets = Sets();
    const auto found = std::ranges::find_if(sets, offers);
    return found == sets.end() ? sets.front().get() : found->get();
}

HpGaugeKind DefaultHpGauge() noexcept
{
    return Sets().front().get().Choices().front();
}
