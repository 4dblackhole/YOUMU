#include "Contract/ContractFailure.h"
#include "PlaySession.h"
#include <algorithm>
#include <stdexcept>
#include <variant>

namespace
{
    // The count-in the steps of an attempt run in. A Resume moves the clock back over time the attempt had reached, and
    // the count-in lasts until the clock is there again: the latest time it had stood at, also when a pause stops the
    // count-in and another Resume goes back further. A Rewind undoes what lay ahead of its target, so it ends a count-in.
    class CountIn final
    {
      public:
        void Pass(const AttemptStep &step) noexcept
        {
            if (const auto *const resume = std::get_if<AttemptResume>(&step))
                end_ = std::max(end_, resume->from);
            else if (std::holds_alternative<AttemptRewind>(step))
                end_ = RhythmTime::min();
        }
        // Whether a step at `time` ran in a count-in that a rewind to `target` goes back into. Its keys followed notes
        // judged before the pause; those notes come back, and the keys must not judge them. A target after the count-in
        // keeps them: a key near its end may have hit the note just after it.
        [[nodiscard]] bool UndoneBy(const RhythmTime target, const RhythmTime time) const noexcept
        {
            return time < end_ && target <= end_;
        }

      private:
        RhythmTime end_{RhythmTime::min()};
    };
} // namespace

class PlaySession::HistoryStep final
{
  public:
    HistoryStep(PlaySession &session, const bool actionHeldAfter) noexcept
        : session_(session), actionHeldAfter_(actionHeldAfter)
    {
    }
    void operator()(const AttemptInput &input) const
    {
        const RhythmInputEvent event{input.time, session_.inputMapping_.at(input.key), input.key, input.edge,
                                     actionHeldAfter_};
        const auto result = session_.RouteLaneInput(event);
        session_.ApplyPhysicalInput(input.key, input.edge);
        session_.RefreshHeldActions();
        session_.AccumulateAccuracy(result, input.time, input.edge == InputEdge::Pressed);
    }
    void operator()(const AttemptClock &clock) const
    {
        session_.ResolveHeldActions(clock.heldKeys);
        session_.AccumulateAccuracy(session_.gear_.Update(clock.time, session_.heldActions_), clock.time);
    }
    // The history holds input and clock steps only.
    template <class Control> void operator()(const Control &) const noexcept {}

  private:
    PlaySession &session_; // style-allow(reference-member): one call
    bool actionHeldAfter_;
};

void PlaySession::RecordPause(const RhythmTime time, const bool menuShown)
{
    hpDisabled_ |= menuShown;
    attempt_.Add(AttemptPause{time, menuShown});
}
void PlaySession::RecordResume(const RhythmTime from, const RhythmTime to)
{
    attempt_.Add(AttemptResume{from, to});
}
void PlaySession::RecordSkip(const RhythmTime from, const RhythmTime to)
{
    attempt_.Add(AttemptSkip{from, to});
}
void PlaySession::Rewind(const RhythmTime from, const RhythmTime to)
{
    hpDisabled_ = true;
    attempt_.Add(AttemptRewind{from, to});
    RewindJudgements(to);
}
void PlaySession::RewindJudgements(RhythmTime target)
{
    if (target == RhythmTime::min())
        FailContract("The rewind target cannot be the minimum clock value.");
    // Keep strictly earlier operations, in their original execution order, without those of a count-in the target lies
    // in. Resume may have preserved state while moving the clock backwards, so
    // history is deliberately not assumed to be sorted by chart time.
    const auto steps = attempt_.Steps();
    std::vector<JudgementStep> kept;
    kept.reserve(judgementHistory_.size());
    CountIn countIn;
    std::size_t passed = 0;
    for (const auto &judged : judgementHistory_)
    {
        for (; passed < judged.index; ++passed)
            countIn.Pass(steps[passed]);
        const auto time = StepTime(steps[judged.index]);
        if (time < target && !countIn.UndoneBy(target, time))
            kept.push_back(judged);
    }
    judgementHistory_ = std::move(kept);
    ResetNoteState(!hpDisabled_);
    if (resultCollector_)
        resultCollector_->ResetJudgements();
    for (const auto &step : judgementHistory_)
        std::visit(HistoryStep{*this, step.actionHeldAfter}, attempt_.Steps()[step.index]);
    // Catch up to the open left boundary without grading target-time notes. The catch-up is a clock step like any
    // other; a replay that runs it again after its own rewind finds nothing left to judge.
    static_cast<void>(UpdateNotes(target - RhythmDuration{1}, HeldKeySet()));
}
void PlaySession::RetireRemaining(RhythmTime time)
{
    attempt_.Add(AttemptRetire{time});
    RetireNotes(time);
}
void PlaySession::RetireNotes(const RhythmTime time)
{
    gear_.RetireRemaining(time, [this](const NoteProcessResult &result)
    {
        if (hp_ != nullptr && !hpDisabled_)
            hp_->Consume(result, false);
        for (const auto &accuracy : result.finalizedAccuracies)
        {
            if (resultCollector_)
                resultCollector_->RecordRetirement(accuracy);
            ++finalizedNoteCount_; // Zero contribution, including partially played long notes.
        }
    });
    static_cast<void>(gear_.Update(time)); // Advance each lane past its terminal notes.
    lastNoteAccuracy_.reset();
}
