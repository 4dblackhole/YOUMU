#pragma once
#include "../IEditorMode.h"
#include "TaikoEditorNotePanel.h"
#include "TaikoPlayableNotes.h"
#include "TaikoRealtimeView.h"
#include "TaikoScoreView.h"
#include "Presentation/PositionDrag.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include <utility>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

class TaikoEditorMode final : public IEditorMode
{
  public:
    TaikoEditorMode() = default;
    // views_ points into this mode's own members.
    TaikoEditorMode(const TaikoEditorMode &) = delete;
    TaikoEditorMode &operator=(const TaikoEditorMode &) = delete;
    std::string_view Id() const noexcept override
    {
        return "Taiko";
    }
    EditorDocumentOpen OpenDocument(const GameplayLaunchRequest &) const override;
    EditorDocumentOpen NewDocument(const GameplayLaunchRequest &) const override;
    std::variant<GameplayLaunchRequest, CreationFailure> CreateDocument(const IEditorDocument &,
                                                                        const GameplayLaunchRequest &) const override;
    void SelectTool(int) override;
    void HandleToolKeys(IEditorContext &, const PhantomCore::InputState &) override;
    bool HandleToolKey(IEditorContext &, std::uint16_t);
    // The current tool: a note tool's ID, SelectToolId or InspectToolId.
    [[nodiscard]] int CurrentTool() const noexcept { return tool_; }
    std::optional<EditorMessage> PlaceNote(IEditorContext &, MusicalPosition) override;
    std::optional<RefusedBlockNote> FindRefusedNote(const IEditorDocument &document,
                                                    const PatternDocument &pattern) const override;
    bool HasPendingPlacement() const noexcept override
    {
        return pending_.has_value();
    }
    bool CancelInteraction() noexcept override;
    void TrackPointer(IEditorContext &state, PhantomCore::Point point) override;
    void EndSelectionDrag() noexcept override
    {
        selectionDrag_.reset();
    }
    void DrawTools(IEditorModeDrawing &, IEditorContext &, const TextCatalog &) override;
    void DrawChart(IEditorModeDrawing &, const IEditorContext &, const TextCatalog &) override;
    [[nodiscard]] std::optional<std::pair<RhythmTime, RhythmTime>> ShownTimeRange(
        const IEditorContext &state, const EditorModeAreas &areas) const override
    {
        return TaikoRealtimeView::ShownTimeRange(state, areas);
    }
    void ShowNotePanel(IEditorModeForm &form, IEditorContext &state, const TextCatalog &catalog) override
    {
        notePanel_.Show(form, state, catalog);
    }
    void DrawNotePanel(IEditorModeDrawing &drawing) override;
    std::optional<EditorMessage> EditScore(IEditorContext &, PhantomCore::Point, bool erase) override;
    std::optional<EditorMessage> ScrollScore(IEditorContext &, int direction) override;
    [[nodiscard]] std::optional<EditorScoreScroll> ScoreScroll() const override { return score_.Scroll(); }
    void ScrollScoreView(IEditorContext &state, double offset) override
    {
        if (score_.ScrollTo(offset))
            state.ChartViewMoved();
    }
    void ZoomScoreView(IEditorContext &state, int direction, std::optional<PhantomCore::Point> anchor) override
    {
        if (score_.ZoomBy(direction, anchor))
            state.ChartViewMoved();
    }
    void PanScoreView(IEditorContext &state, PhantomCore::Point delta) override
    {
        if (score_.Pan(delta))
            state.ChartViewMoved();
    }
    bool BeginScoreSelection(IEditorContext &, PhantomCore::Point) override;
    bool UpdateScoreSelection(IEditorContext &, PhantomCore::Point, bool released) override;
    std::optional<EditorMessage> ActivateScore(IEditorContext &, PhantomCore::Point) override;
    bool ToggleScoreNote(IEditorContext &, PhantomCore::Point) override;
    std::optional<int> PatternKey() const noexcept override;
    void DrawPatternNote(IEditorModeDrawing &, PhantomCore::Point center, float radius, int key) override;
    void DrawMetadata(IEditorModeDrawing &, const IEditorContext &, const TextCatalog &) override;
    void ShowMetadata(IEditorModeForm &, IEditorContext &, const TextCatalog &) override;
    bool BeginMetadataDrag(const IEditorContext &, const EditorModeAreas &, PhantomCore::Point) override;
    bool MoveMetadataDrag(const EditorModeAreas &, PhantomCore::Point) override;
    std::optional<EditorMessage> EndMetadataDrag(IEditorContext &) override;
    void CancelMetadataDrag() noexcept override { backgroundDrag_.reset(); }
    std::vector<EditorSoundChoice> SoundChoices(const TextCatalog &) const override;
    std::wstring_view SoundEffectHelp(const TextCatalog &) const override;
    AudioFileList AudioFiles(const IEditorDocument &, const GameplayLaunchRequest &,
                             const SkinSetSelection &skin) const override;
    AudioMarkerList AudioMarkers(const IEditorDocument &) const override;

