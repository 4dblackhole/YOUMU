#pragma once
#include "Gauge/IHpGauge.h"
#include <memory>
#include <vector>

// A gauge's percent and each change of it.
class HpTrack final
{
  public:
    explicit HpTrack(double start);
    void Reset() noexcept;
    // Moves the percent by `change`, kept within 0..100.
    void Move(RhythmTime time, double change);
    [[nodiscard]] double Percent() const noexcept { return percent_; }
    [[nodiscard]] std::span<const HpHistoryPoint> History() const noexcept { return history_; }

  private:
    double start_{}, percent_{};
    std::vector<HpHistoryPoint> history_;
};

// Easy and Normal: a note recovers and loses the rule's amounts divided by the note count, and the play clears when
// the gauge ends at or above the clear line. It may be empty on the way.
class ClearLineHpGauge final : public IHpGauge
{
  public:
    // rule has a clear line.
    ClearLineHpGauge(HpGaugeKind kind, const HpGaugeRule &rule, std::size_t noteCount);
    void Reset() noexcept override { track_.Reset(); }
    void Apply(RhythmTime time, double share) override;
    [[nodiscard]] HpGaugeState State() const noexcept override;
    [[nodiscard]] std::span<const HpHistoryPoint> History() const noexcept override { return track_.History(); }

  private:
    HpGaugeKind kind_;
    double recovery_{}, decrease_{}, clearPercent_{};
    bool applicable_{};
    HpTrack track_;
};

// Hard and Lunatic: a note recovers and loses the rule's own amounts whatever the chart's length. Once empty the
// gauge is over: it stays empty.
class LastingHpGauge final : public IHpGauge
{
  public:
    LastingHpGauge(HpGaugeKind kind, const HpGaugeRule &rule, std::size_t noteCount);
    void Reset() noexcept override;
    void Apply(RhythmTime time, double share) override;
    [[nodiscard]] HpGaugeState State() const noexcept override;
    [[nodiscard]] std::span<const HpHistoryPoint> History() const noexcept override { return track_.History(); }

  private:
    HpGaugeKind kind_;
    double recovery_{}, decrease_{};
    bool applicable_{}, over_{};
    HpTrack track_;
};

// The gauge of a kind that counts for a chart of noteCount notes; null for Legacy, Floating and an unknown kind.
[[nodiscard]] std::unique_ptr<IHpGauge> MakeHpGauge(HpGaugeKind kind, std::size_t noteCount);
