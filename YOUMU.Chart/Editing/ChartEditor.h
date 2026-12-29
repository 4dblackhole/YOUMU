#pragma once

#include "Editing/IEditorDocument.h"
#include "Automation/ScrollAutomation.h"
#include "Utility/IntervalIndex.h"

#include <algorithm>
#include <list>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <variant>

// Editable source beats are exact rationals. Recompile the prefix sums and
// note timestamps only after an edit, never during drawing or hit testing.
class ChartEditor final : public IEditorDocument
{
  public:
    // The editor of a document, or the first rule the document breaks. A file the user wrote or an edit may break
    // one, so this is a value. The documents are what their files hold, so a save leaves a file alone until an edit
    // changes what it would hold.
    [[nodiscard]] static std::variant<ChartEditor, EditError> TryCreate(PatternDocument pattern,
                                                                        EffectDocument effects = {},
                                                                        RhythmDuration runtimeOffset = {});
    ChartEditor(const ChartEditor &);
    ChartEditor &operator=(const ChartEditor &);
    ChartEditor(ChartEditor &&) noexcept = default;
    ChartEditor &operator=(ChartEditor &&) noexcept = default;
    [[nodiscard]] const PatternDocument &Pattern() const override;
    const std::filesystem::path &SourcePath() const override { return pattern_.sourcePath; }
    [[nodiscard]] const EffectDocument &Effects() const override;
    [[nodiscard]] const std::optional<MusicDocument> &Music() const override { return music_; }
    // Gives the editor the song's YMM as read from its file (not an edit: nothing to undo or save).
    void OpenMusic(MusicDocument music);
    [[nodiscard]] const MusicalTimeline &Timeline() const noexcept override
    {
        return timeline_;
    }
    // pattern_ keeps everything but the notes and timing, which live in the trees.
    [[nodiscard]] EditorChartHeader Header() const override { return EditorChartHeader(pattern_); }
    [[nodiscard]] std::size_t HeadCount() const override { return noteTree_.size() - tailCount_; }
    [[nodiscard]] const EditorNotePatch *LastNotePatch() const noexcept override
    {
        return lastNotePatch_ ? &*lastNotePatch_ : nullptr;
    }
    [[nodiscard]] const std::vector<CompiledPatternNote> &Notes() const override;
    void VisitNotes(const std::function<void(const CompiledPatternNote &)> &visit) const override;
    const std::vector<TimingDirective> &Timing() const override;
    void NotesInMeasures(std::int64_t begin, std::int64_t end,
                         std::vector<const CompiledPatternNote *> &notes) const override;
    void NotesInTimeRange(RhythmTime begin, RhythmTime end, std::vector<const CompiledPatternNote *> &notes) const override;
    std::optional<std::pair<RhythmTime, RhythmTime>> NoteTimeRange() const override;
    std::uint64_t AudioSourceRevision() const noexcept override { return audioSourceRevision_; }
    [[nodiscard]] const EffectCommand *ActiveEffect(EffectCommandType, MusicalPosition) const override;
    double MinimumScrollMultiplier() const override
    {
        const auto minimum = noteSpeedIndex_.empty()
                                 ? minimumScrollMultiplier_
                                 : std::min(minimumScrollMultiplier_, noteSpeedIndex_.begin()->first);
        return minimum * scroll_.MinimumMultiplier();
    }
    long double ScrollDistance(RhythmTime target, RhythmTime current) const override
    { return scroll_.Distance(target, current); }
    [[nodiscard]] bool Dirty() const noexcept override
    {
        return dirty_;
    }
    [[nodiscard]] std::uint64_t Revision() const noexcept override
    {
        return revision_;
    }
    [[nodiscard]] std::optional<EditError> Replace(PatternDocument pattern, EffectDocument effects) override;
    [[nodiscard]] std::optional<EditError> ReplaceHeader(PatternDocument header) override;
    [[nodiscard]] std::optional<EditError> ReplaceTiming(std::vector<TimingDirective> timing) override;
    [[nodiscard]] std::optional<EditError> ReplaceEffects(EffectDocument effects) override;
    [[nodiscard]] std::optional<EditError> ReplaceMusic(MusicDocument music) override;
    [[nodiscard]] std::optional<EditError> AddNote(MusicalPosition position, int keyType,
                                                   std::optional<MusicalPosition> end = {},
                                                   std::vector<std::string> extra = {},
                                                   std::span<const std::size_t> replaced = {}) override;
    std::optional<EditorNoteSelection> FindNote(std::size_t sourceOrder) const override;
    [[nodiscard]] std::optional<EditError> UpdateNote(std::size_t sourceOrder, PatternNote head,
                                                      std::optional<MusicalPosition> end) override;
    void DeleteNote(std::size_t sourceOrder) override;
    [[nodiscard]] std::optional<EditError> SetMeasureLength(std::int64_t measure, Rational length,
                                                            std::optional<std::size_t> replacedTiming = {}) override;
    [[nodiscard]] std::optional<EditError> Save() override;
    [[nodiscard]] std::optional<std::string> SavedChartVersion() const override;
    bool CanUndo() const noexcept override
    {
        return !undo_.empty();
    }
    bool CanRedo() const noexcept override
    {
        return !redo_.empty();
    }
    void Undo() override;
    void Redo() override;
    [[nodiscard]] static std::string WritePattern(const PatternDocument &pattern);
    [[nodiscard]] static std::string WriteEffects(const EffectDocument &effects);
    // The YMM text: Version, File, then each block of notations with its romanized line right below the first one
    // (FMT-01.7), then Tags. An artist's key carries its role, or its number when it has none.
    [[nodiscard]] static std::string WriteMusic(const MusicDocument &music);

