#include "EditorComposeTab.h"
#include <cmath>
#include <utility>
using namespace PhantomCore;

namespace layout = editor_layout;

namespace
{
    // The drop line's thickness, and the ghost's edge.
    constexpr float DropLineHeight = 2, GhostEdge = 2;
    // The row menu's items.
    constexpr std::size_t MenuUp = 0, MenuDown = 1, MenuReset = 2;
} // namespace

std::optional<std::size_t> EditorComposeTab::HeadAt(const Point point) const
{
    if (!state_->Score().TimeAxisShown())
        return std::nullopt;
    for (std::size_t index = 0; index < channels_.size(); ++index)
    {
        if (HeadOf(index).Contains(point))
            return index;
    }
    return std::nullopt;
}

Rect EditorComposeTab::HeadOf(const std::size_t index) const noexcept
{
    return view_->Places().EffectHead(state_->RowOrder(), index);
}

float EditorComposeTab::GapY(const std::size_t gap) const noexcept
{
    if (gap < channels_.size())
        return HeadOf(gap).y;
    const Rect last = HeadOf(channels_.size() - 1);
    return last.y + last.height;
}

std::size_t EditorComposeTab::NearestGap(const float y) const noexcept
{
    std::size_t nearest = 0;
    for (std::size_t gap = 1; gap <= channels_.size(); ++gap)
    {
        if (std::abs(y - GapY(gap)) < std::abs(y - GapY(nearest)))
            nearest = gap;
    }
    return nearest;
}

bool EditorComposeTab::TakesRightPress(const Point point) const
{
    return HeadAt(point).has_value();
}

bool EditorComposeTab::UpdateRowDrag(const InputState &input, const Point point)
{
    const auto &places = view_->Places();
    if (!rowDrag_.has_value())
    {
        const auto at = input.WasMouseButtonPressed(MouseButton::Left) ? HeadAt(point) : std::nullopt;
        if (!at.has_value() || point.x >= places.heads.x + layout::HeadGripWidth)
            return false;
        rowDrag_ = RowDrag{state_->RowAt(*at), point.y, false};
        return true;
    }
    RowDrag &drag = *rowDrag_;
    drag.moving |= std::abs(point.y - drag.startY) >= layout::DragThreshold;
    // Where the row would go: the gap between rows nearest the pointer, 0 above the first; none away from the heads.
    const float line = places.HeadLineHeight();
    const bool beside = point.x >= places.heads.x && point.x <= places.heads.x + places.heads.width;
    const bool aroundRows = point.y >= GapY(0) - line && point.y <= GapY(channels_.size()) + line;
    std::optional<std::size_t> gap;
    if (beside && aroundRows)
        gap = NearestGap(point.y);
    if (drag.moving)
    {
        const float height = HeadOf(state_->RowIndex(drag.row)).height;
        ShowRowGhost(drag.row, {places.heads.x, point.y - height * .5F, places.heads.width, height});
        const float lineY = GapY(gap.value_or(0));
        heads_->Place(dropLine_, {places.heads.x, lineY - DropLineHeight * .5F, places.heads.width, DropLineHeight});
        heads_->SetVisible(dropLine_, gap.has_value());
    }
    if (input.IsMouseButtonDown(MouseButton::Left))
        return true;
    // A release seen now drops the row; one missed while the pointer was away from the window cancels.
    const RowDrag ended = drag;
    CancelRowDrag();
    if (!ended.moving || !gap.has_value() || !input.WasMouseButtonReleased(MouseButton::Left))
        return true;
    const std::size_t from = state_->RowIndex(ended.row);
    static_cast<void>(state_->MoveRow(ended.row, *gap > from ? *gap - 1 : *gap));
    return true;
}

void EditorComposeTab::CancelRowDrag() noexcept
{
    rowDrag_.reset();
    if (!heads_.has_value())
        return;
    HideRowMarks();
}

void EditorComposeTab::HideRowMarks() noexcept
{
    for (const EditorForm::Id id : {rowGhost_.veil, rowGhost_.edge, rowGhost_.fill, rowGhost_.caption, dropLine_})
        heads_->SetVisible(id, false);
}

