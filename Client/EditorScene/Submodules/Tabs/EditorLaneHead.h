#pragma once
#include "../EditorForm.h"
#include "EditorTabDrawing.h"

// The head beside the realtime lane: the note count and the note spacing with its steps, over the cobalt picture the
// Compose tab draws. A press on the caption gives the Inspector to the notes.
class EditorLaneHead final : private EditorTabDrawing
{
  public:
    EditorLaneHead(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EditorTabDrawing(view, state, texts)
    {
    }
    // Declared once on the Compose tab's heads form, then shown again with the count and the spacing.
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
