#include "EditorMetadataTab.h"

using namespace PhantomCore;

void EditorMetadataTab::Initialize(Visual2DNode &editorNode)
{
    InitializeForm(editorNode, "Editor.Metadata");
    modeForm_.emplace(FormOf(), view_->Theme(), *view_);
    Resize();
}

void EditorMetadataTab::Shutdown() noexcept
{
    static_cast<void>(CancelGesture());
    modeForm_.reset();
    EditorFormTab::Shutdown();
}

void EditorMetadataTab::Resize()
{
    // The picture moved under the pointer.
    static_cast<void>(CancelGesture());
    PlaceForm({0, 0, view_->FrameLayout().width, editor_layout::Height});
    watch_.Forget();
}

void EditorMetadataTab::Show(const bool current)
{
    EditorFormTab::Show(current);
    if (!current)
        static_cast<void>(CancelGesture());
}

void EditorMetadataTab::ShowDrag() noexcept
{
    watch_.Forget();
    state_->RequestRedraw();
}

bool EditorMetadataTab::CancelGesture() noexcept
{
    if (!drag_.has_value())
        return false;
    drag_.reset();
    state_->Mode().CancelMetadataDrag();
    ShowDrag();
    return true;
}

bool EditorMetadataTab::UpdatePointer(const InputState &input, const Point point)
{
    if (drag_.has_value())
    {
        FollowDrag(input, point);
        return true;
    }
    const bool pressed = input.WasMouseButtonPressed(MouseButton::Left);
    if (!pressed || !state_->Mode().BeginMetadataDrag(*state_, view_->Areas(), point))
        return false;
    drag_ = state_->DocumentKey();
    return true;
}

void EditorMetadataTab::UpdatePointerAway(const InputState &input)
{
    if (drag_.has_value())
        FollowDrag(input, std::nullopt);
}

void EditorMetadataTab::FollowDrag(const InputState &input, const std::optional<Point> point)
{
    // The release makes the edit, outside the window too. One never seen (the window lost the focus) cancels, as does
    // an edit of another kind under the drag (Undo, a reload).
    const bool released = input.WasMouseButtonReleased(MouseButton::Left);
    const bool held = input.IsMouseButtonDown(MouseButton::Left) || released;
    if (!held || state_->DocumentKey() != *drag_)
    {
        static_cast<void>(CancelGesture());
        return;
    }
    IEditorMode &mode = state_->Mode();
    if (point.has_value() && mode.MoveMetadataDrag(view_->Areas(), *point))
        ShowDrag();
    if (!released)
        return;
    drag_.reset();
    static_cast<void>(state_->ReportRefusal(mode.EndMetadataDrag(*state_)));
    ShowDrag();
}

void EditorMetadataTab::Build()
{
    state_->Mode().DrawMetadata(*view_, *state_, *texts_);
    // In new looks the mode no longer holds its fields and declares them again.
    if (Restyled())
        watch_.Forget();
    if (watch_.Moved(state_->Revisions(), texts_->Revision(), view_->FrameLayout().width))
        state_->Mode().ShowMetadata(*modeForm_, *state_, *texts_);
}
