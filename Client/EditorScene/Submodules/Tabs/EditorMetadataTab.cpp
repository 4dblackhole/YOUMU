#include "EditorMetadataTab.h"

using namespace PhantomCore;

void EditorMetadataTab::Initialize(Visual2DNode &editorNode)
{
    InitializeForm(editorNode, "Editor.Metadata");
    modeForm_.emplace(FormOf(), view_.Theme(), view_);
    Resize();
}

void EditorMetadataTab::Shutdown() noexcept
{
    modeForm_.reset();
    EditorFormTab::Shutdown();
}

void EditorMetadataTab::Resize()
{
    PlaceForm({0, 0, view_.FrameLayout().width, editor_layout::Height});
    watch_.Forget();
}

void EditorMetadataTab::Build()
{
    state_.Mode().DrawMetadata(view_, state_, texts_);
    if (watch_.Moved(state_.Revisions(), texts_.Revision(), view_.FrameLayout().width))
        state_.Mode().ShowMetadata(*modeForm_, state_, texts_);
}
