#include "Note/Submodules/RuleBasedNote.h"
#include "Contract/ContractFailure.h"
#include "Note/Submodules/NoteAccuracyKinds.h"
#include "Note/Submodules/RuleHelpers.h"
#include <algorithm>
#include <format>
#include <iterator>
#include <numeric>
#include <stdexcept>
#include <utility>

RuleBasedNote::RuleBasedNote(const NoteId id, const RhythmTime timing,
                             const AccuracyRange &profile,
                             std::unique_ptr<INoteRule> rule,
                             std::unique_ptr<const INoteSoundPolicy> soundPolicy)
    : id_(id), timing_(timing), profile_(profile), rule_(std::move(rule)),
      soundPolicy_(std::move(soundPolicy))
{
    if (rule_ == nullptr)
    {
        FailContract("A rule-based note requires a profile and input rule.");
    }
    accuracy_.noteId = id_;
    accuracy_.target = rule_->AccuracyTarget();
    if (AccuracyKindOf(accuracy_.target.kind).KeepsHitScores())
    {
        accuracy_.hitScoreRates.Resize(accuracy_.target.hits);
    }
}

RuleBasedNote::~RuleBasedNote() = default;

const NoteAccuracy &RuleBasedNote::Accuracy() const noexcept
{
    return accuracy_;
}

NoteId RuleBasedNote::Id() const noexcept
{
    return id_;
}

RhythmTime RuleBasedNote::Timing() const noexcept
{
    return timing_;
}

RhythmTime RuleBasedNote::ExpireTime() const noexcept
{
    return rule_->ExpireTime(Context());
}

NoteState RuleBasedNote::State() const noexcept
{
    return rule_->State();
}

std::optional<NoteProgress> RuleBasedNote::Progress() const noexcept
{
    return rule_->Progress();
}

std::optional<NoteAction> RuleBasedNote::LastHitAction() const noexcept
{
    return rule_->LastHitAction();
}

std::size_t RuleBasedNote::ProcessedTickCount() const noexcept
{
    return rule_->ProcessedTickCount();
}

#if defined(_DEBUG)
std::wstring RuleBasedNote::DebugText() const
{
    std::wstring result =
        std::format(L"Note #{}  {}  timing={} us  expire={} us", id_, StateName(State()),
                    timing_.count(), ExpireTime().count());
    if (const std::optional<NoteProgress> progress = Progress())
    {
        result += std::format(L"  progress={}/{}", progress->accepted, progress->required);
    }
    return result + L"\n" + accuracy_.DebugText();
}
#endif

const AccuracyRange &RuleBasedNote::Profile() const noexcept
{
    return profile_;
}

PerfectPlay RuleBasedNote::PlanPerfectPlay() const
{
    return rule_->PlanPerfectPlay(Context());
}

JudgementResult RuleBasedNote::Preview(const RhythmInputEvent &input) const noexcept
{
    // Count-only intervals and a hold's body have no head timing grade.
    // Once accepted, the head must never gate or grade subsequent body input.
    if (!AccuracyKindOf(accuracy_.target.kind).GradesPressTiming(accuracy_))
        return {JudgementGrade::Unjudged, {}, 1.0};
    return profile_.Evaluate(timing_, input.time);
}

bool RuleBasedNote::CanAccept(const RhythmInputEvent &input) const noexcept
{
    const JudgementResult judgement = Preview(input);
    return rule_->CanAccept(Context(), input, judgement);
}

