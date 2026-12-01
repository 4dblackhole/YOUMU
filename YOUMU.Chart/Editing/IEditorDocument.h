#pragma once
#include "Model/Submodules/EditError.h"
#include "Timing/MusicalTimeline.h"
#include <optional>
#include <span>
#include <string>
#include <string_view>

struct EditorNoteSelection
{
    CompiledPatternNote head;
    std::optional<CompiledPatternNote> tail;
};

// Common editable score projection. A format adapter keeps its original
// source data and owns validation/serialization; Save must not discard it.
// An edit the document's rules reject returns its EditError and changes nothing; only real failures
// (I/O, exhausted IDs, a note ID that no longer exists) throw.
class IEditorDocument
{
  public:
    virtual ~IEditorDocument() = default;
    virtual const PatternDocument &Pattern() const = 0;
    virtual const std::filesystem::path &SourcePath() const { return Pattern().sourcePath; }
    virtual const EffectDocument &Effects() const = 0;
    virtual const MusicalTimeline &Timeline() const noexcept = 0;
    virtual const std::vector<CompiledPatternNote> &Notes() const = 0;
    // Queries include long-note partners spanning the requested viewport.
    // Each adapter must implement its own indexed projection and pairing policy.
    // They replace `notes` with the matches in (timing, source ID) order, each once. The pointers borrow this
    // document's notes until its next change (Revision); callers keep the vector to reuse its storage.
    virtual void NotesInMeasures(std::int64_t, std::int64_t, std::vector<const CompiledPatternNote *> &notes) const = 0;
    virtual void NotesInTimeRange(RhythmTime, RhythmTime, std::vector<const CompiledPatternNote *> &notes) const = 0;
    virtual const std::vector<TimingDirective> &Timing() const { return Pattern().timing; }
    // The first and last note times; nothing for a document without notes.
    virtual std::optional<std::pair<RhythmTime, RhythmTime>> NoteTimeRange() const
    {
        const auto &notes = Notes();
        if (notes.empty())
            return std::nullopt;
        return std::pair{notes.front().timing, notes.back().timing};
    }
    virtual std::uint64_t AudioSourceRevision() const noexcept { return Revision(); }
    // Display values, drawn every frame. Where a curve has no value (load-time validation samples only 129 points),
    // they give that curve's last good value, else its From value, and keep the first such failure in
    // AutomationError until the next change (Revision); they do not throw for one (AutomationFallback).
    virtual double EffectValueAt(EffectCommandType type, MusicalPosition position, double fallback = 1) const = 0;
    // `command` is one of Effects().commands, sampled at `progress` (0..1) of its Area.
    virtual double CurveValueAt(const EffectCommand &command, double progress) const = 0;
    // "file:line [target] cause" of the first curve that had no value since the last change; empty when none had.
    [[nodiscard]] virtual std::string_view AutomationError() const noexcept = 0;
    virtual double MinimumScrollMultiplier() const { return 1; }
    virtual long double ScrollDistance(RhythmTime target, RhythmTime current) const
    { return static_cast<long double>(target.count()) - static_cast<long double>(current.count()); }
    virtual bool Dirty() const noexcept = 0;
    virtual std::uint64_t Revision() const noexcept = 0;
    [[nodiscard]] virtual std::optional<EditError> Replace(PatternDocument pattern, EffectDocument effects) = 0;
    [[nodiscard]] virtual std::optional<EditError> ReplaceTiming(std::vector<TimingDirective> timing) = 0;
    [[nodiscard]] virtual std::optional<EditError> ReplaceEffects(EffectDocument effects) = 0;
    // Removes the replaced notes (with their long-note partners) and adds the
    // new note as one edit. The mode decides which notes a placement replaces.
    [[nodiscard]] virtual std::optional<EditError> AddNote(MusicalPosition position, int keyType,
                                                           std::optional<MusicalPosition> end = {},
                                                           std::vector<std::string> extra = {},
                                                           std::span<const std::size_t> replaced = {}) = 0;
    // Returns copies with stable IDs; selecting a tail resolves its head.
    virtual std::optional<EditorNoteSelection> FindNote(std::size_t sourceOrder) const = 0;
    [[nodiscard]] virtual std::optional<EditError> UpdateNote(std::size_t sourceOrder, PatternNote head,
                                                              std::optional<MusicalPosition> end) = 0;
    virtual void DeleteNote(std::size_t sourceOrder) = 0;
    [[nodiscard]] virtual std::optional<EditError> SetMeasureLength(std::int64_t measure, Rational length) = 0;
    virtual bool CanUndo() const noexcept
    {
        return false;
    }
    virtual bool CanRedo() const noexcept
    {
        return false;
    }
    virtual void Undo()
    {
    }
    virtual void Redo()
    {
    }
    // A missing save path or recovery files left by an interrupted save are an EditError; I/O failures throw.
    [[nodiscard]] virtual std::optional<EditError> Save() = 0;
};
