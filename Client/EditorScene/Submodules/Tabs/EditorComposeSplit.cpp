#include "EditorComposeTab.h"
using namespace PhantomCore;

namespace layout = editor_layout;

bool EditorComposeTab::UpdateSplit(const InputState &input, const Point point)
{
    const bool took = FollowSplit(input, point);
    // Asked for in each Update that sees the pointer on the divider: anything that skips this (a menu open, the pointer
    // away from the window, another view or tab) gives the arrow back.
    if (Split() != SplitState::Rest)
        view_.RequestPointerShape(PointerShape::ResizeVertical);
    return took;
}

bool EditorComposeTab::FollowSplit(const InputState &input, const Point point)
{
    if (!splitDrag_.has_value())
    {
        const bool realtime = state_->Score().View() == ComposeView::Realtime;
        const bool over = realtime && view_.Places().split.Contains(point);
        if (over != splitHovered_)
        {
            splitHovered_ = over;
            ShowSplit();
        }
        if (!over || !input.WasMouseButtonPressed(MouseButton::Left))
            return false;
        if (view_.DoublePressOn(EditorView::PressTarget::Divider))
        {
            view_.SetSplitHeight(DefaultEditorSplitHeight);
            return true;
        }
        splitDrag_ = SplitDrag{view_.SettledSplitHeight(), point.y};
        ShowSplit();
        return true;
    }
    const int height = layout::DraggedSplitHeight(splitDrag_->pressed, point.y - splitDrag_->startY);
    if (input.IsMouseButtonDown(MouseButton::Left))
    {
        view_.DragSplit(height);
        return true;
    }
    // A release seen now settles the height; one missed while the pointer was away from the window puts it back.
    const bool released = input.WasMouseButtonReleased(MouseButton::Left);
    CancelSplitDrag();
    if (released)
        view_.SetSplitHeight(height);
    return true;
}

void EditorComposeTab::CancelSplitDrag() noexcept
{
    if (!splitDrag_.has_value())
        return;
    splitDrag_.reset();
    view_.DragSplit(std::nullopt);
    ShowSplit();
}

EditorComposeTab::SplitState EditorComposeTab::Split() const noexcept
{
    if (splitDrag_.has_value())
        return SplitState::Dragged;
    return splitHovered_ ? SplitState::Hovered : SplitState::Rest;
}

void EditorComposeTab::ShowSplit() noexcept
{
    if (!heads_.has_value())
        return;
    const SplitState state = Split();
    heads_->SetVisible(splitMarks_.line, state == SplitState::Dragged);
    heads_->SetVisible(splitMarks_.dragged, state == SplitState::Dragged);
    heads_->SetVisible(splitMarks_.hovered, state == SplitState::Hovered);
    heads_->SetVisible(splitMarks_.rest, state == SplitState::Rest);
}
