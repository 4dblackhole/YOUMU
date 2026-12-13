#pragma once

#include "Note/Submodules/INoteRule.h"
#include <vector>

class TickRollInputRule final : public INoteRule
{
  public:
    [[nodiscard]] NoteAccuracyTarget AccuracyTarget() const noexcept override
    {
        return {NoteAccuracyKind::Ticks, 0, tickTimes_.size()};
    }
    TickRollInputRule(std::vector<NoteAction> acceptedActions, RhythmTime endTime,
                      std::vector<RhythmTime> tickTimes,
                      JudgementGrade maximumGrade = JudgementGrade::Good);

    [[nodiscard]] PerfectPlay PlanPerfectPlay(const NoteRuleContext &context) const override;
    void Reset() noexcept override;
    [[nodiscard]] NoteState State() const noexcept override;
    [[nodiscard]] bool CanAccept(const NoteRuleContext &context, const RhythmInputEvent &input,
                                 const JudgementResult &judgement) const noexcept override;
    void ProcessInput(const NoteRuleContext &context, const RhythmInputEvent &input,
                      const JudgementResult &judgement, NoteProcessResult &output) override;
    void Update(const NoteRuleContext &context, const NoteUpdateContext &update,
                NoteProcessResult &output) override;
    void MarkMissed(const NoteRuleContext &context, RhythmTime time,
                    NoteProcessResult &output) override;
    [[nodiscard]] RhythmTime ExpireTime(const NoteRuleContext &context) const noexcept override;
    [[nodiscard]] std::size_t ProcessedTickCount() const noexcept override
    {
        return nextTickIndex_;
    }

  private:
    void AppendExpiredTicks(const NoteRuleContext &context, RhythmTime time,
                            NoteProcessResult &output);
    // The later of the tail and the last tick's late window edge.
    [[nodiscard]] RhythmTime FinalTime(const NoteRuleContext &context) const noexcept;
    // Every tick has been accepted or missed.
    [[nodiscard]] bool AllTicksSettled() const noexcept;
    void Complete(const NoteRuleContext &context, RhythmTime time, NoteProcessResult &output);

    const std::vector<NoteAction> acceptedActions_;
    const RhythmTime endTime_{};
    const std::vector<RhythmTime> tickTimes_; // Chronological.
    const JudgementGrade maximumGrade_{JudgementGrade::Good};
    NoteState state_{NoteState::Active};
    std::size_t nextTickIndex_{};
};
