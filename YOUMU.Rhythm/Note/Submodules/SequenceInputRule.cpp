#include "Note/Submodules/SequenceInputRule.h"
#include "Contract/ContractFailure.h"
#include "Note/Submodules/RuleHelpers.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

SequenceInputRule::SequenceInputRule(std::vector<NoteAction> sequence,
                                     const JudgementGrade maximumGrade,
                                     const bool allowAnyOrder)
    : sequence_(std::move(sequence)), allowAnyOrder_(allowAnyOrder), maximumGrade_(maximumGrade)
{
    if (sequence_.empty())
    {
        FailContract("An input sequence cannot be empty.");
    }
}

PerfectPlay SequenceInputRule::PlanPerfectPlay(const NoteRuleContext &context) const
{
    PerfectPlay play;
    for (const NoteAction action : sequence_)
        play.hits.push_back({action, context.noteTime});
    return play;
}

void SequenceInputRule::Reset() noexcept
{
    state_ = NoteState::Pending;
    nextActionIndex_ = 0;
}

NoteState SequenceInputRule::State() const noexcept
{
    return state_;
}

bool SequenceInputRule::CanAccept(const NoteRuleContext &, const RhythmInputEvent &input,
                                  const JudgementResult &judgement) const noexcept
{
    if (IsTerminal(state_) || nextActionIndex_ >= sequence_.size() || input.edge != InputEdge::Pressed)
        return false;
    const auto next = sequence_.begin() + static_cast<std::vector<NoteAction>::difference_type>(nextActionIndex_);
    const bool matches = allowAnyOrder_ ? std::find(next, sequence_.end(), input.action) != sequence_.end()
                                       : input.action == *next;
    return matches && IsAtLeastAsAccurateAs(judgement.grade, maximumGrade_);
}

void SequenceInputRule::ProcessInput(const NoteRuleContext &context,
                                     const RhythmInputEvent &input,
                                     const JudgementResult &judgement,
                                     NoteProcessResult &output)
{
    if (!CanAccept(context, input, judgement))
    {
        output.events.push_back(MakeEvent(context, NoteEventType::InputRejected, state_, state_,
                                          judgement, input.time, nextActionIndex_));
        return;
    }

    const NoteState before = state_;
    if (allowAnyOrder_)
    {
        const auto next = sequence_.begin() + static_cast<std::vector<NoteAction>::difference_type>(nextActionIndex_);
        std::iter_swap(next, std::find(next, sequence_.end(), input.action));
    }
    const std::size_t acceptedIndex = nextActionIndex_++;
    state_ = nextActionIndex_ == sequence_.size() ? NoteState::Completed
                                                  : NoteState::AwaitingAdditionalInput;
    output.events.push_back(MakeEvent(context, NoteEventType::HitAccepted, before, state_,
                                      judgement, input.time, acceptedIndex));
    output.events.push_back(MakeEvent(context,
                                      state_ == NoteState::Completed
                                          ? NoteEventType::Completed
                                          : NoteEventType::StageAdvanced,
                                      before, state_, judgement, input.time, acceptedIndex));
}

void SequenceInputRule::Update(const NoteRuleContext &, const NoteUpdateContext &,
                               NoteProcessResult &)
{
}

void SequenceInputRule::MarkMissed(const NoteRuleContext &context, const RhythmTime time,
                                   NoteProcessResult &output)
{
    MarkRuleMissed(context, time, state_, output, nextActionIndex_);
}

// The note waits through the BAD window like a single-hit note, though it only takes maximumGrade_ or better
// (user decision: a big note is handled like a normal note). A right colour pressed in that late part is
// rejected with a BAD grade, which the note records, and the lane moves on early when the next note is within GOOD.
RhythmTime SequenceInputRule::ExpireTime(const NoteRuleContext &context) const noexcept
{
    return context.noteTime + context.judgementProfile.HalfWindow(JudgementGrade::Bad);
}

std::optional<NoteAction> SequenceInputRule::LastHitAction() const noexcept
{
    // ProcessInput moves a hit taken out of order to the front, so the last entry is the one still waiting.
    const bool oneLeft = sequence_.size() - nextActionIndex_ == 1;
    return state_ == NoteState::AwaitingAdditionalInput && oneLeft ? std::optional{sequence_.back()} : std::nullopt;
}
