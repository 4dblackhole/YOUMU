#pragma once
#include "TaikoComposeView.h"
#include <utility>
#include <vector>

// Realtime: the lane on the editor's uniform time axis around the judgement line, with the grid ticks the
// cursor moves along. Placing keeps the cursor where it is.
class TaikoRealtimeView final : public TaikoComposeView
{
  public:
    void ClearGrid() noexcept override { grid_.clear(); }
    void Draw(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
              const TextCatalog &catalog) override;
    [[nodiscard]] std::optional<PhantomCore::Rect> EditArea(const EditorModeAreas &areas) const noexcept override
    {
        return areas.lane;
    }
    [[nodiscard]] PhantomCore::Point PickPoint(const EditorModeAreas &areas,
                                               PhantomCore::Point point) const noexcept override
    {
        return {point.x, areas.laneNotes.y + areas.laneNotes.height * .5F};
    }
    [[nodiscard]] float HitRadius() const noexcept override;
    [[nodiscard]] std::optional<MusicalPosition> PlacePosition(PhantomCore::Point point) const override;
    [[nodiscard]] std::optional<MusicalPosition> DragPosition(PhantomCore::Point point) const override
    {
        return PlacePosition(point);
    }
    [[nodiscard]] bool SeeksOnPlace() const noexcept override { return false; }
    void DrawPlacement(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                       MusicalPosition begin, MusicalPosition end, int tool) override;

  private:
    // A long note on the lane: its body from left to right (clipped to the lane), its tail's x (end) and the lane's
    // middle.
    struct LongNoteSpan
    {
        float left{}, right{}, end{}, y{};
    };
    void DrawLongNote(TaikoEditorMode &, IEditorModeDrawing &, const IEditorContext &, const PatternNote &head,
                      const PatternNote &tail, LongNoteSpan span);
    // The drawn grid positions of the last build by x; input snaps to what was drawn.
    std::vector<std::pair<float, MusicalPosition>> grid_;
    // Storage reused by every Draw for its heads; the pointers borrow that Draw's visible notes only.
    std::vector<std::pair<const CompiledPatternNote *, float>> heads_;
};
