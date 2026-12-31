#include "Gauge/PlayHp.h"
#include "Gauge/RuledHpGauges.h"
#include <algorithm>

PlayHp::PlayHp(const IHpGaugeSet &set, const HpGaugeKind chosen, const std::span<const HpNoteDefinition> notes)
    : set_(set), shares_(notes)
{
    for (const HpGaugeKind kind : set_.Counted(chosen))
        if (auto gauge = MakeHpGauge(kind, shares_.NoteCount()))
            gauges_.push_back(std::move(gauge));
    states_.resize(gauges_.size());
    Reset();
}

void PlayHp::Reset()
{
    shares_.Reset();
    for (const auto &gauge : gauges_)
        gauge->Reset();
    shown_.clear();
    RecordStates(RhythmTime::min(), true);
}

void PlayHp::Consume(const NoteProcessResult &result, const bool keyPressed)
{
    settled_.clear();
    shares_.Consume(result, keyPressed, settled_);
    for (const HpShare &share : settled_)
    {
        for (const auto &gauge : gauges_)
            gauge->Apply(share.time, share.share);
        RecordStates(share.time, !share.last);
    }
}

void PlayHp::RecordStates(const RhythmTime time, const bool notesLeft)
{
    if (gauges_.empty())
        return;
    std::ranges::transform(gauges_, states_.begin(), [](const auto &gauge) { return gauge->State(); });
    const HpShown now = set_.Shown(states_, notesLeft);
    if (!shown_.empty() && shown_.back().shown == now)
        return;
    if (!shown_.empty() && shown_.back().time == time)
        shown_.back().shown = now;
    else
        shown_.push_back({time, now});
}

std::optional<HpShown> PlayHp::Shown() const noexcept
{
    return shown_.empty() ? std::nullopt : std::optional{shown_.back().shown};
}

std::optional<HpGaugeState> PlayHp::Judged() const noexcept
{
    if (gauges_.empty())
        return std::nullopt;
    return states_[set_.Judged(states_)];
}

std::span<const HpHistoryPoint> PlayHp::JudgedHistory() const noexcept
{
    if (gauges_.empty())
        return {};
    return gauges_[set_.Judged(states_)]->History();
}

bool PlayHp::RanOut() const noexcept
{
    const auto ended = [](const HpGaugeState &state) {
        return state.applicable && !state.passed && HpEndsWhenEmpty(state.kind);
    };
    return !states_.empty() && std::ranges::all_of(states_, ended);
}