void EditorComposeTab::ShowRowGhost(const EditorPanel row, const Rect at)
{
    for (const EditorForm::Id id : {rowGhost_.veil, rowGhost_.edge, rowGhost_.fill, rowGhost_.caption})
        heads_->SetVisible(id, true);
    heads_->Place(rowGhost_.veil, HeadOf(state_->RowIndex(row)));
    heads_->Place(rowGhost_.edge, at);
    heads_->Place(rowGhost_.fill, {at.x + GhostEdge, at.y + GhostEdge, at.width - GhostEdge * 2, at.height - GhostEdge * 2});
    heads_->Place(rowGhost_.caption,
                  {at.x + layout::HeadGripWidth, at.y, at.width - layout::HeadGripWidth * 2, at.height});
    heads_->SetText(rowGhost_.caption, std::wstring(texts_->Get(ChannelOf(row).CaptionKey())));
}

bool EditorComposeTab::CancelGesture() noexcept
{
    const bool gesture = rowDrag_.has_value() || splitDrag_.has_value();
    CancelRowDrag();
    CancelSplitDrag();
    return gesture;
}

bool EditorComposeTab::UpdateRowMenu(const InputState &input, const Point point)
{
    // A right press on a head lists the row's moves at its release over the same head (a menu opened at the press
    // would take the release as a press outside it and close).
    const bool pressed = input.WasMouseButtonPressed(MouseButton::Right);
    const bool released = input.WasMouseButtonReleased(MouseButton::Right);
    if (!pressed && !released)
        return false;
    const auto at = HeadAt(point);
    const std::optional<EditorPanel> row = at.has_value() ? std::optional{state_->RowAt(*at)} : std::nullopt;
    if (pressed)
        rightPressRow_ = row;
    if (!released)
        return row.has_value();
    const std::optional<EditorPanel> began = std::exchange(rightPressRow_, std::nullopt);
    if (!row.has_value())
        return false;
    if (began == row)
        OpenRowMenu(*row, HeadOf(*at));
    return true;
}

void EditorComposeTab::OpenRowMenu(const EditorPanel row, const Rect head)
{
    CloseRowMenu();
    const std::size_t index = state_->RowIndex(row);
    const auto text = [this](const std::string_view key) { return std::wstring(texts_->Get(key)); };
    const std::vector<PopupMenuItem> items{
        {text("Editor.rowUp"), false, text("Keys.rowUp"), false, index > 0},
        {text("Editor.rowDown"), false, text("Keys.rowDown"), false, index + 1 < channels_.size()},
        {text("Editor.rowReset"), true, {}, false, state_->RowOrder() != EditorRowOrder{}},
    };
    const OverlayId overlay = OpenMenuBelow(tools_.rowMenuAnchor, head, items);
    if (overlay != 0)
        rowMenu_ = RowMenu{row, overlay};
}

void EditorComposeTab::ChooseRowMenuItem(const EditorPanel row, const std::size_t item)
{
    const std::size_t index = state_->RowIndex(row);
    if (item == MenuUp && index > 0)
        static_cast<void>(state_->MoveRow(row, index - 1));
    if (item == MenuDown)
        static_cast<void>(state_->MoveRow(row, index + 1));
    if (item == MenuReset)
        state_->SetRowOrder(EditorRowOrder{});
}

void EditorComposeTab::CloseRowMenu() noexcept
{
    // The Canvas is there while the heads node is (Initialize..Shutdown).
    if (rowMenu_.has_value() && headsNode_ != nullptr)
        static_cast<void>(view_->Overlays().Close(rowMenu_->overlay));
    rowMenu_.reset();
}

void EditorComposeTab::UpdateAltKeys(const InputState &input)
{
    // The chosen row, while the heads show.
    if (!state_->Score().TimeAxisShown())
        return;
    const EditorPanel row = state_->Row();
    const std::size_t index = state_->RowIndex(row);
    if (input.WasKeyPressed(VK_UP) && index > 0)
        static_cast<void>(state_->MoveRow(row, index - 1));
    if (input.WasKeyPressed(VK_DOWN))
        static_cast<void>(state_->MoveRow(row, index + 1));
}
