#pragma once
#include "../EditorForm.h"
#include "EditorTabDrawing.h"

// Notes and Spacing under the Tools: the note count, and the realtime spacing with its steps. A press on the Notes row
// gives the Inspector to the notes.
class EditorNotesSpacing final : private EditorTabDrawing
{
  public:
    // The Notes row, a gap, the Spacing row.
    static constexpr float RowHeight = 20, StepRowHeight = 24, RowGap = 4;
    static constexpr float Height = RowHeight + RowGap + StepRowHeight;
    EditorNotesSpacing(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EditorTabDrawing(view, state, texts)
    {
    }
    // Declared once on the Compose tab's heads form at head (Height high), then shown again with the count and the
    // spacing.
    void Declare(EditorForm &heads, PhantomCore::Rect head);
    void Show(EditorForm &heads) const;
    // Steps the realtime spacing to the next listed level (−1 narrower, +1 wider); nothing past either end.
    static void StepSpacing(EditorWorkspace &state, int direction);

  private:
    struct Controls
    {
        EditorForm::Id row, caption, count, spacingCaption, narrower, spacing, wider;
    };
    Controls controls_{};
};
