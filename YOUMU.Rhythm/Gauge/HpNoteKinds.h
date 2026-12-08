#pragma once

#include "Note/Submodules/NoteTypes.h"

#include <optional>
#include <vector>

struct HpNoteDefinition
{
    NoteId id{};
    NoteAccuracyTarget target;
    // Half windows of the note's GREAT and GOOD grades: GOOD recovers less the closer it is to BAD.
    RhythmDuration greatWindow{}, goodWindow{};
};

class IHpNoteKind;

// One note's progress toward its HP change. The gauge owns it, one per note.
struct HpNoteState
{
    HpNoteDefinition definition;
    // The note's kind, chosen from definition.target.kind; the kinds live for the whole process.
    // style-allow(raw-pointer-member): domain library: no engine dependency
    const IHpNoteKind *kind{};
    std::vector<double> hits;
    std::vector<bool> resolvedTicks;
    std::size_t accepted{}, acceptedTicks{};
    // The timing target took a BAD, an early BAD or a POOR: it settles as a decrease.
    bool rejected{}, headSettled{}, finalized{};
};

// How one NoteAccuracyKind fills and settles the HP gauge. Each step returns the weighted rate the gauge applies,
// or nothing; level is the gauge's HpLevel value, the size of a decrease.
class IHpNoteKind
{
  public:
    virtual ~IHpNoteKind() = default;
    // The note still judges the timing of its next hit, so a rejected press or a BAD hit marks it rejected.
    [[nodiscard]] virtual bool JudgesTiming(const HpNoteState &state) const noexcept = 0;
    [[nodiscard]] virtual std::optional<double> HitAccepted(HpNoteState &state, const NoteEvent &event,
                                                            double level) const noexcept = 0;
    // A TickAccepted, TickMissed or TickRejected event.
    [[nodiscard]] virtual std::optional<double> Tick(HpNoteState &state, const NoteEvent &event) const noexcept = 0;
    // The note completed or was missed; decreases is true when it was rejected or missed.
    [[nodiscard]] virtual std::optional<double> Settle(const HpNoteState &state, bool decreases,
                                                       double level) const noexcept = 0;
};

[[nodiscard]] const IHpNoteKind &HpNoteKindOf(NoteAccuracyKind kind) noexcept;
