#pragma once
#include "Gauge/HpGaugeKind.h"
#include "Note/Submodules/NoteTypes.h"
#include <span>

struct HpHistoryPoint
{
    RhythmTime time{};
    double percent{};
};

struct HpGaugeState
{
    HpGaugeKind kind{HpGaugeKind::Legacy};
    double percent{};
    bool applicable{};
    // At or above its clear line now; for a gauge that ends when empty, not empty yet.
    bool passed{};
    friend bool operator==(const HpGaugeState &, const HpGaugeState &) = default;
};

// One gauge of a play. It takes the notes' shares, which are worked out once for every gauge (HpNoteShares), and
// keeps its own percent. PlayHp owns the gauges of a play.
class IHpGauge
{
  public:
    virtual ~IHpGauge() = default;
    virtual void Reset() noexcept = 0;
    // share: the part of a note recovered (above 0) or lost (below 0) at `time`.
    virtual void Apply(RhythmTime time, double share) = 0;
    [[nodiscard]] virtual HpGaugeState State() const noexcept = 0;
    // Each change of the percent since Reset, which started at the rule's start; borrowed until the next Apply or
    // Reset.
    [[nodiscard]] virtual std::span<const HpHistoryPoint> History() const noexcept = 0;
};
