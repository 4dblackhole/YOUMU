#pragma once
#include "App/SkinSetSelection.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include "IEditorAudioSource.h"
#include "IEditorContext.h"
#include "IEditorModeForm.h"
#include "../EditorLayout.h"
#include "App/EditorLayoutSettings.h"
#include "../EditorPatternCreation.h"
#include "PhantomCore.h"
#include "Texts/TextCatalog.h"
#include <string_view>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

// An opened or new document (never null), or why the mode could not give one.
using EditorDocumentOpen = std::variant<std::unique_ptr<IEditorDocument>, std::string>;

// Places the common view lends a mode for one build, in frame coordinates.
struct EditorModeAreas
{
    PhantomCore::Rect tools{DefaultPlaces().tools};
    // Realtime's edit area, the centre over the divider: the mode lays out what it draws there (its direction, scale,
    // note size and current-time line) and turns presses there into positions.
    PhantomCore::Rect edit{DefaultPlaces().centre};
    PhantomCore::Rect score{editor_layout::ScorePlaces(editor_layout::BaseWidth).score};
    // The whole body (Metadata).
    PhantomCore::Rect body{0, editor_layout::BodyTop, editor_layout::BaseWidth, editor_layout::BodyHeight};
    // The chart's BG image for Preview and Metadata; none when it has none.
    std::optional<std::filesystem::path> background;
    // The YMM of the song folder being edited; none when it has none.
    std::optional<std::filesystem::path> musicMetadata;
    // The Inspector's inside while it edits the notes; none while it edits an effect row.
    std::optional<PhantomCore::Rect> inspector;

  private:
    [[nodiscard]] static constexpr editor_layout::ComposePlaces DefaultPlaces() noexcept
    {
        return editor_layout::RealtimePlaces(editor_layout::BaseWidth, DefaultEditorSplitHeight);
    }
};

// A note a block edit would bring that the mode refuses: where it is, and the key of the text table
// (Client/Texts/Languages) that says why, whose {} places take the measure and the beat.
struct RefusedBlockNote
{
    MusicalPosition position;
    std::string_view formatKey;
};

