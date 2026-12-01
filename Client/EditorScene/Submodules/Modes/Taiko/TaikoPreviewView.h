#pragma once
#include "TaikoComposeView.h"
#include <utility>
#include <vector>

// Preview: the play screen's gear and lane with Whole/Separate scroll and bar-line visibility applied and an
// automatic performance on the keys. It is read-only: it draws no note hits and no grid.
class TaikoPreviewView final : public TaikoComposeView
{
  public:
    void Draw(TaikoEditorMode &mode, IEditorModeCanvas &canvas, const IEditorContext &state, const TextCatalog &catalog) override;
    [[nodiscard]] std::optional<PhantomCore::Rect> EditArea(const EditorModeAreas &) const noexcept override
    {
        return std::nullopt;
    }
    [[nodiscard]] float HitRadius() const noexcept override { return 0; }
    [[nodiscard]] std::optional<MusicalPosition> PlacePosition(PhantomCore::Point) const override { return std::nullopt; }
    [[nodiscard]] std::optional<MusicalPosition> DragPosition(PhantomCore::Point) const override { return std::nullopt; }
    // A note placed from outside the chart (EditorWorkspace::PlaceNote) still moves the cursor, as in Score.
    [[nodiscard]] bool SeeksOnPlace() const noexcept override { return true; }

  private:
    // Storage reused by every Draw for the heads it draws; the pointers borrow that Draw's notes only.
    std::vector<std::pair<const CompiledPatternNote *, float>> heads_;
};
