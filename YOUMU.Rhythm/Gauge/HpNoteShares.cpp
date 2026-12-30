#include "Gauge/HpNoteShares.h"
#include "Contract/ContractFailure.h"
#include <algorithm>

HpNoteShares::HpNoteShares(const std::span<const HpNoteDefinition> notes)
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
    Reset();
}

void HpNoteShares::Reset() noexcept
{
    settledNotes_ = 0;
    for (auto &[id, state] : notes_)
    {
        // A hit that was not taken counts as lost.
        std::ranges::fill(state.hits, -1.0);
        std::fill(state.resolvedTicks.begin(), state.resolvedTicks.end(), false);
        state.accepted = state.acceptedTicks = 0;
        state.rejected = state.headSettled = state.finalized = false;
    }
}

void HpNoteShares::Consume(const NoteProcessResult &result, const bool keyPressed, std::vector<HpShare> &shares)
{
    for (const auto &event : result.events)
        if (auto found = notes_.find(event.noteId); found != notes_.end() && !found->second.finalized)
            ConsumeEvent(found->second, event, keyPressed, shares);
}

void HpNoteShares::ConsumeEvent(HpNoteState &state, const NoteEvent &event, const bool keyPressed,
                                std::vector<HpShare> &shares)
{
    const auto add = [&](const std::optional<double> share) {
        if (share)
            shares.push_back({event.eventTime, *share});
    };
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
        add(kind.HitAccepted(state, event));
    const bool tickResult = event.type == NoteEventType::TickAccepted || event.type == NoteEventType::TickMissed ||
                            event.type == NoteEventType::TickRejected;
    if (tickResult)
        add(kind.Tick(state, event));
    if (event.type != NoteEventType::Completed && event.type != NoteEventType::Missed)
        return;

    // Timing pairs and count rolls settle once at logical completion. Ticks
    // already settled above retain their original order, including saturation.
    const bool decreases = state.rejected || event.type == NoteEventType::Missed;
    const std::optional<double> settled = kind.Settle(state, decreases);
    state.finalized = true;
    const bool last = ++settledNotes_ == notes_.size();
    if (settled || last)
        shares.push_back({event.eventTime, settled.value_or(0.0), last});
}
