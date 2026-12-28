#include "Gauge/HpGaugeSet.h"
#include "Gauge/RuledHpGauges.h"
#include <algorithm>

namespace
{
[[nodiscard]] bool EndsWhenEmpty(const HpGaugeState &state) noexcept
{
    const std::optional<HpGaugeRule> rule = HpRuleOf(state.kind);
    return rule && rule->endsWhenEmpty;
}
} // namespace

const HpGaugeState *JudgedHpGauge(const std::span<const HpGaugeState> states) noexcept
{
    if (states.empty())
        return nullptr;
    const auto passed = std::ranges::find_if(states, &HpGaugeState::passed);
    return passed == states.end() ? &states.back() : &*passed;
}

const HpGaugeState *ShownHpGauge(const std::span<const HpGaugeState> states) noexcept
{
    if (states.empty())
        return nullptr;
    // A gauge that ends when empty is over when it has not passed.
    const auto lasting = std::ranges::find_if(
        states, [](const HpGaugeState &state) { return state.passed || !EndsWhenEmpty(state); });
    return lasting == states.end() ? &states.back() : &*lasting;
}

HpGaugeSet::HpGaugeSet(const HpGaugeKind chosen, const std::span<const HpNoteDefinition> notes) : shares_(notes)
{
    const auto add = [&](const HpGaugeKind kind) {
        if (auto gauge = MakeHpGauge(kind, shares_.NoteCount()))
            gauges_.push_back(std::move(gauge));
    };
    if (chosen == HpGaugeKind::Floating)
        std::ranges::for_each(FloatingHpGauges, add);
    else
        add(chosen);
    Reset();
}

void HpGaugeSet::Reset()
{
    shares_.Reset();
    for (const auto &gauge : gauges_)
        gauge->Reset();
    shown_.clear();
    RecordShown(RhythmTime::min());
}

void HpGaugeSet::Consume(const NoteProcessResult &result, const bool keyPressed)
{
    settled_.clear();
    shares_.Consume(result, keyPressed, settled_);
    for (const HpShare &share : settled_)
    {
        for (const auto &gauge : gauges_)
            gauge->Apply(share.time, share.share);
        RecordShown(share.time);
    }
}

void HpGaugeSet::RecordShown(const RhythmTime time)
{
    const std::optional<HpGaugeState> now = Shown();
    if (!now)
        return;
    const bool same = !shown_.empty() && shown_.back().kind == now->kind && shown_.back().percent == now->percent;
    if (same)
        return;
    if (!shown_.empty() && shown_.back().time == time)
        shown_.back() = {time, now->kind, now->percent};
    else
        shown_.push_back({time, now->kind, now->percent});
}

std::vector<HpGaugeState> HpGaugeSet::States() const
{
    std::vector<HpGaugeState> states;
    states.reserve(gauges_.size());
    for (const auto &gauge : gauges_)
        states.push_back(gauge->State());
    return states;
}

std::optional<HpGaugeState> HpGaugeSet::Shown() const
{
    const std::vector<HpGaugeState> states = States();
    const HpGaugeState *const shown = ShownHpGauge(states);
    return shown == nullptr ? std::nullopt : std::optional(*shown);
}

std::span<const HpHistoryPoint> HpGaugeSet::JudgedHistory() const
{
    const std::vector<HpGaugeState> states = States();
    const HpGaugeState *const judged = JudgedHpGauge(states);
    if (judged == nullptr)
        return {};
    return gauges_[static_cast<std::size_t>(judged - states.data())]->History();
}

bool HpGaugeSet::RanOut() const
{
    const std::optional<HpGaugeState> shown = Shown();
    const bool ended = shown && shown->applicable && !shown->passed;
    return ended && EndsWhenEmpty(*shown);
}