  private:
    // The Compose views draw with the note art and fill the hit lists below (TaikoComposeView).
    friend class TaikoRealtimeView;
    friend class TaikoScoreView;
    [[nodiscard]] TaikoComposeView &View(const IEditorContext &state) noexcept
    {
        return *views_[static_cast<std::size_t>(state.Score().View())];
    }
    [[nodiscard]] const TaikoComposeView &View(const IEditorContext &state) const noexcept
    {
        return *views_[static_cast<std::size_t>(state.Score().View())];
    }
    // Areas lent by the last build; input hit-tests against what was drawn.
    EditorModeAreas areas_;
    // A press of the selection tool on the score or lane: the range's fixed end, where the press began, and
    // whether the pointer has moved far enough to select a range.
    struct SelectionDrag
    {
        MusicalPosition anchor;
        PhantomCore::Point start;
        bool moved{};
        // The end the selection was last made to: a pointer that stays on its grid tick selects nothing again.
        std::optional<MusicalPosition> selected;
    };
    std::optional<SelectionDrag> selectionDrag_;
    TaikoRealtimeView realtime_;
    TaikoScoreView score_;
    // The views above in ComposeView order (borrowed from this mode's own members); Preview shows the realtime lane.
    const std::array<TaikoComposeView *, ComposeViewCount> views_{&realtime_, &score_, &realtime_};
    // The notes the views draw, paired as play pairs them.
    TaikoPlayableNotes playable_;
    // What the Metadata form was declared for: a change of any of these declares it again (its rows moved).
    struct MetadataShape
    {
        PhantomCore::Rect body;
        std::size_t hitSounds{};
        std::uint64_t texts{};
        bool song{}; // The chart has its song's YMM, so the Song column has fields.
        [[nodiscard]] friend bool operator==(const MetadataShape &left, const MetadataShape &right) noexcept
        {
            const bool place = left.body.x == right.body.x && left.body.y == right.body.y;
            const bool size = left.body.width == right.body.width && left.body.height == right.body.height;
            const bool layout = place && size;
            const bool content = left.hitSounds == right.hitSounds && left.song == right.song;
            return layout && content && left.texts == right.texts;
        }
    };
    // The Song column's fields (the song's YMM, EDIT-01.25).
    struct SongIds
    {
        IEditorModeForm::Id titles, romanizedTitle, artists, romanizedArtist, tags, audio;
    };
    // The Metadata form's fields, set again with the document's values at each ShowMetadata.
    struct MetadataIds
    {
        IEditorModeForm::Id romanizedName, name, makers, tags, judgement, hp, baseBpm, offset;
        IEditorModeForm::Id background, backgroundX, backgroundY;
        SongIds song; // Declared only for a chart with its YMM.
    };
    struct MetadataForm
    {
        MetadataShape shape;
        MetadataIds ids;
    };
    std::optional<MetadataForm> metadata_;
    // The BG being dragged in its Metadata preview: its offset moves on screen until the release makes it an edit.
    std::optional<PositionDrag> backgroundDrag_;
    // The BG offset Metadata shows: the drag's while one goes on, else the pattern's.
    [[nodiscard]] PositionValue ShownBackgroundOffset(const PatternDocument &) const noexcept;
    // Declares the whole Metadata form (TaikoEditorMetadata.cpp).
    [[nodiscard]] MetadataForm DeclareMetadata(IEditorModeForm &, IEditorContext &, const TextCatalog &,
                                               const MetadataShape &shape);
    // Declares the Song column's fields in `column` (its left, its first row's top and its width).
    [[nodiscard]] static SongIds DeclareSong(IEditorModeForm &, IEditorContext &, const TextCatalog &,
                                             PhantomCore::Rect column);
    // A note's art; alpha fades it (a placement's preview, a note it would replace).
    void Circle(IEditorModeDrawing &, float x, float y, int type, float radius, float alpha = 1);
    // A long note as play draws it, across the lane (TaikoEditorScore.cpp): the body from x `from` to `to` at y, the
    // tail at `to` when tail is set, one tick at x. diameter is the head's on screen; the parts keep the skin's sizes
    // against its head picture; alpha fades them as Circle does. LongNoteParts returns the body's height (its press
    // area).
    float LongNoteParts(IEditorModeDrawing &, float from, float to, float y, int type, float diameter, bool tail,
                        float alpha = 1);
    // A tick's size on screen (once per long note) and one tick at x.
    [[nodiscard]] PhantomCore::Size LongNoteTickSize(IEditorModeDrawing &, int type, float diameter);
    void LongNoteTick(IEditorModeDrawing &, float x, float y, int type, PhantomCore::Size size, float alpha = 1);
    // A long note's tick step (its TickDivision, in whole notes): ticks run from a step after the head to the tail, at
    // most MaximumTicks. None for a note without ticks.
    static constexpr int MaximumTicks = 1024;
    [[nodiscard]] static std::optional<Rational> TickStep(const PatternNote &head);
    // A long note's icon: its head at the left of place and the body running right, as in the lane.
    void LongNoteIcon(IEditorModeDrawing &, PhantomCore::Rect place, int type, float radius);
    // A tool's picture in place (a tool button, a variant, a kind in the Inspector): a long note's icon inset from the
    // sides, otherwise its note in the middle. A big note's radius is larger.
    void ToolArt(IEditorModeDrawing &, PhantomCore::Rect place, int tool, float radius);
    const std::filesystem::path &SkinImage(const SkinSetSelection &skin, std::wstring_view);
    std::uint64_t skinRevision_{};
    std::map<std::wstring, std::filesystem::path, std::less<>> skinImagePaths_;
    static int VisualTool(const PatternNote &);
    std::wstring LongNoteCaption(const IEditorDocument &, const PatternNote &,
                                 const PatternNote &,
                                 const TaikoEditorTextSet &) const;
    struct NoteHit
    {
        PhantomCore::Point point;
        std::size_t order;
        MusicalPosition position;
    };
    struct NoteBodyHit
    {
        PhantomCore::Rect bounds;
        std::size_t order;
    };
    std::vector<NoteBodyHit> bodyHits_;
    TaikoEditorNotePanel notePanel_;
    std::vector<NoteHit> noteHits_;
    // The drawn edges of the selected range; grabbing one re-anchors the range at the other edge.
    struct RangeEdgeHit
    {
        PhantomCore::Rect bounds;
        MusicalPosition otherEdge;
    };
    std::vector<RangeEdgeHit> rangeEdgeHits_;
    // The note (head, tail or long-note body) under the point, as the selection tool would pick it.
    // Where a press at point looks for a note (TaikoComposeView::PickPoint); none outside what the view lets edit.
    [[nodiscard]] std::optional<PhantomCore::Point> PickPoint(const IEditorContext &, PhantomCore::Point) const;
    [[nodiscard]] const NoteHit *NoteHitAt(const IEditorContext &, PhantomCore::Point) const;
    [[nodiscard]] std::optional<std::size_t> NoteAt(const IEditorContext &, PhantomCore::Point) const;
    // A press on the score keeps its view (TaikoScoreView::HoldPlace); the realtime lane has none to keep.
    void HoldScorePlace(const IEditorContext &state) noexcept
    {
        if (state.Score().View() == ComposeView::Score)
            score_.HoldPlace();
    }
    // A long note's first press, and where its end follows the pointer until the second.
    std::optional<MusicalPosition> pending_, hover_;
    // The notes the long note being placed would replace, drawn faded (sorted IDs); empty while none is placed.
    std::vector<std::size_t> replacing_;
    [[nodiscard]] bool Replacing(std::size_t id) const { return std::ranges::binary_search(replacing_, id); }
    // How strongly the placement and the notes it would replace show.
    static constexpr float PlacementAlpha = .6F, ReplacedAlpha = .3F;
    // The current tool, and what each side keeps while the other is in use: the Q side's tool, the W side's group and
    // each group's variant. Q and W return to them; a tool key picks within the current side.
    int tool_{SelectToolId}, selectTool_{SelectToolId};
    std::size_t noteGroup_{};
    std::array<int, GroupCount> groupTools_{1, 3, 11, 15, 17};
    [[nodiscard]] bool PlacesNotes() const noexcept { return Find(tool_) != nullptr; }
    void ActivateGroup(IEditorContext &, std::size_t);
    bool ActivateTool(IEditorContext &, std::size_t index);
    void DrawToolButtons(IEditorModeDrawing &, IEditorContext &, PhantomCore::Rect panel);
    void DrawToolOptions(IEditorModeDrawing &, IEditorContext &, PhantomCore::Rect panel, const TextCatalog &);
};
