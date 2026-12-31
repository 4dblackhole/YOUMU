#pragma once

#include "Note/Submodules/INote.h"
#include "Note/Submodules/NoteSoundPolicy.h"
#include <cstdint>
#include <memory>
#include <optional>

class RuleBasedNote final : public INote
{
  public:
    // The note borrows profile; its owner (PlaySession::AddAccuracyRange, or a test's local) outlives the note.
    RuleBasedNote(NoteId id, RhythmTime timing, const AccuracyRange &profile,
                  std::unique_ptr<INoteRule> rule,
                  std::unique_ptr<const INoteSoundPolicy> soundPolicy = {});
    ~RuleBasedNote() override;
    [[nodiscard]] const NoteAccuracy &Accuracy() const noexcept override;

    [[nodiscard]] NoteId Id() const noexcept override;
    [[nodiscard]] RhythmTime Timing() const noexcept override;
    [[nodiscard]] RhythmTime ExpireTime() const noexcept override;
    [[nodiscard]] NoteState State() const noexcept override;
    [[nodiscard]] std::optional<NoteProgress> Progress() const noexcept override;
    [[nodiscard]] std::optional<NoteAction> LastHitAction() const noexcept override;
    [[nodiscard]] std::size_t ProcessedTickCount() const noexcept override;
#if defined(_DEBUG)
    [[nodiscard]] std::wstring DebugText() const override;
#endif
    [[nodiscard]] const AccuracyRange &Profile() const noexcept override;
    [[nodiscard]] PerfectPlay PlanPerfectPlay() const override;
    [[nodiscard]] JudgementResult Preview(
        const RhythmInputEvent &input) const noexcept override;
    [[nodiscard]] bool CanAccept(const RhythmInputEvent &input) const noexcept override;
    [[nodiscard]] NoteProcessResult ProcessInput(const RhythmInputEvent &input) override;
    [[nodiscard]] NoteProcessResult Update(const NoteUpdateContext &update) override;
    [[nodiscard]] NoteProcessResult MarkMissed(RhythmTime time) override;
    [[nodiscard]] bool CanFinishEarly() const noexcept override;
    [[nodiscard]] NoteProcessResult FinishEarly(RhythmTime time) override;
    void Reset() noexcept override;
    void RecordEarlyBad() noexcept override;
    [[nodiscard]] bool IsWrongPress(const RhythmInputEvent &input) const noexcept override;

  private:
    [[nodiscard]] NoteRuleContext Context() const noexcept;
    [[nodiscard]] bool JudgesTiming() const noexcept;
    // A timing note that took all its hits without a BAD or POOR: it has an average grade.
    [[nodiscard]] bool TookEveryHit(bool rejected) const noexcept;
    // A right-colour press in BAD on a note that already took a POOR: rejected without a count.
    [[nodiscard]] bool WaitsForGoodAfterPoor(const RhythmInputEvent &input,
                                             const JudgementResult &judgement) const noexcept;
    void MarkTimingOutcome(NoteProcessResult &result, bool judgedTiming, bool retrying);
    void AppendAudioCues(NoteProcessResult &result) const;
    void AccumulateAccuracy(NoteProcessResult &result);

    const NoteId id_{};
    const RhythmTime timing_{};
    // style-allow(reference-member): domain library: no engine dependency (see the constructor)
    const AccuracyRange &profile_;
    std::unique_ptr<INoteRule> rule_;
    std::unique_ptr<const INoteSoundPolicy> soundPolicy_;
    NoteAccuracy accuracy_;
    bool poorOnTimingTarget_{};
    // A late BAD or an early BAD on the timing target: the note settles as a BAD (accuracy zero).
    bool badOnTimingTarget_{};
    // The worst grade among the hits taken so far (AccuracyRange::GradeForHits).
    JudgementGrade leastAccurateHit_{JudgementGrade::Max};
    // The last rejection waiting for a retry of the same hit.
    enum class RetryReason : std::uint8_t
    {
        EarlyBad,
        Poor,
    };
    std::optional<RetryReason> retry_;
};