NoteProcessResult RuleBasedNote::ProcessInput(const RhythmInputEvent &input)
{
    NoteProcessResult result;
    const JudgementResult judgement = Preview(input);
    const bool judgesTiming = JudgesTiming();
    const bool retrying = retry_.has_value();
    // Asked before the rule changes state: a later hit of a large note must not see its own first hit.
    const bool wrongPress = IsWrongPress(input);
    if (!wrongPress && WaitsForGoodAfterPoor(input, judgement))
    {
        // A note with a POOR takes only GOOD or better (user decision); a BAD press is shown but counts nothing.
        result.events.push_back(MakeEvent(Context(), NoteEventType::InputRejected, State(), State(), judgement,
                                          input.time));
        AppendAudioCues(result);
        return result;
    }
    rule_->ProcessInput(Context(), input, judgement, result);
    if (wrongPress)
        for (NoteEvent &event : result.events)
            event.wrongPress = event.type == NoteEventType::InputRejected;
    if (judgesTiming && input.edge == InputEdge::Pressed && std::ranges::any_of(result.events, IsPoor))
    {
        poorOnTimingTarget_ = true;
        retry_ = RetryReason::Poor;
    }
    MarkTimingOutcome(result, judgesTiming, retrying);
    // A right colour too late for a note that only takes GOOD or better is a timing mistake like an early BAD
    // (user decision): the note is a BAD from here on, also when nothing else reaches it and it is missed.
    if (input.edge == InputEdge::Pressed && std::ranges::any_of(result.events, IsLateBad))
        RecordEarlyBad();
    for (NoteEvent &event : result.events)
    {
        if (event.type == NoteEventType::HitAccepted ||
            event.type == NoteEventType::TickAccepted)
        {
            event.inputAction = input.action;
        }
    }
    AccumulateAccuracy(result);
    AppendAudioCues(result);
    return result;
}

NoteProcessResult RuleBasedNote::Update(const NoteUpdateContext &update)
{
    NoteProcessResult result;
    rule_->Update(Context(), update, result);
    AccumulateAccuracy(result);
    AppendAudioCues(result);
    return result;
}

NoteProcessResult RuleBasedNote::MarkMissed(const RhythmTime time)
{
    NoteProcessResult result;
    rule_->MarkMissed(Context(), time, result);
    AccumulateAccuracy(result);
    AppendAudioCues(result);
    return result;
}

bool RuleBasedNote::CanFinishEarly() const noexcept
{
    return rule_->CanFinishEarly();
}

NoteProcessResult RuleBasedNote::FinishEarly(const RhythmTime time)
{
    NoteProcessResult result;
    rule_->FinishEarly(Context(), time, result);
    AccumulateAccuracy(result);
    AppendAudioCues(result);
    return result;
}

bool RuleBasedNote::JudgesTiming() const noexcept
{
    return accuracy_.JudgesTiming();
}

void RuleBasedNote::MarkTimingOutcome(NoteProcessResult &result, const bool judgedTiming, const bool retrying)
{
    if (!judgedTiming)
        return;
    for (NoteEvent &event : result.events)
    {
        const bool head = event.type == NoteEventType::HitAccepted || event.type == NoteEventType::HoldStarted;
        if (!head)
            continue;
        // The hit that answers an early BAD or a POOR is a BAD recovery; a late BAD is a BAD by itself.
        event.recovery = retrying;
        if (retrying || event.judgement.grade == JudgementGrade::Bad)
            badOnTimingTarget_ = true;
    }
    const bool answered = std::ranges::any_of(result.events, [](const NoteEvent &event) {
        return event.type == NoteEventType::HitAccepted;
    });
    if (answered)
        retry_.reset();
}

bool RuleBasedNote::IsWrongPress(const RhythmInputEvent &input) const noexcept
{
    if (input.edge != InputEdge::Pressed || !JudgesTiming())
        return false;
    if (!IsAtLeastAsAccurateAs(Preview(input).grade, JudgementGrade::Bad))
        return false;
    // Ask the rule about the same key on the note's exact time, so only the colour (or the hit order of a
    // purple note) decides; timing alone never makes a POOR here.
    RhythmInputEvent onTime = input;
    onTime.time = timing_;
    return !rule_->CanAccept(Context(), onTime, {JudgementGrade::Max, RhythmDuration::zero(), 1.0});
}

