#pragma once
#include "Gauge/IHpGaugeSet.h"

// The YOUMU HP gauge set: Floating, Easy, Normal, Hard and Lunatic (HP-01). Floating counts the other four together and
// goes down them as they end; each of the others counts itself alone.
class YoumuHpGaugeSet final : public IHpGaugeSet
{
  public:
    [[nodiscard]] std::span<const HpGaugeKind> Choices() const noexcept override;
    [[nodiscard]] std::span<const HpGaugeKind> Counted(HpGaugeKind chosen) const noexcept override;
    // While notes are left, the first that has not ended. A gauge with a clear line never ends, so with Floating that is
    // Normal at the lowest, with Easy, which decides when Normal falls short, behind it. After the last note, the one
    // that decides.
    [[nodiscard]] HpShown Shown(std::span<const HpGaugeState> states, bool notesLeft) const noexcept override;
    // The first that passed, and the lowest when none did.
    [[nodiscard]] std::size_t Judged(std::span<const HpGaugeState> states) const noexcept override;
};
