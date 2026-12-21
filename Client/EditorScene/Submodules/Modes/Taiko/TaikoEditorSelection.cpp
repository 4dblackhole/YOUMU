#include "TaikoEditorLayout.h"
#include "TaikoEditorMode.h"
#include <algorithm>
#include <cmath>
#include <limits>

using namespace PhantomCore;

using namespace taiko_editor_layout;

bool TaikoEditorMode::BeginScoreSelection(IEditorContext &state, Point point)
{
    // Only Select drags a range; Inspect picks one note by a click (EditScore).
    if (tool_ != SelectToolId)
        return false;
    const auto area = View(state).EditArea(areas_);
    if (!area || !area->Contains(point))
        return false;
    // A gold edge of the selected range moves that edge; a note drawn on the edge keeps its own click.
    const auto edge = std::ranges::find_if(rangeEdgeHits_, [point](const auto &hit) { return hit.bounds.Contains(point); });
    if (edge != rangeEdgeHits_.end() && !NoteHitAt(state, point))
    {
        selectionDrag_ = SelectionDrag{edge->otherEdge, point, true};
        return true;
    }
    const auto position = View(state).DragPosition(point);
    if (!position)
        return false;
    // The press is this selection's either way; a refused cursor move shows and starts no drag.
    if (state.ReportRefusal(EditScore(state, point, false)))
        return true;
    selectionDrag_ = SelectionDrag{*position, point, false};
    return true;
}

bool TaikoEditorMode::UpdateScoreSelection(IEditorContext &state, Point point, bool released)
{
    if (!selectionDrag_)
        return false;
    auto &drag = *selectionDrag_;
    drag.moved |= std::hypot(point.x - drag.start.x, point.y - drag.start.y) >= 4;
    if (drag.moved)
        if (const auto end = View(state).DragPosition(point); end && end != drag.selected)
        {
            state.SelectNoteRange(drag.anchor, *end);
            drag.selected = end;
        }
    if (released)
        selectionDrag_.reset();
    return true;
}

std::optional<EditorMessage> TaikoEditorMode::ActivateScore(IEditorContext &state, Point point)
{
    // A press outside the drawn chart has no note to pick.
    const auto picked = PickPoint(state, point);
    if (!picked)
        return std::nullopt;
    // A head or tail moves the cursor to that endpoint; a long-note body to its head.
    std::optional<MusicalPosition> position;
    if (const auto *hit = NoteHitAt(state, *picked))
        position = hit->position;
    else if (const auto order = NoteAt(state, point))
        if (const auto note = state.Document().FindNote(*order))
            position = note->head.note.position;
    if (!position)
        return std::nullopt;
    HoldScorePlace(state);
    if (auto refused = state.Seek(static_cast<double>(state.Document().Timeline().Compile(*position).count()) / 1000.0))
        return refused;
    state.RequestRebuild();
    return std::nullopt;
}

bool TaikoEditorMode::ToggleScoreNote(IEditorContext &state, Point point)
{
    if (PlacesNotes())
        return false;
    const auto order = NoteAt(state, point);
    const auto note = order ? state.Document().FindNote(*order) : std::nullopt;
    if (!note)
        return true;
    // Selection keeps heads and tails; a long note is added or removed as one.
    std::vector<std::size_t> ids;
    const auto head = note->head.note.sourceOrder;
    const bool selected = state.SelectedNoteIds().contains(head);
    for (const auto id : state.SelectedNoteIds())
    {
        const auto owner = state.Document().FindNote(id);
        if (owner && owner->head.note.sourceOrder != head)
            ids.push_back(id);
    }
    if (!selected)
        ids.push_back(head);
    state.SelectNotes(ids);
    state.RequestRebuild();
    return true;
}
