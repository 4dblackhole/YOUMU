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

std::optional<EditorMessage> EditorWorkspace::SelectListRow(std::size_t row, bool toggle, bool range)
{
    const auto &list = CurrentList();
    const auto rows = list.Rows();
    if (!rows)
        return std::nullopt;
    auto &[selected, anchor] = this->*rows;
    if (row >= list.RowCount(Document()))
        return EditorMessage::Keyed("Editor.errors.rowGone");
    if (range && anchor)
    {
        // The list shows its row's changes in time order: Shift takes the rows of that row between the two times.
        if (!toggle)
            selected.clear();
        const auto from = ListRowPlace(*anchor), to = ListRowPlace(row);
        if (!from || !to)
            return EditorMessage::Keyed("Editor.errors.rowGone");
        const RhythmTime first = std::min(from->second, to->second), last = std::max(from->second, to->second);
        for (std::size_t i = 0; i < list.RowCount(Document()); ++i)
        {
            const auto place = ListRowPlace(i);
            const bool between = place && place->second >= first && place->second <= last;
            if (between && place->first == to->first)
                selected.insert(i);
        }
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

std::optional<std::pair<EditorPanel, RhythmTime>> EditorWorkspace::ListRowPlace(const std::size_t row) const
{
    const auto &timeline = Document().Timeline();
    if (panel_ == EditorPanel::Timing)
    {
        const auto &timing = Document().Timing();
        return row < timing.size()
                   ? std::optional{std::pair{EditorPanel::Timing, timeline.Compile(timing[row].position)}}
                   : std::nullopt;
    }
    const auto &effects = Document().Effects();
    if (row < effects.commands.size())
    {
        const auto &command = effects.commands[row];
        const auto channel = ChannelOf(command.Type());
        return channel ? std::optional{std::pair{*channel, timeline.Compile(command.position)}} : std::nullopt;
    }
    const std::size_t change = row - effects.commands.size();
    if (change >= effects.hitSoundChanges.size())
        return std::nullopt;
    return std::pair{EditorPanel::HitSounds, timeline.Compile(effects.hitSoundChanges[change].position)};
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

std::optional<EditorMessage> EditorWorkspace::CopySelection()
{
    // Nothing selected keeps the last copy.
    auto copied = CurrentList().Copy(*this);
    if (auto *const refused = std::get_if<EditorMessage>(&copied))
        return std::move(*refused);
    if (auto *const clip = std::get_if<Clipboard>(&copied))
        clipboard_ = std::move(*clip);
    return std::nullopt;
}

std::variant<MusicalPosition, EditError> EditorWorkspace::CursorGridPosition() const
{
    return NearestGridPosition(Document().Timeline(), timeMs_, score_.division);
}

std::optional<EditorWorkspace::BlockRefusal> EditorWorkspace::PasteSelection(bool includeBlanks)
{
    if (!clipboard_)
        return std::nullopt;
    const auto &list = CurrentList();
    if (!list.Holds(*clipboard_))
        return EditorMessage::Keyed("Editor.errors.pasteKind");
    const bool empty = std::visit([](const auto &clip) { return clip.Empty(); }, clipboard_->items);
    if (!includeBlanks && empty)
        return std::nullopt;
    MusicalPosition anchor;
    if (auto refused = Assign(anchor, CursorGridPosition()))
        return std::move(*refused);
    if (auto refused = list.Paste(*this, *clipboard_, anchor, includeBlanks))
        return refused;
    ClearEditSelection();
    return std::nullopt;
}

std::optional<EditorMessage> EditorWorkspace::DeleteSelection()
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
