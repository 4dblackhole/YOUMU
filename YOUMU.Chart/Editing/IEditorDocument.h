#pragma once
#include "Model/Submodules/EditError.h"
#include "Model/Submodules/MusicDocument.h"
#include "Timing/MusicalTimeline.h"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

struct EditorNoteSelection
{
    CompiledPatternNote head;
    std::optional<CompiledPatternNote> tail;
};

// The YMP action of a long note's tail.
inline constexpr int LongNoteTailAction = 2;

// What a document says about its chart besides the notes and timing. It borrows the document until its next change.
class EditorChartHeader
{
  public:
    explicit EditorChartHeader(const PatternDocument &pattern) noexcept : pattern_(pattern) {}
    [[nodiscard]] const std::string &Name() const noexcept { return pattern_.name; }
    [[nodiscard]] const std::string &Mode() const noexcept { return pattern_.mode; }
    [[nodiscard]] const std::filesystem::path &BackgroundFile() const noexcept { return pattern_.backgroundFile; }
    [[nodiscard]] double PatternOffsetMilliseconds() const noexcept { return pattern_.patternOffsetMilliseconds; }
    // The BG's centre offset in play screen units (x right, y up).
    [[nodiscard]] double BackgroundOffsetX() const noexcept { return pattern_.backgroundOffsetX; }
    [[nodiscard]] double BackgroundOffsetY() const noexcept { return pattern_.backgroundOffsetY; }
    [[nodiscard]] const std::vector<std::int64_t> &SystemBreakMeasures() const noexcept
    {
        return pattern_.systemBreakMeasures;
    }

  private:
    const PatternDocument &pattern_; // style-allow(reference-member): domain library: no engine dependency
};

// The notes one edit took away and put in; a changed note is in both. Nothing else of the document changed.
struct EditorNotePatch
{
    std::uint64_t revision{}; // The document's revision after the edit.
    std::vector<CompiledPatternNote> removed, added;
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
    // For what is drawn on every build: Pattern() copies every note after each edit.
    [[nodiscard]] virtual EditorChartHeader Header() const { return EditorChartHeader(Pattern()); }
    // Notes without long-note tails.
    [[nodiscard]] virtual std::size_t HeadCount() const
    {
        const auto &notes = Pattern().notes;
        return static_cast<std::size_t>(std::ranges::count_if(notes, [](const auto &note) { return note.actionType != LongNoteTailAction; }));
    }
    // The last edit when it changed notes alone. Only the one that made the current revision is of use to a caller.
    [[nodiscard]] virtual const EditorNotePatch *LastNotePatch() const noexcept { return nullptr; }
    virtual const std::filesystem::path &SourcePath() const { return Pattern().sourcePath; }
    virtual const EffectDocument &Effects() const = 0;
    // The song's YMM as the editor holds it (its sourcePath is the file); none when the chart was opened without one.
    [[nodiscard]] virtual const std::optional<MusicDocument> &Music() const = 0;
    virtual const MusicalTimeline &Timeline() const noexcept = 0;
    virtual const std::vector<CompiledPatternNote> &Notes() const = 0;
    // Hands every note of Notes(), in its order, to `visit`. For what only reads them after an edit: a document that
    // makes Notes() as a copy need not make it for this.
    virtual void VisitNotes(const std::function<void(const CompiledPatternNote &)> &visit) const
    {
        std::ranges::for_each(Notes(), visit);
    }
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
    // The effect command of `type` in force at `position` (one of Effects().commands), or null when none is. A display
    // reads its value through EditorDisplayValues, which remembers what a curve without a value showed.
    [[nodiscard]] virtual const EffectCommand *ActiveEffect(EffectCommandType type, MusicalPosition position) const = 0;
    virtual double MinimumScrollMultiplier() const { return 1; }
    virtual long double ScrollDistance(RhythmTime target, RhythmTime current) const
    { return static_cast<long double>(target.count()) - static_cast<long double>(current.count()); }
    virtual bool Dirty() const noexcept = 0;
    virtual std::uint64_t Revision() const noexcept = 0;
    [[nodiscard]] virtual std::optional<EditError> Replace(PatternDocument pattern, EffectDocument effects) = 0;
    // Takes the display header from `header` as one edit: the name, romanized name, makers, tags and the BG's path and
    // offsets, which the play does not read. The notes, timing and effects stay as they are, and `header`'s notes and
    // timing are not read. Refused when another of its metadata (JudgeLevel, HP, Base BPM, the offset, files, mode)
    // differs from the document's, which only Replace changes, or when the BG leaves the BG folder.
    [[nodiscard]] virtual std::optional<EditError> ReplaceHeader(PatternDocument header) = 0;
    [[nodiscard]] virtual std::optional<EditError> ReplaceTiming(std::vector<TimingDirective> timing) = 0;
    [[nodiscard]] virtual std::optional<EditError> ReplaceEffects(EffectDocument effects) = 0;
    // Replaces the song's YMM values as one edit; its file stays the one Music() names. Refused without a YMM, with an
    // audio path that leaves the Music folder, or with text that would not read back the same (a line break).
    [[nodiscard]] virtual std::optional<EditError> ReplaceMusic(MusicDocument music) = 0;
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
    // The length from the measure on, carrying notes past a line it moves. replacedTiming: a row of Timing() the length
    // takes the place of, in the same edit.
    [[nodiscard]] virtual std::optional<EditError> SetMeasureLength(std::int64_t measure, Rational length,
                                                                    std::optional<std::size_t> replacedTiming = {}) = 0;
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
    // Each of the YMP, the YME and the YMM is written only when an edit changed what it holds (EDIT-01.30, FMT-01.19);
    // a YMP or YME that is not there any more is written too.
    [[nodiscard]] virtual std::optional<EditError> Save() = 0;
    // The chart version (ChartVersionOf) the YMP and YME will have once Save has written now; none when it would write
    // neither, when there is no save path, or when a file cannot be read or hashed. The records of the pattern follow it
    // (DATA-01.15).
    [[nodiscard]] virtual std::optional<std::string> SavedChartVersion() const = 0;
};
