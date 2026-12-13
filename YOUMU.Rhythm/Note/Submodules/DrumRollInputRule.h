#pragma once

#include "Note/Submodules/INoteRule.h"
#include <vector>

class DrumRollInputRule final : public INoteRule
{
  public:
    [[nodiscard]] NoteAccuracyTarget AccuracyTarget() const noexcept override
    {
        return {NoteAccuracyKind::HitCount, requiredHitCount_};
    }
    DrumRollInputRule(std::vector<NoteAction> acceptedActions, RhythmTime endTime,
                      std::size_t requiredHitCount = 1);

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
    [[nodiscard]] std::optional<NoteProgress> Progress() const noexcept override;
    // With every required hit taken, more hits change nothing (user decision: the focus may then move on early).
    [[nodiscard]] bool CanFinishEarly() const noexcept override;
    void FinishEarly(const NoteRuleContext &context, RhythmTime time, NoteProcessResult &output) override;

  private:
    [[nodiscard]] bool Filled() const noexcept { return tickCount_ >= requiredHitCount_; }
    // Completed when filled, else Missed: a roll that took some of its hits still scores their share.
    void Settle(const NoteRuleContext &context, RhythmTime time, NoteProcessResult &output);
    const std::vector<NoteAction> acceptedActions_;
    const RhythmTime endTime_{};
    NoteState state_{NoteState::Active};
    std::size_t tickCount_{};
    const std::size_t requiredHitCount_{1};
};
