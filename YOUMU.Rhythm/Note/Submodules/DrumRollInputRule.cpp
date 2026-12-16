#include "Note/Submodules/DrumRollInputRule.h"
#include "Contract/ContractFailure.h"
#include "Note/Submodules/RuleHelpers.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

DrumRollInputRule::DrumRollInputRule(std::vector<NoteAction> acceptedActions,
                                     const RhythmTime endTime,
                                     const std::size_t requiredHitCount)
    : acceptedActions_(std::move(acceptedActions)), endTime_(endTime),
      requiredHitCount_(std::max<std::size_t>(requiredHitCount, 1))
{
    if (acceptedActions_.empty())
    {
        FailContract("A drum-roll rule needs at least one input action.");
    }
}

PerfectPlay DrumRollInputRule::PlanPerfectPlay(const NoteRuleContext &context) const
{
    PerfectPlay play{.end = endTime_};
    for (std::size_t i = 0; i < requiredHitCount_; ++i)
        play.hits.push_back({acceptedActions_.front(), EvenHitTime(context.noteTime, endTime_, requiredHitCount_, i)});
    return play;
}

void DrumRollInputRule::Reset() noexcept
{
    state_ = NoteState::Active;
    tickCount_ = 0;
}

NoteState DrumRollInputRule::State() const noexcept
{
    return state_;
}

bool DrumRollInputRule::CanAccept(const NoteRuleContext &context, const RhythmInputEvent &input,
                                  const JudgementResult &) const noexcept
{
    if (IsTerminal(state_) || input.edge != InputEdge::Pressed)
        return false;
    const bool inWindow = input.time >= context.noteTime && input.time <= endTime_;
    return inWindow && std::ranges::find(acceptedActions_, input.action) != acceptedActions_.end();
}

void DrumRollInputRule::ProcessInput(const NoteRuleContext &context,
                                     const RhythmInputEvent &input,
                                     const JudgementResult &judgement,
                                     NoteProcessResult &output)
{
    if (!CanAccept(context, input, judgement))
    {
        // A roll judges no timing: a press outside its body (before the head or after the tail) is not graded, so it
        // is never a POOR (BAD is timing, POOR is a wrong action; user decision).
        output.events.push_back(MakeEvent(context, NoteEventType::InputRejected, state_, state_,
                                          {JudgementGrade::Unjudged, {}, 0.0}, input.time));
        return;
    }
    output.events.push_back(MakeEvent(context, NoteEventType::TickAccepted, state_, state_,
                                      {JudgementGrade::Unjudged, {}, 1.0}, input.time, 0,
                                      tickCount_++));
}

void DrumRollInputRule::Update(const NoteRuleContext &context, const NoteUpdateContext &update,
                               NoteProcessResult &output)
{
    if (IsTerminal(state_) || update.time < endTime_)
    {
        return;
    }
    Settle(context, endTime_, output);
}

bool DrumRollInputRule::CanFinishEarly() const noexcept
{
    return !IsTerminal(state_) && Filled();
}

void DrumRollInputRule::FinishEarly(const NoteRuleContext &context, const RhythmTime time, NoteProcessResult &output)
{
    if (CanFinishEarly())
        Settle(context, time, output);
}

void DrumRollInputRule::Settle(const NoteRuleContext &context, const RhythmTime time, NoteProcessResult &output)
{
    const NoteState before = state_;
    state_ = Filled() ? NoteState::Completed : NoteState::Missed;
    output.events.push_back(MakeEvent(
        context,
        state_ == NoteState::Completed ? NoteEventType::Completed : NoteEventType::Missed,
        before, state_, {JudgementGrade::Unjudged, {}, 1.0}, time, tickCount_));
}

void DrumRollInputRule::MarkMissed(const NoteRuleContext &context, const RhythmTime time,
                                   NoteProcessResult &output)
{
    MarkRuleMissed(context, time, state_, output, tickCount_);
}

RhythmTime DrumRollInputRule::ExpireTime(const NoteRuleContext &) const noexcept
{
    return endTime_;
}

std::optional<NoteProgress> DrumRollInputRule::Progress() const noexcept
{
    return NoteProgress{tickCount_, requiredHitCount_};
}
