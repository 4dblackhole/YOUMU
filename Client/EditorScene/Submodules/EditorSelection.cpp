#include "EditorTime.h"
#include "EditorWorkspace.h"
#include <limits>

void EditorWorkspace::SelectNotes(std::span<const std::size_t> ids)
{
    std::set<std::size_t> selected;
    std::optional<std::pair<MusicalPosition, MusicalPosition>> range;
    for (const auto id : ids)
        if (const auto note = Document().FindNote(id))
        {
            selected.insert(note->head.note.sourceOrder);
            const auto begin = note->head.note.position;
            const auto end = note->tail ? note->tail->note.position : begin;
            if (note->tail)
                selected.insert(note->tail->note.sourceOrder);
            if (!range)
                range = {begin, end};
            else
            {
                range->first = std::min(range->first, begin);
                range->second = std::max(range->second, end);
            }
        }
    selectedNotes_.swap(selected);
    noteSelectionRange_ = range;
    Changed(EditorChange::Selection);
}

void EditorWorkspace::SelectNoteRange(MusicalPosition begin, MusicalPosition end)
{
    if (end < begin)
        std::swap(begin, end);
    std::set<std::size_t> ids, visited;
    std::vector<const CompiledPatternNote *> candidates;
    Document().NotesInMeasures(begin.measure, end.measure + 1, candidates);
    for (const auto *candidate : candidates)
        if (const auto note = Document().FindNote(candidate->note.sourceOrder))
        {
            if (!visited.insert(note->head.note.sourceOrder).second)
                continue;
            const auto head = note->head.note.position;
            const auto tail = note->tail ? note->tail->note.position : head;
            if (head > end || tail < begin)
                continue;
            ids.insert(note->head.note.sourceOrder);
            if (note->tail)
                ids.insert(note->tail->note.sourceOrder);
        }
    selectedNotes_.swap(ids);
    noteSelectionRange_ = {begin, end}; // Preserve blank margins for paste-with-blanks.
    Changed(EditorChange::Selection);
}

std::optional<EditError> EditorWorkspace::SelectListRow(std::size_t row, bool toggle, bool range)
{
    const auto &list = CurrentList();
    const auto rows = list.Rows();
    if (!rows)
        return std::nullopt;
    auto &[selected, anchor] = this->*rows;
    if (row >= list.RowCount(Document()))
        return EditError{"Selected editor row no longer exists."};
    if (range && anchor)
    {
        if (!toggle)
            selected.clear();
        for (auto i = std::min(row, *anchor); i <= std::max(row, *anchor); ++i)
            selected.insert(i);
    }
    else
    {
        if (!toggle)
            selected.clear();
        if (toggle && selected.contains(row))
            selected.erase(row);
        else
            selected.insert(row);
        anchor = row;
    }
    Changed(EditorChange::Selection);
    return std::nullopt;
}

bool EditorWorkspace::IsListRowSelected(std::size_t row) const noexcept
{
    const auto rows = CurrentList().Rows();
    return rows && (this->*rows).rows.contains(row);
}

std::optional<std::size_t> EditorWorkspace::ListAnchor() const noexcept
{
    const auto rows = CurrentList().Rows();
    if (!rows)
        return std::nullopt;
    const auto &anchor = (this->*rows).anchor;
    if (!anchor || !IsListRowSelected(*anchor))
        return std::nullopt;
    return anchor;
}

void EditorWorkspace::ClearEditSelection()
{
    selectedNotes_.clear();
    noteSelectionRange_.reset();
    timingRows_ = {};
    effectRows_ = {};
    mode_->CancelInteraction();
    Changed(EditorChange::Selection);
    Changed(EditorChange::Mode);
}

void EditorWorkspace::Undo()
{
    if (!Document().CanUndo())
        return;
    editor_->Undo();
    ClearEditSelection();
    DocumentChanged();
}

void EditorWorkspace::Redo()
{
    if (!Document().CanRedo())
        return;
    editor_->Redo();
    ClearEditSelection();
    DocumentChanged();
}

void EditorWorkspace::CopySelection()
{
    // Nothing selected keeps the last copy.
    if (auto copied = CurrentList().Copy(*this))
        clipboard_ = std::move(*copied);
}

MusicalPosition EditorWorkspace::CursorGridPosition() const
{
    const auto &timeline = Document().Timeline();
    const auto divisions = static_cast<std::int64_t>(score_.division) * 4;
    const auto whole = std::max(0.0L, timeline.WholeNotesAtTime(Microseconds(timeMs_)));
    const auto value = std::round(whole * divisions);
    if (!std::isfinite(value) || value >= std::numeric_limits<std::int64_t>::max())
        throw std::out_of_range("The cursor position exceeds the supported musical range.");
    return timeline.PositionAtWholeNotes({static_cast<std::int64_t>(value), divisions});
}

std::optional<EditError> EditorWorkspace::PasteSelection(bool includeBlanks)
{
    if (!clipboard_)
        return std::nullopt;
    const auto &list = CurrentList();
    if (!list.Holds(*clipboard_))
        return EditError{"Paste into the same kind of list as the copied items."};
    const bool empty = std::visit([](const auto &clip) { return clip.Empty(); }, clipboard_->items);
    if (!includeBlanks && empty)
        return std::nullopt;
    if (auto refused = list.Paste(*this, *clipboard_, CursorGridPosition(), includeBlanks))
        return refused;
    ClearEditSelection();
    return std::nullopt;
}

std::optional<EditError> EditorWorkspace::DeleteSelection()
{
    auto pattern = Document().Pattern();
    auto effects = Document().Effects();
    if (!CurrentList().Erase(*this, pattern, effects))
        return std::nullopt;
    if (auto refused = Replace(std::move(pattern), std::move(effects)))
        return refused;
    ClearEditSelection();
    return std::nullopt;
}
