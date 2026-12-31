#pragma once

#include "Note/Submodules/NoteTypes.h"
#include "Note/Submodules/PerfectPlay.h"
#include <span>

struct NoteRuleContext
{
    NoteId noteId{};
    RhythmTime noteTime{};
    const AccuracyRange &judgementProfile; // style-allow(reference-member): domain library: no engine dependency
};

struct NoteUpdateContext
{
    RhythmTime time{};
    std::span<const NoteAction> heldActions;

    [[nodiscard]] bool IsHeld(NoteAction action) const noexcept;
};

struct NoteProgress
{
    std::size_t accepted{};
    std::size_t required{};

    [[nodiscard]] bool operator==(const NoteProgress &) const noexcept = default;
};

class INoteRule
{
  public:
    virtual ~INoteRule() = default;
    [[nodiscard]] virtual NoteAccuracyTarget AccuracyTarget() const noexcept
    {
        return {};
    }
    // How to play this note to 100%, whatever state it is in.
    [[nodiscard]] virtual PerfectPlay PlanPerfectPlay(const NoteRuleContext &context) const = 0;
    virtual void Reset() noexcept = 0;
    [[nodiscard]] virtual NoteState State() const noexcept = 0;
    [[nodiscard]] virtual bool CanAccept(const NoteRuleContext &context,
                                         const RhythmInputEvent &input,
                                         const JudgementResult &judgement) const noexcept = 0;
    virtual void ProcessInput(const NoteRuleContext &context, const RhythmInputEvent &input,
                              const JudgementResult &judgement, NoteProcessResult &output) = 0;
    virtual void Update(const NoteRuleContext &context, const NoteUpdateContext &update,
                        NoteProcessResult &output) = 0;
    virtual void MarkMissed(const NoteRuleContext &context, RhythmTime time,
                            NoteProcessResult &output) = 0;
    [[nodiscard]] virtual RhythmTime ExpireTime(
        const NoteRuleContext &context) const noexcept = 0;
    // The note took everything it needs and only waits for its end. The lane then ends it with FinishEarly as soon as
    // a later note is within its GOOD range, so that note takes the next input.
    [[nodiscard]] virtual bool CanFinishEarly() const noexcept
    {
        return false;
    }
    // Completes the note at time; called only while CanFinishEarly.
    virtual void FinishEarly(const NoteRuleContext &, RhythmTime, NoteProcessResult &)
    {
    }
    [[nodiscard]] virtual std::optional<NoteProgress> Progress() const noexcept
    {
        return std::nullopt;
    }
    // The action of the one hit a note of several hits still needs, once it took the others; nothing while more hits
    // remain, after the note settled, and for a rule that does not end on a fixed list of hits.
    [[nodiscard]] virtual std::optional<NoteAction> LastHitAction() const noexcept
    {
        return std::nullopt;
    }
    // Prefix of accepted or missed ticks. Rendering must not infer this
    // from elapsed time because tick input may be accepted early.
    [[nodiscard]] virtual std::size_t ProcessedTickCount() const noexcept
    {
        return 0;
    }
};
