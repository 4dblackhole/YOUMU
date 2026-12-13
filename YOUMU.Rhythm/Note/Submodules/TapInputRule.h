#pragma once

#include "Note/Submodules/INoteRule.h"

class TapInputRule final : public INoteRule
{
  public:
    explicit TapInputRule(NoteAction requiredAction,
                          JudgementGrade maximumGrade = JudgementGrade::Bad) noexcept;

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

  private:
    const NoteAction requiredAction_{};
    const JudgementGrade maximumGrade_{JudgementGrade::Bad};
    NoteState state_{NoteState::Pending};
};
