#pragma once
#include "Gauge/IHpGauge.h"
#include <cstddef>
#include <optional>
#include <span>

// What a play shows of its HP: the gauge on screen, and another whose fill is seen through behind it.
struct HpShown
{
    HpGaugeState gauge;
    std::optional<HpGaugeState> behind;
    friend bool operator==(const HpShown &, const HpShown &) = default;
};

// The gauges a player chooses from together, and how a play of one of them goes (HP-02.7): which gauges it counts, which
// it shows and which decides its result. A set keeps no state and lives for the whole process. Another set is another
// implementation, with gauges of its own numbers in HpGaugeKind, named in HpGaugeSets.cpp. The screens, records, replays
// and results know no set: PlayHp asks it while the play goes and hands on what it answered.
class IHpGaugeSet
{
  public:
    virtual ~IHpGaugeSet() = default;
    // In the order Play options shows them; the first is the default. A gauge is a choice of one set.
    [[nodiscard]] virtual std::span<const HpGaugeKind> Choices() const noexcept = 0;
    // The gauges a play of `chosen` counts, the highest first; none for a gauge that is no choice of this set. Each has a
    // rule (HpRuleOf).
    [[nodiscard]] virtual std::span<const HpGaugeKind> Counted(HpGaugeKind chosen) const noexcept = 0;
    // `states` are of the Counted gauges, in that order, at least one. notesLeft: a note of the chart has not settled yet.
    [[nodiscard]] virtual HpShown Shown(std::span<const HpGaugeState> states, bool notesLeft) const noexcept = 0;
    // The index of the one that decides the result if the play ended now.
    [[nodiscard]] virtual std::size_t Judged(std::span<const HpGaugeState> states) const noexcept = 0;
};

// The set `kind` is a choice of. The default set for any other kind: it counts nothing for the gauge of a record played
// before the sets (HpGaugeKind::Legacy).
[[nodiscard]] const IHpGaugeSet &HpGaugeSetOf(HpGaugeKind kind) noexcept;
// The gauge of a play whose player chose none: the default set's first.
[[nodiscard]] HpGaugeKind DefaultHpGauge() noexcept;
