#include "EditorFormTab.h"
#include "../EditorNodes.h"

using namespace PhantomCore;

void EditorFormTab::InitializeForm(Visual2DNode &editorNode, std::string name)
{
    formNode_ = editorNode.CreateChild(std::move(name));
    // With the view's own fields: below the dialog scrim, which covers them while Curves or Find is open.
    formNode_->SetZIndex(EditorView::FieldsZ);
    form_.emplace(view_->Theme(), *formNode_);
    themeRevision_ = view_->Theme().Revision();
}

bool EditorFormTab::Restyled()
{
    const auto revision = view_->Theme().Revision();
    if (!form_.has_value() || revision == themeRevision_)
        return false;
    themeRevision_ = revision;
    form_->Reset();
    return true;
}

void EditorFormTab::PlaceForm(const Rect rect)
{
    if (formNode_ != nullptr)
        view_->PlaceNode(*formNode_, rect);
}

void EditorFormTab::Shutdown() noexcept
{
    form_.reset();
    formNode_.Reset();
}

void EditorFormTab::Show(const bool current)
{
    if (formNode_ != nullptr)
        formNode_->SetVisible(current);
}

void EditorFormTab::BuildFailed() noexcept
{
    if (formNode_ != nullptr)
        formNode_->SetVisible(false);
}

IEditorTab::Answer EditorFormTab::Handle(const Action &action, const EditorActionContext &context)
{
    if (!form_.has_value())
        return {};
    auto answer = form_->Handle(action, context);
    return {answer.handled, std::move(answer.refused)};
}

std::optional<EditorMessage> EditorFormTab::UpdateFields(const EditorActionContext &context)
{
    return form_.has_value() ? form_->Update(context) : std::nullopt;
}

bool EditorFormTab::Editing() const
{
    return form_.has_value() && form_->Editing();
}

bool EditorFormTab::Contains(const Visual2DNode &node) const noexcept
{
    return editor_nodes::IsWithin(node, formNode_.Get());
}
