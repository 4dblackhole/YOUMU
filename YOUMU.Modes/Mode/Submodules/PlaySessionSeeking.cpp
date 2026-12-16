#include "Contract/ContractFailure.h"
#include "PlaySession.h"
#include <stdexcept>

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
        session_.AccumulateAccuracy(result, input.edge == InputEdge::Pressed);
    }
    void operator()(const AttemptClock &clock) const
    {
        session_.ResolveHeldActions(clock.heldKeys);
        session_.AccumulateAccuracy(session_.gear_.Update(clock.time, session_.heldActions_));
    }
    // The history holds input and clock steps only.
    template <class Control> void operator()(const Control &) const noexcept {}

  private:
    PlaySession &session_;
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
    // Keep strictly earlier operations, in their original execution order.
    // Resume may have preserved state while moving the clock backwards, so
    // history is deliberately not assumed to be sorted by chart time.
    std::erase_if(judgementHistory_, [this, target](const JudgementStep &step)
                  { return StepTime(attempt_.Steps()[step.index]) >= target; });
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
    gear_.RetireRemaining(time, [this](const NoteProcessResult &result)
    {
        if (!hpDisabled_)
            for (IHpGauge &gauge : hpGauges_) gauge.Consume(result, false);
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