  private:
    // A chart file and the text the document has for it. A YME the YMP does not name yet has no path.
    struct ChartFile
    {
        std::filesystem::path path;
        std::string text;
        bool operator==(const ChartFile &) const = default;
    };
    struct ChartFiles
    {
        ChartFile pattern, effects;
    };
    [[nodiscard]] ChartFiles FilesOf(const PatternDocument &pattern) const;
    // What Save does with the two files: it writes only one whose text or place is not the saved one or that is not there
    // any more. A YMP that names no YME gets one the first time either is written, under a name no file has yet, and
    // then both are written. A folder that cannot be checked is the error.
    struct SavePlan
    {
        PatternDocument pattern;
        ChartFiles files;
        bool writesPattern{}, writesEffects{};
    };
    [[nodiscard]] std::variant<SavePlan, EditError> PlanSave() const;
    [[nodiscard]] static std::variant<bool, EditError> Writes(const ChartFile &file, const ChartFile &saved);
    // TryCreate without taking the documents as the files': an edit's or a recorded state's.
    [[nodiscard]] static std::variant<ChartEditor, EditError> Build(PatternDocument pattern, EffectDocument effects,
                                                                    RhythmDuration runtimeOffset);
    // The document is what its files hold now.
    void MarkSaved() noexcept;
    // Members are initialized but the documents are not yet checked; Finish checks them and builds the trees.
    struct Unchecked
    {
    };
    ChartEditor(Unchecked, PatternDocument pattern, EffectDocument effects, RhythmDuration runtimeOffset,
                MusicalTimeline timeline);
    [[nodiscard]] std::optional<EditError> Finish();
    struct HistoryState
    {
        std::vector<PatternNote> notes;          // Only changed source events, never a full note snapshot.
        std::optional<PatternDocument> metadata; // Contains no notes/timing.
        std::optional<std::vector<TimingDirective>> timing;
        std::optional<EffectDocument> effects;
        std::optional<MusicDocument> music; // A song edit holds this alone.
        // A header edit (ReplaceHeader) holds this alone; only its display header is read back.
        std::optional<PatternDocument> header;
    };
    struct HistoryEdit
    {
        HistoryState before, after;
        std::uint64_t beforeId{}, afterId{};
    };
    using HistoryList = std::list<HistoryEdit>;
    using SavedHistoryPaths = std::vector<std::pair<std::filesystem::path *, std::filesystem::path>>;
    HistoryList PrepareHistory(HistoryState before, HistoryState after) const;
    HistoryList ReplacementHistory(const ChartEditor &) const;
    SavedHistoryPaths PrepareSavedHistoryPaths(const std::filesystem::path &);
    void CommitHistory(HistoryList &) noexcept;
    void TransferHistory(ChartEditor &) noexcept;
    void RestoreHistory(const HistoryState &, const HistoryState &, std::uint64_t);
    void RestoreNotes(const HistoryState &, const HistoryState &);
    // An edit's effects as the document keeps them (interpolations resolved, the YME path filled in), or the first
    // rule they break with the notes and timing as they are.
    [[nodiscard]] std::optional<EditError> CheckEffects(EffectDocument &) const;
    // Publishes checked effects in place of the current ones: the notes keep their trees and only their speeds
    // change. Why the effects' automation cannot be built instead; nothing changes then.
    [[nodiscard]] std::optional<EditError> SwapEffects(EffectDocument);
    void RestoreMusic(MusicDocument);
    void ApplyNotePatch(std::span<const std::size_t>, std::span<const CompiledPatternNote>);
    void ReplaceData(PatternDocument, EffectDocument);
    // Whether `header` differs from the document in its display header alone (ReplaceHeader).
    [[nodiscard]] bool ChangesHeaderAlone(const PatternDocument &header) const;
    HistoryList HeaderHistory(const PatternDocument &) const;
    // Takes the display header from the document; the trees, the timeline and the effects stay.
    void RestoreHeader(const PatternDocument &);
    void PublishReplacement(ChartEditor &&);
    HistoryList undo_, redo_;
    std::uint64_t historyState_{}, savedHistoryState_{}, nextHistoryState_{1};
    // begins: each effect command's compiled position (CompileEffects' begins).
    [[nodiscard]] std::optional<EditError> InitializeEventTrees(std::span<const RhythmTime> begins);
    [[nodiscard]] std::variant<CompiledPatternNote, EditError> CompileNote(PatternNote) const;
    void InvalidateNoteSnapshots() noexcept;
    void EraseNote(std::size_t) noexcept;
    // The replaced IDs with their long-note partners, or why one no longer names a note.
    [[nodiscard]] std::variant<std::vector<std::size_t>, EditError> ReplacedNoteIds(std::span<const std::size_t>) const;
    std::map<std::size_t, std::size_t> BuildLongPartners(
        std::span<const std::size_t> excluded = {}, std::span<const CompiledPatternNote> replacements = {}) const;
    // Adds the partners of the notes found so far, then sorts them in (timing, source ID) order without repeats.
    void IncludeLongNotePartners(std::vector<const CompiledPatternNote *> &notes) const;
    void EnsureLongIntervalIndices() const;
    using NoteKey = std::pair<MusicalPosition, std::size_t>;
    using TimeKey = std::pair<RhythmTime, std::size_t>;
    // Trees own all editable events. DTO vectors below are lazy, read-only projections.
    std::map<NoteKey, CompiledPatternNote> noteTree_;
    std::map<std::size_t, NoteKey> noteKeys_;
    // Time order of the notes. It borrows the notes owned by noteTree_: map nodes keep their addresses through
    // insert, erase, merge, swap and move, and the copy constructor rebuilds it.
    std::map<TimeKey, const CompiledPatternNote *> timeIndex_;
    // Actual compiled speeds, keyed by stable ID for transactional insertion/removal.
    std::set<std::pair<double, std::size_t>> noteSpeedIndex_;
    std::map<std::size_t, std::size_t> longPartners_;
    std::map<NoteKey, std::size_t> longEndpoints_;
    std::size_t tailCount_{};
    // Empty until a note edit, and in a copy or a replacement of the whole document.
    std::optional<EditorNotePatch> lastNotePatch_;
    // Lazy long-note range indices: the const range queries rebuild them once per edit (EnsureLongIntervalIndices).
    // style-allow(mutable): lazy, filled by the const range queries (EnsureLongIntervalIndices).
    mutable IntervalIndex<RhythmTime, std::size_t> longTimeIntervals_;
    // style-allow(mutable): lazy, filled by the const range queries (EnsureLongIntervalIndices).
    mutable IntervalIndex<std::int64_t, std::size_t> longMeasureIntervals_;
    // style-allow(mutable): lazy, the revision the indices above were made at.
    mutable std::uint64_t longIntervalRevision_{};
    std::multimap<MusicalPosition, TimingDirective> timingTree_;
    std::multimap<MusicalPosition, EffectCommand> effectTree_;
    std::multimap<MusicalPosition, HitSoundChange> soundChangeTree_;
    // Compiled-time lookup is independent of the owning musical-position tree. It borrows commands owned by
    // effectTree_: map nodes keep their addresses through swap and move, and the copy constructor rebuilds it.
    std::map<std::pair<EffectCommandType, RhythmTime>, const EffectCommand *> effectIndex_;
    // Lazy read-only projections of the trees (Pattern(), Effects(), Notes(), Timing()): rebuilt once after an edit
    // when read, never while drawing or hit testing.
    // style-allow(mutable): lazy, made by the const readers (Pattern, Timing) after a change.
    mutable PatternDocument pattern_;
    // style-allow(mutable): lazy, made by the const reader Effects after a change.
    mutable EffectDocument effects_;
    RhythmDuration runtimeOffset_{}; // Session option; never serialized as chart data.
    MusicalTimeline timeline_;
    ScrollAutomation scroll_;
    // style-allow(mutable): lazy, made by the const reader Notes after a change.
    mutable std::vector<CompiledPatternNote> notes_;
    // style-allow(mutable): lazy, the dirty flags of the views above.
    mutable bool patternNotesDirty_{true}, timingDirty_{true}, effectsDirty_{true}, notesDirty_{true};
    std::size_t nextNoteId_{};
    std::uint64_t audioSourceRevision_{1};
    double minimumScrollMultiplier_{1};
    // The song's YMM as edited, and as its file holds it (Save writes the YMM only while they differ).
    std::optional<MusicDocument> music_, savedMusic_;
    // The YMP and YME as opened or last saved (PlanSave).
    ChartFiles savedFiles_;
    bool dirty_{};
    std::uint64_t revision_{1};
};
