#pragma once
#include "../IEditorMode.h"
#include "TaikoPlayableNotes.h"
#include <span>
#include <utility>
#include <vector>

class TaikoEditorMode;

// Preview: the play screen's gear and lane with Whole/Separate scroll and bar-line visibility applied and an
// automatic performance on the keys, in the space it is lent (EditorModeAreas::body). It draws no note hits and no
// grid.
class TaikoPreviewView final
{
  public:
    void Draw(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state);

  private:
    // The steps of Draw, in drawing order (TaikoPreviewView.cpp defines the shared types).
    struct Gear;
    struct Scroll;
    struct AutoPlay;
    [[nodiscard]] static Gear DrawGear(TaikoEditorMode &mode, IEditorModeDrawing &canvas);
    static void DrawMeasureLines(IEditorModeDrawing &canvas, const Gear &gear, const Scroll &scroll);
    [[nodiscard]] static AutoPlay Perform(std::span<const CompiledPatternNote *const> notes,
                                          const TaikoPlayableNotes::Reached &reached, RhythmTime now);
    static void DrawKeys(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const Gear &gear, const AutoPlay &play);
    void DrawNotes(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const Gear &gear, const Scroll &scroll,
                   std::span<const CompiledPatternNote *const> notes);
    // Storage reused by every Draw for the heads it draws; the pointers borrow that Draw's notes only.
    std::vector<std::pair<const CompiledPatternNote *, float>> heads_;
};
