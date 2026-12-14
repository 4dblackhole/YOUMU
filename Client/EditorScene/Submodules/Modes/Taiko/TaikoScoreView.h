#pragma once
#include "TaikoComposeView.h"
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

// Score: the pattern alone in rows of measures (taiko wiki style), following the cursor. Placing moves the
// cursor to the placed position.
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

  private:
    // One measure of the score view: its bar line x, number band top, lane band and width.
    struct Cell
    {
        std::int64_t measure{};
        float x0{}, top{}, laneTop{}, width{}, laneHeight{}, bandLeft{}, bandRight{};
    };
    [[nodiscard]] const Cell *CellAt(std::int64_t measure) const;
    [[nodiscard]] const Cell *CellNear(PhantomCore::Point) const;
    [[nodiscard]] std::optional<PhantomCore::Point> PointOf(const MusicalTimeline &, MusicalPosition) const;
    void DrawBodies(TaikoEditorMode &, IEditorModeDrawing &, const IEditorContext &,
                    std::span<const CompiledPatternNote *const>);
    void DrawRangeAndCursor(TaikoEditorMode &, IEditorModeDrawing &, const IEditorContext &);

    // The cells and grid positions of the last build; input hit-tests against what was drawn.
    std::vector<Cell> cells_;
    std::vector<std::pair<PhantomCore::Point, MusicalPosition>> grid_;
    float normalRadius_{}, bigRadius_{};
};
