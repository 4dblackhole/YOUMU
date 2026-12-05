#include "EditorMetadataTab.h"

using namespace PhantomCore;

namespace
{
    // Above the surface, as the view's own fields.
    constexpr std::int32_t FormZ = 2;
} // namespace

void EditorMetadataTab::Initialize(Visual2DNode &editorNode)
{
    node_ = &editorNode.CreateChild("Editor.Metadata");
    node_->SetZIndex(FormZ);
    form_.emplace(view_.Theme(), *node_);
    modeForm_.emplace(*form_, view_.Theme(), view_);
    Resize();
}

void EditorMetadataTab::Shutdown() noexcept
{
    modeForm_.reset();
    form_.reset();
    node_ = nullptr;
}

void EditorMetadataTab::Resize()
{
    if (node_ == nullptr)
        return;
    view_.PlaceNode(*node_, {0, 0, view_.FrameLayout().width, editor_layout::Height});
    watch_.Forget();
}

void EditorMetadataTab::Show(const bool current)
{
    if (node_ != nullptr)
        node_->SetVisible(current);
}

void EditorMetadataTab::Build()
{
    state_.Mode().DrawMetadata(view_, state_, texts_);
    if (watch_.Moved(state_.Revisions(), texts_.Revision(), view_.FrameLayout().width))
        state_.Mode().ShowMetadata(*modeForm_, state_, texts_);
}

void EditorMetadataTab::BuildFailed() noexcept
{
    if (node_ != nullptr)
        node_->SetVisible(false);
}

IEditorTab::Answer EditorMetadataTab::Handle(const Action &action, const EditorActionContext &context)
{
    if (!form_.has_value())
        return {};
    auto answer = form_->Handle(action, context);
    return {answer.handled, std::move(answer.refused)};
}

std::optional<std::string> EditorMetadataTab::UpdateFields(const EditorActionContext &context)
{
    return form_.has_value() ? form_->Update(context) : std::nullopt;
}

bool EditorMetadataTab::Editing() const
{
    return form_.has_value() && form_->Editing();
}

bool EditorMetadataTab::Contains(const Visual2DNode &node) const noexcept
{
    for (const Visual2DNode *at = &node; at != nullptr; at = at->Parent())
    {
        if (at == node_)
            return true;
    }
    return false;
}
