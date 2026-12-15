#pragma once
#include "../IEditorMode.h"
#include <optional>

class TaikoEditorMode;

// One Compose view of the Taiko mode (ComposeView): it draws the chart and turns a point on what it drew back
// into a musical position. The mode keeps one per view and asks the current one; `mode` is the owner, lent for
// the call for its note art and the hit lists input reads.
class TaikoComposeView
{
  public:
    virtual ~TaikoComposeView() = default;
    // Every build starts without the last build's snap positions, in every view.
    virtual void ClearGrid() noexcept {}
    virtual void Draw(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                      const TextCatalog &catalog) = 0;
    // Where presses edit the chart; none where the view was not drawn.
    [[nodiscard]] virtual std::optional<PhantomCore::Rect> EditArea(const EditorModeAreas &areas) const noexcept = 0;
    // Where a press at point looks for a note to pick or erase: the point itself, or the notes' row of a view with one
    // row, where only the time counts.
    [[nodiscard]] virtual PhantomCore::Point PickPoint(const EditorModeAreas &, PhantomCore::Point point) const noexcept
    {
        return point;
    }
    // How near a drawn head a point picks it.
    [[nodiscard]] virtual float HitRadius() const noexcept = 0;
    // The drawn grid position a click at the point places on; none off the grid.
    [[nodiscard]] virtual std::optional<MusicalPosition> PlacePosition(PhantomCore::Point point) const = 0;
    // The drawn grid position a drag reaches; past the grid it keeps snapping to the nearest drawn measure.
    [[nodiscard]] virtual std::optional<MusicalPosition> DragPosition(PhantomCore::Point point) const = 0;
    // A long note of tool from begin to end as it would be placed, over the chart this view drew (Draw first).
    virtual void DrawPlacement(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                               MusicalPosition begin, MusicalPosition end, int tool) = 0;
    // Whether placing a note also moves the cursor there.
    [[nodiscard]] virtual bool SeeksOnPlace() const noexcept = 0;
};
