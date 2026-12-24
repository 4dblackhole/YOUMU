#pragma once

#include "Note/Submodules/INoteRule.h"

class INote
{
  public:
    virtual ~INote() = default;
    [[nodiscard]] virtual const NoteAccuracy &Accuracy() const noexcept = 0;
    [[nodiscard]] virtual NoteId Id() const noexcept = 0;
    [[nodiscard]] virtual RhythmTime Timing() const noexcept = 0;
    [[nodiscard]] virtual RhythmTime ExpireTime() const noexcept = 0;
    [[nodiscard]] virtual NoteState State() const noexcept = 0;
    [[nodiscard]] virtual std::optional<NoteProgress> Progress() const noexcept = 0;
    // The action that ends the note with its next hit, when only that hit is left of several (INoteRule).
    [[nodiscard]] virtual std::optional<NoteAction> LastHitAction() const noexcept { return std::nullopt; }
    [[nodiscard]] virtual std::size_t ProcessedTickCount() const noexcept = 0;
#if defined(_DEBUG)
    [[nodiscard]] virtual std::wstring DebugText() const = 0;
#endif
    [[nodiscard]] virtual const AccuracyRange &Profile() const noexcept = 0;
    // How to play this note to 100% (INoteRule).
    [[nodiscard]] virtual PerfectPlay PlanPerfectPlay() const = 0;
    [[nodiscard]] virtual JudgementResult Preview(
        const RhythmInputEvent &input) const noexcept = 0;
    [[nodiscard]] virtual bool CanAccept(const RhythmInputEvent &input) const noexcept = 0;
    [[nodiscard]] virtual NoteProcessResult ProcessInput(const RhythmInputEvent &input) = 0;
    [[nodiscard]] virtual NoteProcessResult Update(const NoteUpdateContext &update) = 0;
    [[nodiscard]] virtual NoteProcessResult MarkMissed(RhythmTime time) = 0;
    // The note took everything it needs and only waits for its end (INoteRule).
    [[nodiscard]] virtual bool CanFinishEarly() const noexcept { return false; }
    // Completes the note at time; called only while CanFinishEarly.
    [[nodiscard]] virtual NoteProcessResult FinishEarly(RhythmTime) { return {}; }
    virtual void Reset() noexcept = 0;
    // The lane reports an early BAD on this note's timing target; the note stays in focus and settles as a BAD.
    virtual void RecordEarlyBad() noexcept {}
    // A press within the timing target's BAD window that the note would refuse even on time (a wrong colour).
    [[nodiscard]] virtual bool IsWrongPress(const RhythmInputEvent &) const noexcept { return false; }
};
