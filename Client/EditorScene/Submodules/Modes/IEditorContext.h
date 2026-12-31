#pragma once
#include "PhantomCore.h"
#include "Editing/EditorDisplayValues.h"
#include "EditorScene/Submodules/ComposeAutomationTrack.h"
#include "Editing/IEditorDocument.h"
#include "EditorScene/Submodules/EditorMessage.h"
#include "Presentation/EditableList.h"
#include <algorithm>
#include <array>
#include <functional>
#include <iterator>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

// The Compose views, in view tab order: the realtime lane, the score rows, and Preview's play picture over the lane.
enum class ComposeView
{
    Realtime,
    Score,
    Preview
};
inline constexpr std::size_t ComposeViewCount = 3;

struct EditorScoreState
{
    // Beat division: grid steps to a whole note (16 = sixteenth notes), counted from each measure line (EditorTime.h).
    int division{16};
    // The Beat slider covers 1/4..1/32. A division outside it (typed, or stepped by Ctrl+wheel, 1..1024) stays as it
    // is; the slider then stands at its nearer end and the field shows the division.
    static constexpr int MinimumSliderDivision = 4, MaximumSliderDivision = 32;
    [[nodiscard]] static constexpr int SliderDivision(const int value) noexcept
    {
        return std::clamp(value, MinimumSliderDivision, MaximumSliderDivision);
    }
    [[nodiscard]] static constexpr bool OnSlider(const int value) noexcept { return SliderDivision(value) == value; }
    std::int64_t firstMeasure{};
    [[nodiscard]] constexpr ComposeView View() const noexcept { return view_; }
    constexpr void Show(ComposeView view) noexcept { view_ = view; }
    // Realtime and Preview show the time axis (the ruler, the lane and the effect rows); Score shows the score instead.
    [[nodiscard]] constexpr bool TimeAxisShown() const noexcept { return view_ != ComposeView::Score; }
    // Only Preview shows the play, and only there is it made again (EditorPreviewPlay::Watch).
    [[nodiscard]] constexpr bool PlayShown() const noexcept { return view_ == ComposeView::Preview; }
    // Preview turns the tools off: the chart takes no edit, tool keys and tool buttons do nothing.
    [[nodiscard]] constexpr bool ToolsOn() const noexcept { return view_ != ComposeView::Preview; }
    // Note spacing of the realtime lane; 1 is the game's spacing at Base BPM.
    static constexpr double MinimumRealtimeZoom = .25;
    static constexpr double MaximumRealtimeZoom = 4;
    static constexpr std::array<double, 9> SpacingLevels{.25, .35, .5, .7, 1, 1.4, 2, 2.8, 4};
    double realtimeZoom{.5};
    // The listed spacing one step past current in direction (+1 wider, −1 narrower); none past either end.
    [[nodiscard]] static std::optional<double> NextSpacing(const double current, const int direction) noexcept
    {
        constexpr double Tolerance = 1e-9;
        if (direction > 0)
        {
            const auto next = std::ranges::upper_bound(SpacingLevels, current + Tolerance);
            return next == SpacingLevels.end() ? std::nullopt : std::optional<double>{*next};
        }
        const auto next = std::ranges::lower_bound(SpacingLevels, current - Tolerance);
        return next == SpacingLevels.begin() ? std::nullopt : std::optional<double>{*std::prev(next)};
    }
    // Why a typed beat division cannot be used, or nothing when the score can show it.
    [[nodiscard]] static std::optional<EditorMessage> CheckDivision(std::int64_t value)
    {
        if (value < 1 || value > 1024)
            return EditorMessage::Keyed("Editor.errors.divisionRange");
        return std::nullopt;
    }

  private:
    // Compose opens on the Realtime view.
    ComposeView view_{ComposeView::Realtime};
};

// Which document, and which edit of it, a cache was built from. The workspace numbers the documents it holds
// (Create replaces the draft with the created file), so a later document never matches an earlier one's key,
// even where its allocation reuses the earlier address and its revision count starts over.
struct EditorDocumentKey
{
    std::uint64_t generation{};
    std::uint64_t revision{};
    bool operator==(const EditorDocumentKey &) const = default;
};

// A list a mode asks the editor to let the user edit in the list window. apply takes the edited rows, or returns why it
// refuses them (the window then stays open with the reason). It may capture the context, never a value local to the
// call that asked.
struct EditorListRequest
{
    EditableList list;
    std::function<std::optional<EditorMessage>(std::vector<EditableListRow>)> apply;
};

