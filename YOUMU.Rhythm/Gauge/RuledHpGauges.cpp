#include "Gauge/RuledHpGauges.h"
#include <algorithm>

namespace
{
// Fractional shares can leave a percent a few rounding bits beside a boundary it reached exactly (a clear line,
// empty). The comparisons keep that arithmetic noise out of the result.
constexpr double RoundingTolerance = 1e-9;
constexpr double Full = 100.0;

// The change a share makes: its part of the recovery above 0, of the decrease below.
[[nodiscard]] double ChangeOf(const double share, const double recovery, const double decrease) noexcept
{
    return share >= 0 ? share * recovery : share * decrease;
}
} // namespace

HpTrack::HpTrack(const double start) : start_(start), percent_(start)
{
}

void HpTrack::Reset() noexcept
{
    percent_ = start_;
    history_.clear();
}

void HpTrack::Move(const RhythmTime time, const double change)
{
    const double moved = std::clamp(percent_ + change, 0.0, Full);
    if (moved == percent_)
        return;
    percent_ = moved;
    // The parts of one event settle at one time: the curve keeps where they end.
    if (!history_.empty() && history_.back().time == time)
        history_.back().percent = percent_;
    else
        history_.push_back({time, percent_});
}

ClearLineHpGauge::ClearLineHpGauge(const HpGaugeKind kind, const HpGaugeRule &rule, const std::size_t noteCount)
    : kind_(kind), clearPercent_(rule.clearPercent.value_or(Full)), applicable_(noteCount != 0), track_(rule.start)
{
    if (noteCount == 0)
        return;
    recovery_ = rule.recovery / static_cast<double>(noteCount);
    decrease_ = rule.decrease / static_cast<double>(noteCount);
}

void ClearLineHpGauge::Apply(const RhythmTime time, const double share)
{
    track_.Move(time, ChangeOf(share, recovery_, decrease_));
}

HpGaugeState ClearLineHpGauge::State() const noexcept
{
    return {kind_, track_.Percent(), applicable_, applicable_ && track_.Percent() >= clearPercent_ - RoundingTolerance};
}

LastingHpGauge::LastingHpGauge(const HpGaugeKind kind, const HpGaugeRule &rule, const std::size_t noteCount)
    : kind_(kind), recovery_(rule.recovery), decrease_(rule.decrease), applicable_(noteCount != 0), track_(rule.start)
{
}

void LastingHpGauge::Reset() noexcept
{
    over_ = false;
    track_.Reset();
}

void LastingHpGauge::Apply(const RhythmTime time, const double share)
{
    if (over_)
        return;
    const double change = ChangeOf(share, recovery_, decrease_);
    // The last decrease may stop a rounding bit above empty.
    over_ = track_.Percent() + change <= RoundingTolerance;
    track_.Move(time, over_ ? -Full : change);
}

HpGaugeState LastingHpGauge::State() const noexcept
{
    return {kind_, track_.Percent(), applicable_, applicable_ && !over_};
}

std::unique_ptr<IHpGauge> MakeHpGauge(const HpGaugeKind kind, const std::size_t noteCount)
{
    const std::optional<HpGaugeRule> rule = HpRuleOf(kind);
    if (!rule)
        return nullptr;
    if (rule->endsWhenEmpty)
        return std::make_unique<LastingHpGauge>(kind, *rule, noteCount);
    return std::make_unique<ClearLineHpGauge>(kind, *rule, noteCount);
}
