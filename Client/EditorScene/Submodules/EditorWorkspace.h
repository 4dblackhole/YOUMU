#pragma once
#include "PhantomCore.h"

#include "EditorAction.h"
#include "EditorAnalysisController.h"
#include "App/MusicLoadMode.h"
#include "ComposeAutomationTracks.h"
#include "EditorForms.h"
#include "EditorMetronome.h"
#include "EditorPlayback.h"
#include "EditorRevisions.h"
#include "Modes/IEditorMode.h"
#include "Model/Submodules/NotationText.h"
#include <algorithm>
#include <filesystem>
#include <optional>
#include <utility>

// The chart's files on disk the screens show: its BG picture (with when it was written, so a picture replaced under
// the same name is read again) and the song's YMM. backgroundName is the chart's BG name they were looked up for.
struct EditorChartFiles
{
    std::filesystem::path backgroundName;
    std::optional<std::filesystem::path> background;
    std::optional<std::filesystem::file_time_type> backgroundWritten;
    std::optional<std::filesystem::path> musicMetadata;
};

class EditorWorkspace final : public IEditorContext
{
  public:
    struct AudioSelection
    {
        RhythmTime begin{}, end{};
    };
    // A document song select already opened for this request is used as is; without one Initialize opens it.
    // skin: the game client's selection (hit sounds and the metronome), which outlives every Scene.
    explicit EditorWorkspace(const SkinSetSelection &skin, GameplayLaunchRequest selected,
                             std::unique_ptr<IEditorMode> mode = {}, std::unique_ptr<IEditorDocument> opened = {})
        : skin_(skin), request_(std::move(selected)), editor_(std::move(opened)), mode_(std::move(mode))
    {
    }
    // Injected modes/documents use the same owner and editing boundary.
    EditorWorkspace(const SkinSetSelection &skin, std::unique_ptr<IEditorMode> mode,
                    std::unique_ptr<IEditorDocument> document)
        : skin_(skin), editor_(std::move(document)), mode_(std::move(mode))
    {
    }
    void Initialize();
    void UpdateAnalysis();
    // The game client's analysis worker; without it the Audio tab analyses nothing.
    void InitializeAnalysis(AudioAnalysisWorker &worker) noexcept { analysis_.UseWorker(worker); }
    void InitializePlayback(PhantomCore::AudioSystem &audio) noexcept
    {
        playback_.Initialize(audio);
        playback_.SetVolumes(request_.volumes.Music(), request_.volumes.Effects());
        playback_.SetMusicMode(MusicLoadMode(request_.musicLoading));
    }
    // Player volumes changed while editing (Alt+wheel).
    void SetVolumes(const AudioVolumes &volumes) noexcept { playback_.SetVolumes(volumes.Music(), volumes.Effects()); }
    [[nodiscard]] const AudioVolumes &StartVolumes() const noexcept { return request_.volumes; }
    void ShutdownPlayback() noexcept { playback_.Shutdown(); }
    void UpdatePlayback();
    [[nodiscard]] std::optional<EditorMessage> TogglePlayback();
    bool Playing() const noexcept
    {
        return playback_.Active();
    }
    [[nodiscard]] std::optional<EditorMessage> SetPlaybackRate(double rate);
    double PlaybackRate() const noexcept { return playback_.Rate(); }
    void SelectAudioRange(RhythmTime anchor, RhythmTime end)
    {
        audioSelection_ = AudioSelection{std::min(anchor, end), std::max(anchor, end)};
        Changed(EditorChange::Selection);
    }
    const std::optional<AudioSelection> &SelectedAudioRange() const noexcept { return audioSelection_; }
    void ToggleMetronome()
    {
        metronome_.SetEnabled(!metronome_.Enabled());
        Changed(EditorChange::Transport);
    }
    // The mode's marker error, which leaves the metronome as it was; nothing once the preview is ready.
    [[nodiscard]] std::optional<EditorMessage> PrepareAudioPreview();
    const EditorMetronome &Metronome() const noexcept
    {
        return metronome_;
    }
    // The edits and settings below return why they were refused (IEditorContext) and then change nothing; only
    // real failures (I/O, exhausted note IDs) throw. The view shows a refusal in the status line or an alert.
    [[nodiscard]] std::optional<EditorMessage> SetPatternOffset(double milliseconds);
    [[nodiscard]] std::optional<EditorMessage> SeekFirstNote();
    // The second X goes to the end of the music, which is unknown until audio analysis measured it.
    [[nodiscard]] std::optional<EditorMessage> SeekLastNote();
    [[nodiscard]] std::optional<EditorMessage> SetRealtimeZoom(double factor);
    void SelectTool(int value) override;
    bool ReportRefusal(std::optional<EditorMessage> refused) override;
    // Why Save stopped: a creation refused before it wrote anything (the view keeps a name or folder problem in
    // the status line), or a refusal of the document after it (an alert).
    using SaveRefusal = std::variant<CreationFailure, EditorMessage>;
    [[nodiscard]] std::optional<SaveRefusal> Save();
    // New difficulty: Metadata only until Create writes the files.
    bool Creating() const noexcept
    {
        return creating_;
    }
    // The song's YMM, looked for on disk now; empty without a song folder or a single YMM in it. The screens read
    // ChartFiles instead.
    [[nodiscard]] std::optional<std::filesystem::path> MusicMetadataPath() const;
    // The chart's files on disk (EditorChartFiles), kept between looks: they are looked for when first asked after the
    // editor opened, after it wrote its files (Save, Create), after Reload, and after the chart's BG name changed. A
    // frame that draws never looks on disk.
    [[nodiscard]] const EditorChartFiles &ChartFiles();
    // How many times ChartFiles looked on disk.
    [[nodiscard]] std::size_t ChartFileLooks() const noexcept { return chartFiles_.Made(); }
    // Reads the chart's files again (YMP, YME and the song's YMM) and looks for its BG and YMM again. The edits and
    // their Undo history go: the caller asks first when there are unsaved ones. A file that cannot be read leaves the
    // document as it was and returns why. A new difficulty has no files yet; only its BG and YMM are looked for.
    [[nodiscard]] std::optional<EditorMessage> Reload();
    // The song's name and artist as the top bar shows them: from the YMM being edited (so an edit shows at once) in
    // the notation the options chose, or the song select's text when the chart has no YMM.
    [[nodiscard]] std::wstring SongTitle() const;
    [[nodiscard]] std::wstring SongArtist() const;
    // The option's notation, which SongTitle and SongArtist follow.
    void SetNotation(TextNotation notation);
    const GameplayLaunchRequest &Request() const noexcept
    {
        return request_;
    }
    [[nodiscard]] std::optional<EditorMessage> PlaceNote(MusicalPosition position);
    [[nodiscard]] std::pair<double, double> TimelineRangeMilliseconds() const override;
    // Whether the song has a background sound to play and analyse: a Music file that is not known to be unreadable.
    [[nodiscard]] bool HasMusic() const;
    [[nodiscard]] RhythmTime ChartEnd() const;
    std::optional<EditorMessage> Seek(double milliseconds) override;
    [[nodiscard]] std::uint64_t Seeks() const noexcept override { return seeks_; }
    void ChartViewMoved() noexcept override { Changed(EditorChange::Score); }
    double TimeMilliseconds() const noexcept override
    {
        return timeMs_;
    }
    EditorDisplayValues &DisplayValues() noexcept override { return displayValues_; }
    const IEditorDocument &Document() const noexcept override
    {
        return *editor_;
    }
    EditorDocumentKey DocumentKey() const noexcept override
    {
        return {documentGeneration_, editor_->Revision()};
    }
    const ComposeAutomationTrack &AutomationTrack(const EffectCommandType type, const std::string_view target,
                                                  const bool anyTarget) override
    {
        return automationTracks_.Track(Document(), DocumentKey(), type, target, anyTarget);
    }
    IEditorMode &Mode() noexcept
    {
        return *mode_;
    }
    const IEditorMode &Mode() const noexcept
    {
        return *mode_;
    }
    EditorAnalysisController &Analysis() noexcept
    {
        return analysis_;
    }
    const EditorScoreState &Score() const noexcept override
    {
        return score_;
    }
    std::optional<EditorMessage> SetFirstMeasure(std::int64_t) override;
    [[nodiscard]] std::optional<EditorMessage> SetDivision(std::int64_t);
    void ShowView(ComposeView);
    // A YMP system break (---) makes the cursor's measure start a new score row; measure 1 always starts one. Why
    // the cursor's measure cannot be found (a measure line off the clock) instead.
    [[nodiscard]] std::variant<bool, EditError> HasSystemBreakAtCursor() const;
    [[nodiscard]] std::optional<EditorMessage> ToggleSystemBreak();
    // Every part changed (the mode's requests and what is not yet narrowed): the whole screen redraws.
    void RequestRebuild() noexcept override
    {
        revisions_.RaiseAll();
        rebuild_ = true;
    }
    void EditList(EditorListRequest request) override { listRequest_ = std::move(request); }
    // The list a mode asked to edit, once.
    [[nodiscard]] std::optional<EditorListRequest> TakeListRequest() noexcept
    {
        return std::exchange(listRequest_, std::nullopt);
    }
    // The screen builds again without a part changing (a view's own scroll); no number moves.
    void RequestRedraw() noexcept { rebuild_ = true; }
    // The numbers of each part of the state (EditorChange); the screen compares them with what it shows.
    [[nodiscard]] const EditorRevisions &Revisions() const noexcept { return revisions_; }
    bool NeedsRebuild() const noexcept
    {
        return rebuild_;
    }
    void FinishBuild() noexcept
    {
        rebuild_ = false;
    }
    EditorTab Tab() const noexcept
    {
        return tab_;
    }
    const EditorMessage &Status() const noexcept
    {
        return status_;
    }
    // How many times Save wrote the document: the screen says so when it grows.
    [[nodiscard]] std::uint64_t Saves() const noexcept { return saves_; }
    // The play records each save brings up to the saved chart version (DATA-01.15); without them a save leaves records
    // alone.
    void UseRecords(std::filesystem::path database) { recordDatabase_ = std::move(database); }
    // How many records saving now would delete (the previous version's, when the saved files are a third version); the
    // editor asks before such a save. 0 while creating, without records, and when the records cannot be read: the save
    // goes ahead and the next scan of the Songs folder applies the change.
    [[nodiscard]] std::size_t RecordsDeletedBySave() const;
    void SetStatus(EditorMessage value)
    {
        status_ = std::move(value);
        Changed(EditorChange::Status);
    }
    // A curve with no value where a view drew it was drawn at its last good value (EditorDisplayValues).
    // The view calls this after drawing: each distinct failure goes to the status line once, not on every build
    // that draws the same curve again.
    void ReportAutomationError();
    void SelectTab(EditorTab value);
    // What the Inspector edits, and with it Copy, Paste and Delete: an effect row's changes, or the notes (none, or
    // Notes). Opening an effect row also chooses it; closing goes back to the notes and keeps the row.
    const std::optional<EditorPanel> &Panel() const noexcept
    {
        return panel_;
    }
    void OpenPanel(EditorPanel panel);
    void ClosePanel();
    // Chooses the effect row whose graph and list show. An effect row the Inspector had passes to it; the notes keep
    // the Inspector, and Copy, Paste and Delete.
    void ChooseRow(EditorPanel row);
    // The effect rows' order from the top, the player's ([Editor] RowOrder in Option.ini; the scene reads it in and
    // saves what changes): the heads' order, and the strip draws a higher row over a lower one. Each change raises
    // Layout.
    [[nodiscard]] const EditorRowOrder &RowOrder() const noexcept { return rowOrder_; }
    void SetRowOrder(const EditorRowOrder &order);
    // The effect row at index from the top, and a row's index.
    [[nodiscard]] EditorPanel RowAt(std::size_t index) const noexcept;
    [[nodiscard]] std::size_t RowIndex(EditorPanel row) const noexcept;
    // Puts row at index from the top (clamped), the others keeping their order; false when nothing moved.
    bool MoveRow(EditorPanel row, std::size_t index);
    // The effect row the Inspector edits: the open one while a change of its list is selected; none while it edits
    // the notes.
    [[nodiscard]] std::optional<EditorPanel> InspectedRow() const noexcept
    {
        const bool row = panel_.has_value() && *panel_ != EditorPanel::Notes;
        return row && ListAnchor().has_value() ? panel_ : std::nullopt;
    }
    // The effect row whose graph and list Compose shows; never Notes.
    [[nodiscard]] EditorPanel Row() const noexcept { return row_; }
    EditorFocus Focus() const noexcept
    {
        return panel_ ? FocusOf(*panel_) : EditorFocus::Notes;
    }
    void SelectTimingPosition(MusicalPosition) override;
    std::optional<EditorMessage> Replace(PatternDocument, EffectDocument) override;
    std::optional<EditorMessage> ReplaceMusic(MusicDocument) override;
    std::optional<EditorMessage> ReplaceHeader(PatternDocument) override;
    std::optional<EditorMessage> AddNote(MusicalPosition, int keyType, std::optional<MusicalPosition> end = {},
                                         std::vector<std::string> extra = {},
                                         std::span<const std::size_t> replaced = {}) override;
    std::optional<EditorMessage> UpdateNote(std::size_t, PatternNote, std::optional<MusicalPosition>) override;
    void DeleteNote(std::size_t sourceOrder) override;
    const std::set<std::size_t> &SelectedNoteIds() const noexcept override
    {
        return selectedNotes_;
    }
    void SelectNotes(std::span<const std::size_t>) override;
    void SelectNoteRange(MusicalPosition, MusicalPosition) override;
    const std::optional<std::pair<MusicalPosition, MusicalPosition>> &
    NoteSelectionRange() const noexcept override
    {
        return noteSelectionRange_;
    }
    [[nodiscard]] std::optional<EditorMessage> SelectListRow(std::size_t row, bool toggle, bool range);
    bool IsListRowSelected(std::size_t) const noexcept;
    // Why the selection could not be copied (the last copy stays then, as when nothing is selected).
    [[nodiscard]] std::optional<EditorMessage> CopySelection();
    // A note the mode refuses in a block edit (IEditorMode::FindRefusedNote); the view words it.
    using RefusedNote = RefusedBlockNote;
    using BlockRefusal = std::variant<EditorMessage, RefusedNote>;
    // The copied block is all-or-nothing: a refusal leaves the document as it was.
    [[nodiscard]] std::optional<BlockRefusal> PasteSelection(bool includeBlanks);
    // Replaces the notes by an edited block's result as one edit, unless the mode refuses a note of it.
    [[nodiscard]] std::optional<BlockRefusal> ReplaceNotes(PatternDocument pattern);
    // The Beat divider tick nearest the cursor: the paste destination and the panels' "current position". Why it has
    // none (a measure line off the clock) instead.
    [[nodiscard]] std::variant<MusicalPosition, EditError> CursorGridPosition() const;
    [[nodiscard]] std::optional<EditorMessage> DeleteSelection();
    void Undo();
    void Redo();
    // replacedRow: a timing row this takes the place of (an Apply); one edit.
    [[nodiscard]] std::optional<EditorMessage> SetMeasureLength(std::int64_t measure, Rational length,
                                                                std::optional<std::size_t> replacedRow = {});
    [[nodiscard]] std::optional<EditorMessage> RemoveTiming(std::size_t);
    // The directive written at its position over the one of its type there, and over timing row `replacedRow`
    // when given (an Apply); one edit.
    [[nodiscard]] std::optional<EditorMessage> WriteTiming(const TimingDirective &directive,
                                                           std::optional<std::size_t> replacedRow = {});
    // The form's BPM change at its position, whatever kind the form shows.
    [[nodiscard]] std::optional<EditorMessage> ApplyBpm();
    // The form's measure length from its measure on, with the document's carry rules, in place of timing row
    // `replacedRow` when given; one edit.
    [[nodiscard]] std::optional<EditorMessage> ApplyMeasureLength(std::optional<std::size_t> replacedRow = {});
    // Add writes the form at its position; Apply replaces the selected anchor row with it. The form's kind
    // (EditorTimingKindRules) decides how.
    [[nodiscard]] std::optional<EditorMessage> AddTiming();
    [[nodiscard]] std::optional<EditorMessage> ApplyTimingRow();
    [[nodiscard]] std::optional<EditorMessage> RemoveEffect(std::size_t);
    [[nodiscard]] std::optional<EditorMessage> ApplyEffect();
    [[nodiscard]] std::optional<EditorMessage> ApplyEffectRow();
    // The row that Shift+click extends from: the one the form below the list edits.
    [[nodiscard]] std::optional<std::size_t> ListAnchor() const noexcept;
    // Seconds the Audio tab shows across its width; zooming doubles or halves them within 0.25..120 s.
    [[nodiscard]] double AudioWindow() const noexcept { return audioWindow_; }
    void ZoomAudioOut() noexcept
    {
        audioWindow_ = std::min(120.0, audioWindow_ * 2);
        Changed(EditorChange::Transport);
    }
    void ZoomAudioIn() noexcept
    {
        audioWindow_ = std::max(.25, audioWindow_ / 2);
        Changed(EditorChange::Transport);
    }
    // The first shown row of the chosen effect row's list; the wheel moves it up to last, another row or tab starts at
    // the top.
    [[nodiscard]] std::size_t ListOffset() const noexcept { return listOffset_; }
    // Scrolls the open list just enough that its index-th row (in its own order) is among the visible ones.
    void ShowListRow(std::size_t index, std::size_t visible) noexcept
    {
        const std::size_t offset =
            index < listOffset_ ? index : std::max(listOffset_, index + 1 - std::min(index + 1, visible));
        if (offset != listOffset_)
        {
            listOffset_ = offset;
            Changed(EditorChange::Lists);
        }
    }
    void ScrollList(int direction, std::size_t last) noexcept
    {
        const auto next = static_cast<std::int64_t>(std::min(listOffset_, last)) + direction;
        listOffset_ = std::min(static_cast<std::size_t>(std::max<std::int64_t>(0, next)), last);
        Changed(EditorChange::Lists);
    }
    // The Timing and effect panels' drafts. They are the workspace's so that a field's commit, which runs after
    // the build that declared it, can write them (EditorAction.h); Add and Apply read them.
    [[nodiscard]] const EditorTimingForm &TimingForm() const noexcept { return timingForm_; }
    [[nodiscard]] const EditorEffectForm &EffectForm() const noexcept { return effectForm_; }
    // edit(form) changes a draft; the Inspector shows it again.
    template <class Edit> void EditTimingForm(const Edit &edit)
    {
        edit(timingForm_);
        Changed(EditorChange::Forms);
    }
    template <class Edit> void EditEffectForm(const Edit &edit)
    {
        edit(effectForm_);
        Changed(EditorChange::Forms);
    }

