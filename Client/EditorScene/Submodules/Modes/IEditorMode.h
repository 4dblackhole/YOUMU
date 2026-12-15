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
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Places the common view lends a mode for one build, in frame coordinates.
struct EditorModeAreas
{
    PhantomCore::Rect tools{0, editor_layout::BodyTop, editor_layout::SideWidth, editor_layout::ToolStripHeight};
    PhantomCore::Rect lane{DefaultPlaces().lane};
    // Where the lane's notes are: under their captions and over the waveform, which the common view draws over the
    // lane.
    PhantomCore::Rect laneNotes{DefaultPlaces().LaneNotes()};
    // Current-time x of the realtime lane (the judgement line).
    float judgeX{editor_layout::HeadWidth + editor_layout::JudgeOffset};
    PhantomCore::Rect score{editor_layout::ScorePlaces(editor_layout::BaseWidth).score};
    // The whole body (Metadata); the play screen's 1280x720 for Preview (DrawPreview).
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
    // Device pixels per local drawing unit, including the editor's layout scale.
    virtual float PixelScale() const noexcept { return 1; }
    virtual void Box(PhantomCore::Rect, PhantomCore::Color, float radius = 0) = 0;
    virtual void Text(PhantomCore::Rect, std::wstring, float size = 20,
                      PhantomCore::Color color = {.17F, .34F, .47F, 1}) = 0;
    virtual void Image(PhantomCore::Rect, const std::filesystem::path &, PhantomCore::Color) = 0;
    // The whole image, kept to its ratio and centred inside r (Presentation/BackgroundLayout.h), read at the file's
    // size. A canvas without image sizes stretches it over r.
    virtual void ContainedImage(PhantomCore::Rect r, const std::filesystem::path &image, PhantomCore::Color tint)
    {
        Image(r, image, tint);
    }
    // The same for a small preview: the file is read just large enough for r on screen.
    virtual void ContainedThumbnail(PhantomCore::Rect r, const std::filesystem::path &image, PhantomCore::Color tint)
    {
        ContainedImage(r, image, tint);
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

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor, in the interface so every implementation lends itself. It is checked after the implementation's
    // members are gone.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

// A tool's variants, which a right press on its button lists: the Compose tab shows them as an engine popup menu
// under anchor (frame coordinates) and hands the chosen one back (IEditorMode::ChooseToolVariant).
struct EditorToolMenu
{
    std::size_t group{};
    PhantomCore::Rect anchor{};
    std::vector<std::wstring> items;
    // The variant that is the current tool; none while a tool of another group is.
    std::optional<std::size_t> checked;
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
    virtual ~IEditorMode() = default;
    virtual std::string_view Id() const noexcept = 0;
    virtual std::unique_ptr<IEditorDocument> OpenDocument(
        const GameplayLaunchRequest &) const = 0;
    // New difficulty: an unsaved draft for the request's song, then Create writes its files and
    // returns the request that opens them, or why it wrote nothing. Modes without creation reject both.
    virtual std::unique_ptr<IEditorDocument> NewDocument(const GameplayLaunchRequest &) const
    {
        throw std::logic_error("This editor mode cannot create a difficulty.");
    }
    virtual std::variant<GameplayLaunchRequest, CreationFailure> CreateDocument(const IEditorDocument &,
                                                                                const GameplayLaunchRequest &) const
    {
        throw std::logic_error("This editor mode cannot create a difficulty.");
    }
    virtual void SelectTool(int) = 0;
    virtual void HandleToolKeys(IEditorContext &, const PhantomCore::InputState &)
    {
    }
    // The edits below return why the context or the mode refused them (IEditorContext), or nothing.
    [[nodiscard]] virtual std::optional<EditError> PlaceNote(IEditorContext &, MusicalPosition) = 0;
    // A block edit (paste, pattern replacement) turns document into pattern, with the same timing: where the first note
    // is that the mode would not let the user place there, or nothing. What the document already had is not counted.
    [[nodiscard]] virtual std::optional<MusicalPosition> FindRefusedNote(const IEditorDocument &document,
                                                                         const PatternDocument &pattern) const
    {
        static_cast<void>(document);
        static_cast<void>(pattern);
        return std::nullopt;
    }
    virtual bool HasPendingPlacement() const noexcept = 0;
    virtual bool CancelInteraction() noexcept = 0;
    // Ends only a long note being placed (opening a tool's variants); the note selection and drafts stay. True when
    // one was.
    virtual bool CancelPlacement() noexcept { return false; }
    // A tab or panel change cut a selection drag short.
    virtual void EndSelectionDrag() noexcept {}
    // The tool strip: the mode draws its buttons into Areas().tools and presses them through Regions.
    virtual void DrawTools(IEditorModeDrawing &, IEditorContext &, const TextCatalog &) = 0;
    // The realtime lane's or the score's content (EditorScoreState::View), in Areas().lane or Areas().score.
    virtual void DrawChart(IEditorModeDrawing &, const IEditorContext &, const TextCatalog &) = 0;
    // The play screen at the cursor with an automatic performance, in Areas().body (1280x720); it takes no press.
    virtual void DrawPreview(IEditorModeDrawing &, const IEditorContext &, const TextCatalog &) = 0;
    // The variants of the tool button under point (frame coordinates, as the last DrawTools placed them); none when
    // it has no variants. ChooseToolVariant makes item index of that menu the tool.
    [[nodiscard]] virtual std::optional<EditorToolMenu> ToolMenuAt(PhantomCore::Point point, const TextCatalog &catalog) const
    {
        static_cast<void>(point);
        static_cast<void>(catalog);
        return std::nullopt;
    }
    virtual void ChooseToolVariant(IEditorContext &state, std::size_t group, std::size_t index)
    {
        static_cast<void>(state);
        static_cast<void>(group);
        static_cast<void>(index);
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
    [[nodiscard]] virtual std::optional<EditError> EditScore(IEditorContext &, PhantomCore::Point, bool erase) = 0;
    [[nodiscard]] virtual std::optional<EditError> ScrollScore(IEditorContext &, int direction) = 0;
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
    [[nodiscard]] virtual std::optional<EditError> ActivateScore(IEditorContext &, PhantomCore::Point)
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
    // Alt+click on the score or lane: add the note there to the selection or take it out (Explorer-style).
    virtual void ToggleScoreNote(IEditorContext &, PhantomCore::Point)
    {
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
    virtual std::vector<EditorSoundChoice> SoundChoices(const TextCatalog &) const = 0;
    virtual std::wstring_view SoundEffectHelp(const TextCatalog &) const = 0;
};