// Modes can inspect the score and submit edits, but cannot access the worker,
// launch request, other mode, or common view's internal rebuild flag.
// An edit the document or the context refuses (an overlapping note, a time out of range) returns its EditorMessage and
// changes nothing; the caller decides where it shows. Only real failures (I/O, exhausted note IDs) throw.
class IEditorContext
{
  public:
    virtual ~IEditorContext() = default;
    virtual const IEditorDocument &Document() const noexcept = 0;
    // What a display remembers of the effects it drew (a curve without a value shows its last good one); it follows the
    // document's Revision. Where a view draws, the canvas lends the same one (IEditorModeDrawing::DisplayValues).
    [[nodiscard]] virtual EditorDisplayValues &DisplayValues() noexcept = 0;
    [[nodiscard]] virtual EditorDocumentKey DocumentKey() const noexcept = 0;
    // The document's automation track of `type` and `target` (of every target when anyTarget), kept until the document
    // changes and built again when next asked for (ComposeAutomationTracks). Hold it only while the document is unchanged.
    [[nodiscard]] virtual const ComposeAutomationTrack &AutomationTrack(EffectCommandType type, std::string_view target,
                                                                        bool anyTarget) = 0;
    virtual const EditorScoreState &Score() const noexcept = 0;
    [[nodiscard]] virtual std::optional<EditorMessage> SetFirstMeasure(std::int64_t) = 0;
    virtual double TimeMilliseconds() const noexcept = 0;
    [[nodiscard]] virtual std::optional<EditorMessage> Seek(double milliseconds) = 0;
    // How many times Seek moved the cursor (the user's moves); playback moving it does not count.
    [[nodiscard]] virtual std::uint64_t Seeks() const noexcept = 0;
    // The mode's own view of the chart moved (the score's scroll or zoom): the chart draws again.
    virtual void ChartViewMoved() noexcept = 0;
    // From the chart's start or its first note to the end of the chart or the music (the timeline's ends).
    [[nodiscard]] virtual std::pair<double, double> TimelineRangeMilliseconds() const = 0;
    virtual void SelectTool(int) = 0;
    virtual void SelectTimingPosition(MusicalPosition) = 0;
    virtual void RequestRebuild() noexcept = 0;
    // Opens the list window with the request's rows at the end of this Update.
    virtual void EditList(EditorListRequest request) = 0;
    // Shows a refusal in the status line, as the view does with one returned to it; true when there was one.
    // For a mode's button actions, which return nothing to the view.
    virtual bool ReportRefusal(std::optional<EditorMessage> refused) = 0;
    [[nodiscard]] virtual std::optional<EditorMessage> Replace(PatternDocument, EffectDocument) = 0;
    // The display header (name, makers, tags, the BG) as one edit, without building the chart again
    // (IEditorDocument::ReplaceHeader). A form whose field only those values hold uses it.
    [[nodiscard]] virtual std::optional<EditorMessage> ReplaceHeader(PatternDocument) = 0;
    // The song's YMM values as one edit (IEditorDocument::ReplaceMusic), saved with the chart.
    [[nodiscard]] virtual std::optional<EditorMessage> ReplaceMusic(MusicDocument) = 0;
    [[nodiscard]] virtual std::optional<EditorMessage> AddNote(MusicalPosition, int keyType,
                                                               std::optional<MusicalPosition> end = {},
                                                               std::vector<std::string> extra = {},
                                                               std::span<const std::size_t> replaced = {}) = 0;
    [[nodiscard]] virtual std::optional<EditorMessage> UpdateNote(std::size_t, PatternNote,
                                                                  std::optional<MusicalPosition>) = 0;
    virtual void DeleteNote(std::size_t sourceOrder) = 0;
    virtual const std::set<std::size_t> &SelectedNoteIds() const noexcept = 0;
    virtual void SelectNotes(std::span<const std::size_t>) = 0;
    virtual void SelectNoteRange(MusicalPosition, MusicalPosition) = 0;
    virtual const std::optional<std::pair<MusicalPosition, MusicalPosition>> &
    NoteSelectionRange() const noexcept = 0;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor, in the interface so every implementation lends itself. It is checked after the implementation's
    // members are gone.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};
