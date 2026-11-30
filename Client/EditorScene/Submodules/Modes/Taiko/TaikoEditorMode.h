#pragma once
#include "../IEditorMode.h"
#include "TaikoEditorNoteInspector.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include <array>
#include <cstdint>
#include <map>
#include <optional>

class TaikoEditorMode final : public IEditorMode
{
  public:
    std::string_view Id() const noexcept override
    {
        return "Taiko";
    }
    std::unique_ptr<IEditorDocument> OpenDocument(
        const GameplayLaunchRequest &) const override;
    std::unique_ptr<IEditorDocument> NewDocument(const GameplayLaunchRequest &) const override;
    GameplayLaunchRequest CreateDocument(const IEditorDocument &, const GameplayLaunchRequest &) const override;
    void SelectTool(int) override;
    void HandleToolKeys(IEditorContext &, const PhantomCore::InputState &) override;
    bool HandleToolKey(IEditorContext &, std::uint16_t);
    void PlaceNote(IEditorContext &, MusicalPosition) override;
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
    void DrawChart(IEditorModeCanvas &, IEditorContext &, const TextCatalog &) override;
    void DrawToolMenu(IEditorModeCanvas &, IEditorContext &, const TextCatalog &) override;
    void DrawNotePanel(IEditorModeCanvas &canvas, IEditorContext &state, const TextCatalog &catalog) override
    {
        inspector_.Draw(canvas, state, catalog);
    }
    void EditScore(IEditorContext &, PhantomCore::Point, bool erase) override;
    void ScrollScore(IEditorContext &, int direction) override;
    bool BeginScoreSelection(IEditorContext &, PhantomCore::Point) override;
    bool UpdateScoreSelection(IEditorContext &, PhantomCore::Point, bool released) override;
    void ActivateScore(IEditorContext &, PhantomCore::Point) override;
    void ToggleScoreNote(IEditorContext &, PhantomCore::Point) override;
    std::optional<int> PatternKey() const noexcept override;
    void DrawPatternNote(IEditorModeCanvas &, PhantomCore::Point center, float radius, int key) override;
    void DrawMetadata(IEditorModeCanvas &, IEditorContext &, const TextCatalog &) override;
    std::vector<EditorSoundChoice> SoundChoices(const TextCatalog &) const override;
    std::wstring_view SoundEffectHelp(const TextCatalog &) const override;
    std::map<std::string, std::filesystem::path> AudioFiles(const IEditorDocument &,
                                                            const GameplayLaunchRequest &) const override;
    std::vector<AudioMarker> AudioMarkers(const IEditorDocument &) const override;

  private:
    std::optional<MusicalPosition> SnapPosition(const IEditorContext &, PhantomCore::Point) const;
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
    void DrawOverview(IEditorModeCanvas &, IEditorContext &, const TextCatalog &);
    void DrawRealtime(IEditorModeCanvas &, IEditorContext &, const TextCatalog &);
    void DrawPreview(IEditorModeCanvas &, IEditorContext &);
    // One measure of the score view: its bar line x, number band top, lane band and width.
    struct ScoreCell
    {
        std::int64_t measure{};
        float x0{}, top{}, laneTop{}, width{}, laneHeight{}, bandLeft{}, bandRight{};
    };
    [[nodiscard]] const ScoreCell *ScoreCellAt(std::int64_t measure) const;
    [[nodiscard]] const ScoreCell *ScoreCellNear(PhantomCore::Point) const;
    [[nodiscard]] std::optional<PhantomCore::Point> ScorePoint(const MusicalTimeline &, MusicalPosition) const;
    void DrawScoreBodies(IEditorModeCanvas &, IEditorContext &, const std::vector<CompiledPatternNote> &);
    void DrawScoreRangeAndCursor(IEditorModeCanvas &, IEditorContext &);
    std::vector<ScoreCell> scoreCells_;
    // Metadata: an empty Chart by row added but not yet named.
    bool addingMaker_{};
    float scoreNormalRadius_{}, scoreBigRadius_{};
    void Circle(IEditorModeCanvas &, float x, float y, int type, float radius);
    // A long-note tool's button icon: its head at the left and the body running right, as in the lane.
    void LongNoteIcon(IEditorModeCanvas &, PhantomCore::Rect button, int type, float radius);
    const std::filesystem::path &SkinImage(std::wstring_view);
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
    std::vector<std::pair<PhantomCore::Point, MusicalPosition>> overviewGrid_;
    std::vector<std::pair<float, MusicalPosition>> realtimeGrid_;
    std::optional<MusicalPosition> pending_;
    int tool_{0};
    // The group slot (a groupTools_ index, which is the Group value) whose variant menu is open.
    std::optional<std::size_t> popup_;
    void ActivateGroup(IEditorContext &, std::size_t);
    std::array<int, 6> groupTools_{1, 3, 11, 12, 15, 17};
};