bool RuleBasedNote::WaitsForGoodAfterPoor(const RhythmInputEvent &input, const JudgementResult &judgement) const noexcept
{
    if (input.edge != InputEdge::Pressed || !poorOnTimingTarget_)
        return false;
    return JudgesTiming() && judgement.grade == JudgementGrade::Bad;
}

void RuleBasedNote::RecordEarlyBad() noexcept
{
    // A note with a POOR stays a POOR: a BAD press before it neither counts nor changes what it waits for.
    if (!JudgesTiming() || poorOnTimingTarget_)
        return;
    badOnTimingTarget_ = true;
    retry_ = RetryReason::EarlyBad;
}

void RuleBasedNote::Reset() noexcept
{
    rule_->Reset();
    std::ranges::fill(accuracy_.hitScoreRates, 0.0);
    accuracy_.acceptedHits = 0;
    accuracy_.acceptedTicks = 0;
    accuracy_.finalized = false;
    accuracy_.rejectedTiming = false;
    accuracy_.averageGrade = JudgementGrade::Unjudged;
    leastAccurateHit_ = JudgementGrade::Max;
    poorOnTimingTarget_ = badOnTimingTarget_ = false;
    retry_.reset();
}

void RuleBasedNote::AccumulateAccuracy(NoteProcessResult &result)
{
    if (accuracy_.finalized)
    {
        return;
    }
    for (NoteEvent &event : result.events)
    {
        const bool rejected = poorOnTimingTarget_ || badOnTimingTarget_;
        if (event.type == NoteEventType::HitAccepted)
        {
            if (event.hitIndex < accuracy_.hitScoreRates.size())
            {
                accuracy_.hitScoreRates[event.hitIndex] = rejected ? 0.0 : event.judgement.scoreRate;
            }
            leastAccurateHit_ = std::max(leastAccurateHit_, event.judgement.grade); // The enum runs from the best.
            ++accuracy_.acceptedHits;
        }
        else if (event.type == NoteEventType::TickAccepted)
        {
            AccuracyKindOf(accuracy_.target.kind).CountAcceptedTick(accuracy_);
        }
        else if (event.type == NoteEventType::Completed || event.type == NoteEventType::Missed)
        {
            // A BAD, early BAD or POOR settles the timing target (every hit, or only a Buzz head) at zero. So does a
            // timing note missed with a hit untaken, such as a big note hit on one side only (user decision: MISS).
            const bool missedTimingNote =
                event.type == NoteEventType::Missed && AccuracyKindOf(accuracy_.target.kind).IsTimingNote();
            if (rejected || missedTimingNote)
                std::ranges::fill(accuracy_.hitScoreRates, 0.0);
            accuracy_.rejectedTiming = rejected;
            accuracy_.averageGrade = TookEveryHit(rejected) ? profile_.GradeForHits(accuracy_.Score(), leastAccurateHit_)
                                                            : JudgementGrade::Unjudged;
            event.leftAtEarlyBad = event.type == NoteEventType::Missed && retry_ == RetryReason::EarlyBad;
            event.leftAtPoor = event.type == NoteEventType::Missed && poorOnTimingTarget_;
            accuracy_.finalized = true;
            result.finalizedAccuracies.push_back(accuracy_);
            break;
        }
    }
}

bool RuleBasedNote::TookEveryHit(const bool rejected) const noexcept
{
    if (rejected || !AccuracyKindOf(accuracy_.target.kind).IsTimingNote())
        return false;
    return accuracy_.acceptedHits >= accuracy_.target.hits;
}

NoteRuleContext RuleBasedNote::Context() const noexcept
{
    return {id_, timing_, profile_};
}

void RuleBasedNote::AppendAudioCues(NoteProcessResult &result) const
{
    if (soundPolicy_ == nullptr)
    {
        return;
    }
    for (const NoteEvent &event : result.events)
    {
        soundPolicy_->AppendAudioCues(event, result.audioCues);
    }
}
