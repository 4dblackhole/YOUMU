#include "Gauge/PlayHp.h"
#include "Gauge/RuledHpGauges.h"
#include <algorithm>

PlayHp::PlayHp(const IHpGaugeSet &set, const HpGaugeKind chosen, const std::span<const HpNoteDefinition> notes)
    : set_(set), shares_(notes)
{
    for (const HpGaugeKind kind : set_.Counted(chosen))
        if (auto gauge = MakeHpGauge(kind, shares_.NoteCount()))
            gauges_.push_back(std::move(gauge));
    Reset();
}

void PlayHp::Reset()
{
    shares_.Reset();
    for (const auto &gauge : gauges_)
        gauge->Reset();
    notesLeft_ = true;
    shown_.clear();
    RecordShown(RhythmTime::min());
}

void PlayHp::Consume(const NoteProcessResult &result, const bool keyPressed)
{
    settled_.clear();
    shares_.Consume(result, keyPressed, settled_);
    for (const HpShare &share : settled_)
    {
        for (const auto &gauge : gauges_)
            gauge->Apply(share.time, share.share);
        notesLeft_ = !share.last;
        RecordShown(share.time);
    }
}

void PlayHp::RecordShown(const RhythmTime time)
{
    const std::optional<HpShown> now = Shown();
    if (!now || (!shown_.empty() && shown_.back().shown == *now))
        return;
    if (!shown_.empty() && shown_.back().time == time)
        shown_.back().shown = *now;
    else
        shown_.push_back({time, *now});
}

std::vector<HpGaugeState> PlayHp::States() const
{
    std::vector<HpGaugeState> states;
    states.reserve(gauges_.size());
    for (const auto &gauge : gauges_)
        states.push_back(gauge->State());
    return states;
}

std::optional<HpShown> PlayHp::Shown() const
{
    if (gauges_.empty())
        return std::nullopt;
    return set_.Shown(States(), notesLeft_);
}

std::optional<HpGaugeState> PlayHp::Judged() const
{
    if (gauges_.empty())
        return std::nullopt;
    const std::vector<HpGaugeState> states = States();
    return states[set_.Judged(states)];
}

std::span<const HpHistoryPoint> PlayHp::JudgedHistory() const
{
    if (gauges_.empty())
        return {};
    return gauges_[set_.Judged(States())]->History();
}

bool PlayHp::RanOut() const
{
    const auto ended = [](const HpGaugeState &state) {
        return state.applicable && !state.passed && HpEndsWhenEmpty(state.kind);
    };
    return !gauges_.empty() && std::ranges::all_of(States(), ended);
}