// Drawing supplied by the common view for one build. A mode owns its layout and hit testing; it never retains this
// per-build drawing target. A Region's callback outlives the call (a press runs after the build): it may capture the
// mode, the context (the workspace) and the TextCatalog, which all outlive the view; never a value local to the build.
class IEditorModeDrawing
{
  public:
    virtual ~IEditorModeDrawing() = default;
    virtual EditorModeAreas Areas() const noexcept { return {}; }
    // The skin selection the common view was lent (the game client's); a mode resolves its skin images with it.
    [[nodiscard]] virtual const SkinSetSelection &Skin() const noexcept = 0;
    // The workspace's memory of what effects were drawn (EditorDisplayValues): where a curve has no value, the view draws
    // its last good one. A drawing function reads effect values through it, as the context it is lent is const.
    [[nodiscard]] virtual EditorDisplayValues &DisplayValues() noexcept = 0;
    // Device pixels per local drawing unit, including the editor's layout scale.
    virtual float PixelScale() const noexcept { return 1; }
    virtual void Box(PhantomCore::Rect, PhantomCore::Color, float radius = 0) = 0;
    virtual void Text(PhantomCore::Rect, std::wstring, float size = 20,
                      PhantomCore::Color color = {.17F, .34F, .47F, 1}) = 0;
    virtual void Image(PhantomCore::Rect, const std::filesystem::path &, PhantomCore::Color) = 0;
    // A chart BG in the box r as the play screen shows it on its own (ChartBackgroundBounds: covering r, moved by
    // offset in r's units, x right and y up), cut to r. The file is read just large enough for r on screen. A canvas
    // without image sizes stretches it over r.
    virtual void CoveredThumbnail(PhantomCore::Rect r, const std::filesystem::path &image, PhantomCore::Point offset,
                                  PhantomCore::Color tint)
    {
        static_cast<void>(offset);
        Image(r, image, tint);
    }
    // A skin part made for a vertical lane, turned clockwise by quarterTurns quarters (ImagePacket::quarterTurns); r is
    // where it lies on screen after the turn. A canvas that cannot turn images draws it as Image does.
    virtual void TurnedImage(PhantomCore::Rect r, const std::filesystem::path &path, PhantomCore::Color tint,
                             std::uint8_t quarterTurns)
    {
        static_cast<void>(quarterTurns);
        Image(r, path, tint);
    }
    // A skin image's size in its own pixels (the Default Skin's where the skin's does not decode); none where neither
    // decodes or the canvas reads no images.
    [[nodiscard]] virtual std::optional<PhantomCore::Size> SkinImageSize(const std::filesystem::path &path)
    {
        static_cast<void>(path);
        return std::nullopt;
    }
    // A press area over artwork the mode drew itself; it runs when pressed.
    virtual void Region(PhantomCore::Rect r, std::function<void()> action) = 0;
    // A position the drawing needs has no exact value or lies off the clock (the chart's Try queries said why). The
    // drawing stops what it was drawing there; the build then ends on its failure screen with the first such reason,
    // as it does for a chart query that throws.
    virtual void FailBuild(EditorMessage reason) = 0;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor, in the interface so every implementation lends itself. It is checked after the implementation's
    // members are gone.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

// What the score's strip shows (Score view), in the score's content units: the view's top and height, the content's
// height, the middle of the cursor's row, one row's height (a wheel step on the strip), and whether the zoom can step
// either way.
struct EditorScoreScroll
{
    double offset{}, view{}, content{}, current{}, row{};
    bool zoomIn{}, zoomOut{};
};

struct EditorSoundChoice
{
    int keyType{};
    std::wstring label;
    std::wstring effectLabel;
};

class IEditorMode : public IEditorAudioSource
{
  public:
    static constexpr std::string_view NoDifficultyCreation = "This editor mode cannot create a difficulty.";
    virtual ~IEditorMode() = default;
    virtual std::string_view Id() const noexcept = 0;
    [[nodiscard]] virtual EditorDocumentOpen OpenDocument(const GameplayLaunchRequest &) const = 0;
    // New difficulty: an unsaved draft for the request's song, then Create writes its files and
    // returns the request that opens them, or why it wrote nothing. Modes without creation refuse both.
    [[nodiscard]] virtual EditorDocumentOpen NewDocument(const GameplayLaunchRequest &) const
    {
        return std::string(NoDifficultyCreation);
    }
    [[nodiscard]] virtual std::variant<GameplayLaunchRequest, CreationFailure> CreateDocument(
        const IEditorDocument &, const GameplayLaunchRequest &) const
    {
        return CreationFailure{Failure::InvalidMetadata, std::string(NoDifficultyCreation)};
    }
    virtual void SelectTool(int) = 0;
    virtual void HandleToolKeys(IEditorContext &, const PhantomCore::InputState &)
    {
    }
    // The edits below return why the context or the mode refused them (IEditorContext), or nothing.
    [[nodiscard]] virtual std::optional<EditorMessage> PlaceNote(IEditorContext &, MusicalPosition) = 0;
    // A block edit (paste, pattern replacement) turns document into pattern, with the same timing: the first note the
    // mode would not let the user place there, or nothing. What the document already had is not counted.
    [[nodiscard]] virtual std::optional<RefusedBlockNote> FindRefusedNote(const IEditorDocument &document,
                                                                          const PatternDocument &pattern) const
    {
        static_cast<void>(document);
        static_cast<void>(pattern);
        return std::nullopt;
    }
    virtual bool HasPendingPlacement() const noexcept = 0;
    virtual bool CancelInteraction() noexcept = 0;
    // A tab or panel change cut a selection drag short.
    virtual void EndSelectionDrag() noexcept {}
    // The Tools panel (Areas().tools): the mode draws its two button strips, the current tool's name and its variants
    // there (editor_layout's Tool sizes) and presses them through Regions. The common view owns the rows under them.
    virtual void DrawTools(IEditorModeDrawing &, IEditorContext &, const TextCatalog &) = 0;
    // The realtime edit area's or the score's content (EditorScoreState::View), in Areas().edit or Areas().score.
    virtual void DrawChart(IEditorModeDrawing &, const IEditorContext &, const TextCatalog &) = 0;
    // The times at the two ends of the edit area (areas.edit) in Realtime, which the ruler frames in gold; none when
    // the mode shows no span of time there.
    [[nodiscard]] virtual std::optional<std::pair<RhythmTime, RhythmTime>> ShownTimeRange(
        const IEditorContext &state, const EditorModeAreas &areas) const
    {
        static_cast<void>(state);
        static_cast<void>(areas);
        return std::nullopt;
    }
    // The Inspector while it edits the notes, inside Areas().inspector: the mode lists its controls on a form the
    // editor keeps (the selected note's values, or what the notes are). ShowNotePanel runs when the document, the
    // selection, the layout or the language changed: it declares the form again when its rows changed or the form no
    // longer holds them (form.Reset, form.Holds) and otherwise sets the values. DrawNotePanel draws the pictures over
    // those controls; it runs after each ShowNotePanel and takes no press.
    virtual void ShowNotePanel(IEditorModeForm &form, IEditorContext &state, const TextCatalog &catalog)
    {
        static_cast<void>(form);
        static_cast<void>(state);
        static_cast<void>(catalog);
    }
    virtual void DrawNotePanel(IEditorModeDrawing &drawing) { static_cast<void>(drawing); }
    [[nodiscard]] virtual std::optional<EditorMessage> EditScore(IEditorContext &, PhantomCore::Point, bool erase) = 0;
    [[nodiscard]] virtual std::optional<EditorMessage> ScrollScore(IEditorContext &, int direction) = 0;
    // The score's view, apart from the cursor (Score view): what the strip shows, none before the score was drawn;
    // the view's top at offset (EditorScoreScroll's units); a zoom step (+1 larger) keeping anchor (frame coordinates,
    // the score's middle when none) in place; the content moved with the pointer by delta (frame coordinates). Each
    // tells the context when the view moved (IEditorContext::ChartViewMoved).
    [[nodiscard]] virtual std::optional<EditorScoreScroll> ScoreScroll() const { return std::nullopt; }
    virtual void ScrollScoreView(IEditorContext &state, double offset)
    {
        static_cast<void>(state);
        static_cast<void>(offset);
    }
    virtual void ZoomScoreView(IEditorContext &state, int direction, std::optional<PhantomCore::Point> anchor)
    {
        static_cast<void>(state);
        static_cast<void>(direction);
        static_cast<void>(anchor);
    }
    virtual void PanScoreView(IEditorContext &state, PhantomCore::Point delta)
    {
        static_cast<void>(state);
        static_cast<void>(delta);
    }
    virtual bool BeginScoreSelection(IEditorContext &, PhantomCore::Point)
    {
        return false;
    }
    virtual bool UpdateScoreSelection(IEditorContext &, PhantomCore::Point, bool)
    {
        return false;
    }
    // The pointer over the editor this frame (frame coordinates), for what the chart shows following it: a long note's
    // body and end while it waits for its second press.
    virtual void TrackPointer(IEditorContext &state, PhantomCore::Point point)
    {
        static_cast<void>(state);
        static_cast<void>(point);
    }
    // Double-click on the score or lane, after the first click's EditScore: move the cursor to the note there.
    [[nodiscard]] virtual std::optional<EditorMessage> ActivateScore(IEditorContext &, PhantomCore::Point)
    {
        return std::nullopt;
    }
    // Find/Replace lanes: the persisted key the current tool places when it is a short note, and how a key is drawn.
    virtual std::optional<int> PatternKey() const noexcept
    {
        return std::nullopt;
    }
    virtual void DrawPatternNote(IEditorModeDrawing &, PhantomCore::Point, float, int)
    {
    }
    // Ctrl+click on the score or lane: add the note there to the selection or take it out (Explorer-style). False
    // while the current tool places notes: the press is then a placement.
    virtual bool ToggleScoreNote(IEditorContext &, PhantomCore::Point)
    {
        return false;
    }
    // Metadata: the mode draws what only reads (headings, files, previews) into each build and lists its controls on
    // a form the editor keeps. ShowMetadata runs when the document, the layout or the language changed:
    // it declares the form again when its rows changed or the form no longer holds its fields (form.Reset, form.Holds)
    // and otherwise sets the values.
    virtual void DrawMetadata(IEditorModeDrawing &, const IEditorContext &, const TextCatalog &) = 0;
    virtual void ShowMetadata(IEditorModeForm &form, IEditorContext &state, const TextCatalog &catalog)
    {
        static_cast<void>(form);
        static_cast<void>(state);
        static_cast<void>(catalog);
    }
    // A picture on Metadata the user drags (the chart's BG): Begin takes a left press at point (frame coordinates, areas
    // as DrawMetadata's), Move follows the pointer (true when what shows changed), End makes the drag one edit or
    // returns why it is refused, and Cancel drops it. Until then only what DrawMetadata and ShowMetadata show moves.
    [[nodiscard]] virtual bool BeginMetadataDrag(const IEditorContext &state, const EditorModeAreas &areas,
                                                 PhantomCore::Point point)
    {
        static_cast<void>(state);
        static_cast<void>(areas);
        static_cast<void>(point);
        return false;
    }
    [[nodiscard]] virtual bool MoveMetadataDrag(const EditorModeAreas &areas, PhantomCore::Point point)
    {
        static_cast<void>(areas);
        static_cast<void>(point);
        return false;
    }
    [[nodiscard]] virtual std::optional<EditorMessage> EndMetadataDrag(IEditorContext &state)
    {
        static_cast<void>(state);
        return std::nullopt;
    }
    virtual void CancelMetadataDrag() noexcept {}
    virtual std::vector<EditorSoundChoice> SoundChoices(const TextCatalog &) const = 0;
    virtual std::wstring_view SoundEffectHelp(const TextCatalog &) const = 0;
};
