#pragma once
#include "EditorTabDrawing.h"
#include "IEditorTab.h"

// A tab draws with the shared tab drawing (EditorTabDrawing) and takes the input IEditorTab describes.
class EditorTabBase : public IEditorTab, protected EditorTabDrawing
{
  protected:
    EditorTabBase(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
        : EditorTabDrawing(view, state, texts)
    {
    }
};