  private:
    // One part changed: its number moves, and the screen (which still redraws as one) rebuilds.
    void Changed(const EditorChange change) noexcept
    {
        revisions_.Raise(change);
        rebuild_ = true;
    }
    EditorRevisions revisions_;
    EditorTimingForm timingForm_;
    EditorEffectForm effectForm_;
    double audioWindow_{8.0};
    std::size_t listOffset_{};
    template <class Event> struct ClipboardEvent
    {
        Event value;
        Rational offset;
        std::optional<Rational> endOffset;
    };
    struct ClipboardNote
    {
        PatternNote head;
        std::optional<PatternNote> tail;
        Rational headOffset, tailOffset;
    };
    // What Copy took from one list (EditorFocus order), each item offset from the start of the copied span.
    struct NoteClip
    {
        std::vector<ClipboardNote> notes;
        [[nodiscard]] bool Empty() const noexcept { return notes.empty(); }
    };
    struct TimingClip
    {
        std::vector<ClipboardEvent<TimingDirective>> timing;
        [[nodiscard]] bool Empty() const noexcept { return timing.empty(); }
    };
    struct EffectClip
    {
        std::vector<ClipboardEvent<EffectCommand>> commands;
        std::vector<ClipboardEvent<HitSoundChange>> sounds;
        [[nodiscard]] bool Empty() const noexcept { return commands.empty() && sounds.empty(); }
    };
    struct Clipboard
    {
        Rational length;
        std::variant<NoteClip, TimingClip, EffectClip> items;
    };
    // The rows selected in a timing or effect list and the row Shift+click extends from.
    struct ListSelection
    {
        std::set<std::size_t> rows;
        std::optional<std::size_t> anchor;
    };
    // Copy, Paste, Delete and row selection of one document list (EditorFocus), chosen by the open panel.
    // The kinds are stateless (EditorClipboard.cpp): the workspace keeps the selections and the clipboard.
    class ListKind
    {
      public:
        virtual ~ListKind() = default;
        // The selection as a clip; nothing (monostate) when nothing is selected, or why it cannot be copied.
        using Copied = std::variant<std::monostate, Clipboard, EditorMessage>;
        [[nodiscard]] virtual Copied Copy(const EditorWorkspace &) const = 0;
        [[nodiscard]] virtual bool Holds(const Clipboard &) const noexcept = 0;
        // Writes a clip this kind holds at `anchor` as one edit (all or nothing).
        [[nodiscard]] virtual std::optional<BlockRefusal> Paste(EditorWorkspace &, const Clipboard &,
                                                                MusicalPosition anchor, bool includeBlanks) const = 0;
        [[nodiscard]] virtual bool HasSelection(const EditorWorkspace &) const noexcept = 0;
        // Removes the selected items as one edit of this list's part of the document (all or nothing).
        [[nodiscard]] virtual std::optional<EditorMessage> Erase(EditorWorkspace &) const = 0;
        // The workspace's row selection of this list and its row count; the note list has none (notes are
        // selected on the score).
        [[nodiscard]] virtual ListSelection EditorWorkspace::*Rows() const noexcept { return nullptr; }
        [[nodiscard]] virtual std::size_t RowCount(const IEditorDocument &) const noexcept { return 0; }
    };
    class NoteList;
    class TimingList;
    class EffectList;
    static const NoteList noteList_;
    static const TimingList timingList_;
    static const EffectList effectList_;
    [[nodiscard]] const ListKind &CurrentList() const noexcept;
    void ClearEditSelection();
    [[nodiscard]] std::optional<EditorMessage> ReplaceTiming(std::vector<TimingDirective>);
    // Refuses a tempo that would put the cursor or the music's end past the last measure (EditorTimeBeyondMeasures).
    [[nodiscard]] std::optional<EditorMessage> CheckReach(double baseBpm, double offsetMilliseconds,
                                                          std::vector<TimingDirective> timing) const;
    [[nodiscard]] std::optional<EditorMessage> CheckReach(std::vector<TimingDirective> timing) const
    {
        return CheckReach(Document().Timeline().BaseBpm(), Document().Header().PatternOffsetMilliseconds(),
                          std::move(timing));
    }
    // Where the music ends; none without music or while its length is not known.
    [[nodiscard]] std::optional<double> MusicEndMilliseconds() const;
    // A row of the open list's effect row and time (a timing directive, a command or a hit sound change); none for a
    // row the list does not hold.
    [[nodiscard]] std::optional<std::pair<EditorPanel, RhythmTime>> ListRowPlace(std::size_t row) const;
    [[nodiscard]] std::optional<EditorMessage> ReplaceEffects(EffectDocument);
    // The effect form's result: its refusal, or the effects it drafted.
    [[nodiscard]] std::optional<EditorMessage> WriteDraftedEffects(std::variant<EffectDocument, EditorMessage> drafted);
    std::set<std::size_t> selectedNotes_;
    std::optional<std::pair<MusicalPosition, MusicalPosition>>
        noteSelectionRange_;
    ListSelection timingRows_, effectRows_;
    std::optional<Clipboard> clipboard_;
    void DocumentChanged();
    // Holds a document opened from the files (Create's, Reload's): every cache keyed by the document starts again (a
    // new generation), the display memory of the old one goes, its audio and its files are looked at again.
    void HoldDocument(std::unique_ptr<IEditorDocument> document);
    // The chart's BG and the song's YMM as they are on disk now.
    [[nodiscard]] EditorChartFiles LookForChartFiles() const;
    EditorTab tab_{EditorTab::Compose};
    std::optional<EditorPanel> panel_;
    EditorPanel row_{EditorPanel::Timing};
    EditorRowOrder rowOrder_;
    bool rebuild_{true};
    EditorMessage status_;
    // The last failure ReportAutomationError showed; the same text is not shown again.
    std::string reportedAutomationError_;
    // What the views drew of the effects (see IEditorContext::DisplayValues); it follows the document's Revision.
    EditorDisplayValues displayValues_;
    // The automation tracks the views read (see IEditorContext::AutomationTrack); they follow DocumentKey.
    ComposeAutomationTracks automationTracks_;
    // The playback's music warning the status line last took; the same one is not shown again.
    std::optional<EditorMessage> shownMusicWarning_;
    std::uint64_t saves_{};
    std::optional<std::filesystem::path> recordDatabase_;
    std::optional<EditorListRequest> listRequest_;
    // The game client's; it outlives the workspace (see the constructor).
    PhantomCore::Borrowed<const SkinSetSelection> skin_;
    GameplayLaunchRequest request_;
    std::unique_ptr<IEditorDocument> editor_;
    // Counts the documents editor_ has held (EditorDocumentKey); Create's replacement starts the next one.
    std::uint64_t documentGeneration_{1};
    std::unique_ptr<IEditorMode> mode_;
    EditorAnalysisController analysis_;
    EditorPlayback playback_;
    std::optional<AudioSelection> audioSelection_;
    EditorMetronome metronome_;
    EditorScoreState score_;
    double timeMs_{};
    std::uint64_t seeks_{};
    RhythmTime lastPlaybackPresentation_{};
    bool nextZToZero_{};
    bool nextXToMusicEnd_{};
    std::uint64_t audioSourceRevision_{};
    TextNotation notation_{TextNotation::First};
    bool creating_{};
    // The chart's files as last looked for (see ChartFiles); stale until the first look.
    PhantomCore::LazyValue<EditorChartFiles> chartFiles_;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

// The pattern offset's controls on the Audio tab: a step of milliseconds from the offset
// now, and the typed offset.
[[nodiscard]] EditorAction PatternOffsetStep(double milliseconds);
[[nodiscard]] EditorFieldCommit PatternOffsetCommit();
