#include "Note/Submodules/CountedHitInputRule.h"
#include "Note/Submodules/RuleHelpers.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

CountedHitInputRule::CountedHitInputRule(const NoteAction requiredAction,
                                         const std::size_t requiredHitCount,
                                         const JudgementGrade maximumGrade,
                                         const bool requireDistinctPhysicalKeys,
                                         const RhythmDuration maximumInterHitDuration)
    : requiredAction_(requiredAction),
      requiredHitCount_(std::max<std::size_t>(requiredHitCount, 1)),
      maximumGrade_(maximumGrade), requireDistinctPhysicalKeys_(requireDistinctPhysicalKeys),
      maximumInterHitDuration_(maximumInterHitDuration)
{
}

PerfectPlay CountedHitInputRule::PlanPerfectPlay(const NoteRuleContext &context) const
{
    return {.hits = std::vector<PerfectHit>(requiredHitCount_, {requiredAction_, context.noteTime})};
}

void CountedHitInputRule::Reset() noexcept
{
    state_ = NoteState::Pending;
    acceptedHitCount_ = 0;
    firstHitTime_.reset();
    acceptedPhysicalKeys_.Clear();
}

NoteState CountedHitInputRule::State() const noexcept
{
    return state_;
}

bool CountedHitInputRule::CanAccept(const NoteRuleContext &, const RhythmInputEvent &input,
                                    const JudgementResult &judgement) const noexcept
{
    if (IsTerminal(state_) || input.edge != InputEdge::Pressed)
    {
        return false;
    }
    if (input.action != requiredAction_ || !IsAtLeastAsAccurateAs(judgement.grade, maximumGrade_))
    {
        return false;
    }
    if (firstHitTime_ && input.time - *firstHitTime_ > maximumInterHitDuration_)
    {
        return false;
    }
    return !requireDistinctPhysicalKeys_ || !acceptedPhysicalKeys_.Contains(input.physicalKey);
}

void CountedHitInputRule::ProcessInput(const NoteRuleContext &context,
                                       const RhythmInputEvent &input,
                                       const JudgementResult &judgement,
                                       NoteProcessResult &output)
{
    if (!CanAccept(context, input, judgement))
    {
        output.events.push_back(MakeEvent(context, NoteEventType::InputRejected, state_, state_,
                                          judgement, input.time, acceptedHitCount_));
        return;
    }

    const NoteState before = state_;
    if (!firstHitTime_)
        firstHitTime_ = input.time;
    if (requireDistinctPhysicalKeys_)
        acceptedPhysicalKeys_.Insert(input.physicalKey);
    const std::size_t acceptedIndex = acceptedHitCount_++;
    state_ = acceptedHitCount_ >= requiredHitCount_ ? NoteState::Completed
                                                    : NoteState::AwaitingAdditionalInput;
    output.events.push_back(MakeEvent(context, NoteEventType::HitAccepted, before, state_,
                                      judgement, input.time, acceptedIndex));
    output.events.push_back(MakeEvent(context,
                                      state_ == NoteState::Completed
                                          ? NoteEventType::Completed
                                          : NoteEventType::StageAdvanced,
                                      before, state_, judgement, input.time, acceptedIndex));
}

void CountedHitInputRule::Update(const NoteRuleContext &, const NoteUpdateContext &,
                                 NoteProcessResult &)
{
}

void CountedHitInputRule::MarkMissed(const NoteRuleContext &context, const RhythmTime time,
                                     NoteProcessResult &output)
{
    MarkRuleMissed(context, time, state_, output, acceptedHitCount_);
}

// The note waits through the BAD window like a single-hit note, though it only takes maximumGrade_ or better
// (user decision: a big note is handled like a normal note). A right colour pressed in that late part is
// rejected with a BAD grade, which the note records, and the lane moves on early when the next note is within GOOD.
RhythmTime CountedHitInputRule::ExpireTime(const NoteRuleContext &context) const noexcept
{
    return context.noteTime + context.judgementProfile.HalfWindow(JudgementGrade::Bad);
}

std::optional<NoteAction> CountedHitInputRule::LastHitAction() const noexcept
{
    const bool oneLeft = requiredHitCount_ - acceptedHitCount_ == 1;
    return state_ == NoteState::AwaitingAdditionalInput && oneLeft ? std::optional{requiredAction_} : std::nullopt;
}
