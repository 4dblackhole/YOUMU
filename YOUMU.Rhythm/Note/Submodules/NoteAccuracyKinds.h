#pragma once

#include "Note/Submodules/NoteTypes.h"

#include <string>

// How one NoteAccuracyKind scores, judges and counts a note. NoteAccuracyTarget keeps the kind as a plain value
// (results copy and save it); code that behaves differently by kind asks the kind's implementation here.
class INoteAccuracyKind
{
  public:
    virtual ~INoteAccuracyKind() = default;
    [[nodiscard]] virtual AccuracyScore Score(const NoteAccuracy &accuracy) const noexcept = 0;
    // The note judges the timing of its next hit (early BAD, POOR, BAD recovery).
    [[nodiscard]] virtual bool JudgesTiming(const NoteAccuracy &accuracy) const noexcept = 0;
    // A press gets a timing grade against the note's own time; otherwise it is Unjudged.
    [[nodiscard]] virtual bool GradesPressTiming(const NoteAccuracy &accuracy) const noexcept = 0;
    // The note keeps one hit score per timing hit.
    [[nodiscard]] virtual bool KeepsHitScores() const noexcept = 0;
    // Every input of the note is a timing hit: no count or body to fill. A miss zeroes its hit scores, a note that
    // took every hit has an average grade, and the lane may move its focus past it.
    [[nodiscard]] virtual bool IsTimingNote() const noexcept = 0;
    virtual void CountAcceptedTick(NoteAccuracy &accuracy) const noexcept = 0;
#if defined(_DEBUG)
    // The kind's own counters for NoteAccuracy::DebugText.
    virtual void AppendDebugText(const NoteAccuracy &accuracy, std::wstring &text) const = 0;
#endif
};

// The kinds live for the whole process, so the reference never dangles.
[[nodiscard]] const INoteAccuracyKind &AccuracyKindOf(NoteAccuracyKind kind) noexcept;
