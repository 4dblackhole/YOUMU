#include "Gauge/BasicHpGauge.h"
#include "Contract/ContractFailure.h"
#include "Gauge/HpGaugeKind.h"
#include <algorithm>
#include <stdexcept>

BasicHpGauge::BasicHpGauge(HpLevel level, std::span<const HpNoteDefinition> notes) : level_(level)
{
    for (const auto &definition : notes)
    {
        HpNoteState state;
        state.definition = definition;
        state.kind = &HpNoteKindOf(definition.target.kind);
        state.hits.resize(definition.target.hits);
        state.resolvedTicks.resize(definition.target.ticks);
        if (!notes_.emplace(definition.id, std::move(state)).second)
            FailContract("HP note IDs must be unique.");
    }
    increment_ = notes_.empty() ? 0 : 120.0 / static_cast<double>(notes_.size());
    Reset();
}

void BasicHpGauge::Reset() noexcept
{
    percent_ = 0;
    history_.clear();
    for (auto &[id, state] : notes_)
    {
        std::ranges::fill(state.hits, -level_.Value());
        std::fill(state.resolvedTicks.begin(), state.resolvedTicks.end(), false);
        state.accepted = state.acceptedTicks = 0;
        state.rejected = state.headSettled = state.finalized = false;
    }
}

HpGaugeState BasicHpGauge::State() const noexcept
{
    // Fractional note/tick weights can place an exact 60% a few rounding
    // bits below the boundary. Keep that arithmetic noise out of clear status.
    constexpr double roundingTolerance = 1e-9;
    constexpr double clearPercent = FindHpGauge(HpGaugeKind::Default)->clearPercent;
    return {percent_, !notes_.empty(), !notes_.empty() && percent_ >= clearPercent - roundingTolerance,
            clearPercent};
}

void BasicHpGauge::Apply(const std::optional<double> weightedRate) noexcept
{
    if (weightedRate)
        percent_ = std::clamp(percent_ + increment_ * *weightedRate, 0.0, 100.0);
}

void BasicHpGauge::Consume(const NoteProcessResult &result, bool keyPressed)
{
    for (const auto &event : result.events)
        if (auto found = notes_.find(event.noteId); found != notes_.end() && !found->second.finalized)
        {
            ConsumeEvent(found->second, event, keyPressed);
            if (history_.empty() || history_.back().percent != percent_)
                history_.push_back({event.eventTime, percent_});
        }
}

void BasicHpGauge::ConsumeEvent(HpNoteState &state, const NoteEvent &event, bool keyPressed)
{
    const IHpNoteKind &kind = *state.kind;
    const bool judgesTiming = kind.JudgesTiming(state);
    // A POOR or a BAD the note did not take (a rejected press within BAD) waits for the note to settle, then
    // decreases.
    const bool rejectedInput = IsPoor(event) || IsRejectedBad(event);
    if (judgesTiming && keyPressed && rejectedInput)
        state.rejected = true;
    const bool badHit = event.type == NoteEventType::HitAccepted &&
                        (event.recovery || event.judgement.grade == JudgementGrade::Bad);
    if (judgesTiming && badHit)
        state.rejected = true;

    if (event.type == NoteEventType::HitAccepted)
        Apply(kind.HitAccepted(state, event, level_.Value()));
    const bool tickResult = event.type == NoteEventType::TickAccepted || event.type == NoteEventType::TickMissed ||
                            event.type == NoteEventType::TickRejected;
    if (tickResult)
        Apply(kind.Tick(state, event));
    if (event.type != NoteEventType::Completed && event.type != NoteEventType::Missed)
        return;

    // Timing pairs and count rolls settle once at logical completion. Ticks
    // already settled above retain their original order, including saturation.
    const bool decreases = state.rejected || event.type == NoteEventType::Missed;
    Apply(kind.Settle(state, decreases, level_.Value()));
    state.finalized = true;
}
