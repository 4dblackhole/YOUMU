#pragma once
#include "EditorAction.h"
#include "EditorVisual.h"
#include "PhantomCore.h"
#include <optional>
#include <vector>

// A drawn area of the editor for one build: what was drawn (an EditorVisual on a node the Canvas owns) and the press
// areas over it, each running its action when pressed (a time-axis ruler, a chart, a list row). The last area added is
// the topmost. Controls made of engine nodes take their own presses; the stage is for what is drawn.
class EditorStage final
{
  public:
    // visual: on a node of the owner's Canvas, which outlives the stage's use of it (Detach before the Canvas goes).
    void Attach(EditorVisual &visual) noexcept { visual_ = PhantomCore::Borrowed<EditorVisual>(visual); }
    void Detach() noexcept;
    [[nodiscard]] bool Attached() const noexcept { return visual_ != nullptr; }
    // A new build: what was drawn and the areas are dropped.
    void Begin();
    void Finish();
    [[nodiscard]] EditorVisual &Visual() const noexcept { return *visual_; }
    void Region(PhantomCore::Rect rect, EditorAction action);
    // The action of the topmost area under point; none outside every area. A copy, so running it may rebuild the
    // stage.
    [[nodiscard]] std::optional<EditorAction> ActionAt(PhantomCore::Point point) const;
    [[nodiscard]] std::size_t RegionCount() const noexcept { return regions_.size(); }

  private:
    PhantomCore::Borrowed<EditorVisual> visual_; // Owned by the Canvas (see Attach).
    std::vector<Control> regions_;
};
