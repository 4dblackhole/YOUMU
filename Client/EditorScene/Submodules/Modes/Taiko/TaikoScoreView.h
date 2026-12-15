#pragma once
#include "TaikoComposeView.h"
#include "TaikoScoreViewport.h"
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// Score: the pattern alone in rows of measures (taiko wiki style), scrolled and zoomed apart from the cursor
// (taiko_score::Viewport). The view follows the cursor's row only as ChartEditor.md's Score rules say; a press on the
// score moves the cursor and leaves the view where it is.
class TaikoScoreView final : public TaikoComposeView
{
  public:
    void ClearGrid() noexcept override { grid_.clear(); }
    void Draw(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
              const TextCatalog &catalog) override;
    [[nodiscard]] std::optional<PhantomCore::Rect> EditArea(const EditorModeAreas &areas) const noexcept override
    {
        return areas.score;
    }
    [[nodiscard]] float HitRadius() const noexcept override { return bigRadius_ + 2; }
    [[nodiscard]] std::optional<MusicalPosition> PlacePosition(PhantomCore::Point point) const override;
    [[nodiscard]] std::optional<MusicalPosition> DragPosition(PhantomCore::Point point) const override;
    [[nodiscard]] bool SeeksOnPlace() const noexcept override { return true; }
    void DrawPlacement(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                       MusicalPosition begin, MusicalPosition end, int tool) override;

    // What the strip shows, as the last draw left it; none before the first.
    [[nodiscard]] std::optional<EditorScoreScroll> Scroll() const noexcept;
    // The view's top at offset (content units); a zoom step with anchor (frame coordinates, the area's middle when
    // none) staying put; the content moved with the pointer by delta (frame coordinates). Each keeps the view on the
    // content and returns whether it moved.
    bool ScrollTo(double offset) noexcept;
    bool ZoomBy(int direction, std::optional<PhantomCore::Point> anchor) noexcept;
    bool Pan(PhantomCore::Point delta) noexcept;
    // The cursor moves by a press on the score: the next draw takes its row as followed and does not scroll to it.
    void HoldPlace() noexcept { follow_.hold = true; }

  private:
    // One measure of the score view on screen: its bar line x, number band top, lane band, width and the row's
    // bottom (half the gap under the lane), and how far the band runs at the row's ends.
    struct Cell
    {
        std::int64_t measure{};
        float x0{}, top{}, laneTop{}, width{}, laneHeight{}, bandLeft{}, bandRight{}, rowBottom{};
    };
    [[nodiscard]] const Cell *CellAt(std::int64_t measure) const;
    [[nodiscard]] const Cell *CellNear(PhantomCore::Point) const;
    [[nodiscard]] std::optional<PhantomCore::Point> PointOf(const MusicalTimeline &, MusicalPosition) const;
    // The drawn grid positions of one measure (grid_ runs in measure order).
    [[nodiscard]] std::span<const std::pair<PhantomCore::Point, MusicalPosition>> GridOf(std::int64_t measure) const;
    [[nodiscard]] bool RowInView(std::int64_t row, const taiko_score::RowGeometry &rows, bool whole) const noexcept;
    // Draws the measures of the rows in view and fills cells_ and grid_; returns the first measure after them.
    std::int64_t DrawCells(IEditorModeDrawing &, const IEditorContext &, const taiko_score::RowGeometry &rows,
                           std::int64_t firstRow, std::int64_t lastRow, std::int64_t current);
    void DrawHeads(TaikoEditorMode &, IEditorModeDrawing &, const IEditorContext &,
                   std::span<const CompiledPatternNote *const>);
    void DrawBodies(TaikoEditorMode &, IEditorModeDrawing &, const IEditorContext &,
                    std::span<const CompiledPatternNote *const>);
    void DrawRangeAndCursor(TaikoEditorMode &, IEditorModeDrawing &, const IEditorContext &);
    // A long note's pictures through the cells from begin to end (DrawBodies, DrawPlacement): its note type, head
    // diameter and fade. A drawn note's ID makes the body a press area.
    struct LongBody
    {
        MusicalPosition begin, end;
        int type{};
        float diameter{}, alpha{1};
    };
    void DrawLongBody(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const MusicalTimeline &timeline,
                      const LongBody &body, std::optional<std::size_t> hit);
    // A drawn length of `units` content units, never thinner than one device pixel.
    [[nodiscard]] float Line(float units) const noexcept { return std::max(units * view_.Zoom(), pixel_); }

    // The cells and grid positions of the last build; input hit-tests against what was drawn.
    std::vector<Cell> cells_;
    std::vector<std::pair<PhantomCore::Point, MusicalPosition>> grid_;
    float normalRadius_{}, bigRadius_{};
    taiko_score::Viewport view_;
    // What the last draw saw: the area, one device pixel in frame units, the content's height and the cursor's row's
    // middle (content units).
    std::optional<PhantomCore::Rect> area_;
    float pixel_{1};
    double contentHeight_{}, currentMiddle_{};
    taiko_score::RowFollow follow_;
};
