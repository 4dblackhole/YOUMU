#pragma once
#include "../IEditorMode.h"
#include "TaikoEditorNoteInspector.h"
#include "TaikoPlayableNotes.h"
#include "TaikoPreviewView.h"
#include "TaikoRealtimeView.h"
#include "TaikoScoreView.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include <array>
#include <cstdint>
#include <map>
#include <optional>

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
    std::unique_ptr<IEditorDocument> OpenDocument(
        const GameplayLaunchRequest &) const override;
    std::unique_ptr<IEditorDocument> NewDocument(const GameplayLaunchRequest &) const override;
    std::variant<GameplayLaunchRequest, CreationFailure> CreateDocument(const IEditorDocument &,
                                                                        const GameplayLaunchRequest &) const override;
    void SelectTool(int) override;
    void HandleToolKeys(IEditorContext &, const PhantomCore::InputState &) override;
    bool HandleToolKey(IEditorContext &, std::uint16_t);
    std::optional<EditError> PlaceNote(IEditorContext &, MusicalPosition) override;
    bool HasPendingPlacement() const noexcept override
    {
        return pending_.has_value();
    }
    bool CancelInteraction() noexcept override;
    void CloseToolMenu() noexcept override
    {
        popup_.reset();
        selectionDrag_.reset();
    }
    bool OpenToolMenu(PhantomCore::Point) override;
    void DrawTools(IEditorModeCanvas &, IEditorContext &, const TextCatalog &) override;
    void DrawChart(IEditorModeCanvas &, const IEditorContext &, const TextCatalog &) override;
    void DrawToolMenu(IEditorModeCanvas &, IEditorContext &, const TextCatalog &) override;
    void DrawNotePanel(IEditorModeCanvas &canvas, IEditorContext &state, const TextCatalog &catalog) override
    {
        inspector_.Draw(canvas, state, catalog);
    }
    std::optional<EditError> EditScore(IEditorContext &, PhantomCore::Point, bool erase) override;
    std::optional<EditError> ScrollScore(IEditorContext &, int direction) override;
    bool BeginScoreSelection(IEditorContext &, PhantomCore::Point) override;
    bool UpdateScoreSelection(IEditorContext &, PhantomCore::Point, bool released) override;
    std::optional<EditError> ActivateScore(IEditorContext &, PhantomCore::Point) override;
    void ToggleScoreNote(IEditorContext &, PhantomCore::Point) override;
    std::optional<int> PatternKey() const noexcept override;
    void DrawPatternNote(IEditorModeCanvas &, PhantomCore::Point center, float radius, int key) override;
    void DrawMetadata(IEditorModeCanvas &, IEditorContext &, const TextCatalog &) override;
    std::vector<EditorSoundChoice> SoundChoices(const TextCatalog &) const override;
    std::wstring_view SoundEffectHelp(const TextCatalog &) const override;
    std::map<std::string, std::filesystem::path> AudioFiles(const IEditorDocument &, const GameplayLaunchRequest &,
                                                            const SkinSetSelection &skin) const override;
    std::vector<AudioMarker> AudioMarkers(const IEditorDocument &) const override;

  private:
    // The Compose views draw with the note art and fill the hit lists below (TaikoComposeView).
    friend class TaikoRealtimeView;
    friend class TaikoScoreView;
    friend class TaikoPreviewView;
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
    };
    std::optional<SelectionDrag> selectionDrag_;
    TaikoRealtimeView realtime_;
    TaikoScoreView score_;
    TaikoPreviewView preview_;
    // The views above in ComposeView order (borrowed from this mode's own members).
    const std::array<TaikoComposeView *, ComposeViewCount> views_{&realtime_, &score_, &preview_};
    // The notes the views draw, paired as play pairs them.
    TaikoPlayableNotes playable_;
    // Metadata: an empty Chart by row added but not yet named.
    bool addingMaker_{};
    // Metadata's first column (TaikoEditorMetadata.cpp): the pattern's values, with the Chart by rows between them.
    void DrawPatternColumn(IEditorModeCanvas &, IEditorContext &, const TextCatalog &, float x, float width, float top);
    // Returns where the next field starts below the rows and their Add button.
    [[nodiscard]] float DrawMakers(IEditorModeCanvas &, IEditorContext &, const TextCatalog &, float x, float width,
                                   float y);
    void Circle(IEditorModeCanvas &, float x, float y, int type, float radius);
    // A long-note tool's button icon: its head at the left and the body running right, as in the lane.
    void LongNoteIcon(IEditorModeCanvas &, PhantomCore::Rect button, int type, float radius);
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
    TaikoEditorNoteInspector inspector_;
    std::vector<NoteHit> noteHits_;
    // The drawn edges of the selected range; grabbing one re-anchors the range at the other edge.
    struct RangeEdgeHit
    {
        PhantomCore::Rect bounds;
        MusicalPosition otherEdge;
    };
    std::vector<RangeEdgeHit> rangeEdgeHits_;
    // The note (head, tail or long-note body) under the point, as the selection tool would pick it.
    [[nodiscard]] const NoteHit *NoteHitAt(const IEditorContext &, PhantomCore::Point) const;
    [[nodiscard]] std::optional<std::size_t> NoteAt(const IEditorContext &, PhantomCore::Point) const;
    std::optional<MusicalPosition> pending_;
    int tool_{0};
    // The group slot (a groupTools_ index, which is the Group value) whose variant menu is open.
    std::optional<std::size_t> popup_;
    void ActivateGroup(IEditorContext &, std::size_t);
    std::array<int, 6> groupTools_{1, 3, 11, 12, 15, 17};
};
