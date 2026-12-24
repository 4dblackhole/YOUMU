#pragma once

#include "Note/Submodules/INoteRule.h"
#include <optional>

class CountedHitInputRule final : public INoteRule
{
  public:
    [[nodiscard]] NoteAccuracyTarget AccuracyTarget() const noexcept override
    {
        return {NoteAccuracyKind::TimingHits, requiredHitCount_};
    }
    CountedHitInputRule(NoteAction requiredAction, std::size_t requiredHitCount,
                        JudgementGrade maximumGrade = JudgementGrade::Good,
                        bool requireDistinctPhysicalKeys = false,
                        RhythmDuration maximumInterHitDuration = RhythmDuration::max());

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
    [[nodiscard]] std::optional<NoteAction> LastHitAction() const noexcept override;

  private:
    const NoteAction requiredAction_{};
    const std::size_t requiredHitCount_{1};
    const JudgementGrade maximumGrade_{JudgementGrade::Good};
    const bool requireDistinctPhysicalKeys_{};
    const RhythmDuration maximumInterHitDuration_{RhythmDuration::max()};
    NoteState state_{NoteState::Pending};
    std::size_t acceptedHitCount_{};
    std::optional<RhythmTime> firstHitTime_; // Set by the first accepted hit.
    PhysicalKeySet acceptedPhysicalKeys_;    // Recorded only when the hits need distinct keys.
};
