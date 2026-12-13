#pragma once
#include "Editing/IEditorDocument.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include <algorithm>
#include <limits>
#include <set>
#include <span>

// Taiko has one lane, so a new note replaces every note whose authored span
// [head, tail] shares a musical position with its own span. Returns each
// endpoint ID once, including long-note partners outside the range.
inline std::vector<std::size_t> OverlappedNotes(const IEditorDocument &document, MusicalPosition begin,
                                                MusicalPosition end)
{
    std::set<std::size_t> ids;
    std::vector<const CompiledPatternNote *> candidates;
    document.NotesInMeasures(begin.measure, end.measure + 1, candidates);
    for (const auto *candidate : candidates)
    {
        const auto selected = document.FindNote(candidate->note.sourceOrder);
        const auto &head = selected ? selected->head.note : candidate->note;
        const auto last = selected && selected->tail ? selected->tail->note.position : head.position;
        if (last < begin || end < head.position)
            continue;
        ids.insert(head.sourceOrder);
        if (selected && selected->tail)
            ids.insert(selected->tail->note.sourceOrder);
    }
    return {ids.begin(), ids.end()};
}

inline bool IsSameOrdinaryNote(const IEditorDocument &document, std::span<const std::size_t> replaced,
                               MusicalPosition position, int keyType)
{
    if (replaced.size() != 1)
        return false;
    const auto existing = document.FindNote(replaced.front());
    if (!existing || existing->head.note.actionType != 0)
        return false;
    return existing->head.note.position == position && existing->head.note.keyType == keyType;
}

// The ordinary notes of found and added that lie at the time a long note ends.
[[nodiscard]] inline LongNoteEndNotes EndNotesWith(std::vector<CompiledPatternNote> found,
                                                   std::span<const CompiledPatternNote> added)
{
    found.insert(found.end(), added.begin(), added.end());
    return NotesAtLongNoteEnds(ResolveTaikoNotes(std::move(found)));
}

// Checks the document as it will be after the replaced notes are removed: why the placement is refused, or nothing.
[[nodiscard]] inline std::optional<EditError> CheckPlacement(const IEditorDocument &document, MusicalPosition position,
                                                             int keyType, std::optional<MusicalPosition> end = {},
                                                             std::optional<std::size_t> editedId = {},
                                                             std::span<const std::size_t> replaced = {})
{
    const auto beginTime = document.Timeline().Compile(position);
    const auto endTime = end ? document.Timeline().Compile(*end) : beginTime;
    if (end && *end <= position)
        return EditError{"Long note end must follow its start in musical position."};

    // The range query includes both endpoints of every intersecting long note.
    // Edits keep their stable IDs; new notes follow existing equal-time notes.
    const auto edited = editedId ? document.FindNote(*editedId) : std::nullopt;
    std::vector<const CompiledPatternNote *> found;
    document.NotesInTimeRange(std::min(beginTime, endTime), std::max(beginTime, endTime), found);
    if (edited)
        std::erase_if(found,
                      [&](const auto *note)
                      {
                          return note->note.sourceOrder == edited->head.note.sourceOrder ||
                                 (edited->tail && note->note.sourceOrder == edited->tail->note.sourceOrder);
                      });
    std::erase_if(found, [replaced](const auto *note)
                  { return std::ranges::find(replaced, note->note.sourceOrder) != replaced.end(); });
    // The pairing below needs owned notes: it adds the placed ones and reorders them.
    std::vector<CompiledPatternNote> notes;
    notes.reserve(found.size() + 2);
    for (const auto *note : found)
        notes.push_back(*note);
    // A note at a long note's end that is there already stays editable; an edit must not make another.
    std::vector<CompiledPatternNote> original;
    if (edited)
        original.push_back(edited->head);
    if (edited && edited->tail)
        original.push_back(*edited->tail);
    const auto endNotesBefore = EndNotesWith(notes, original);
    notes.push_back({{position,
                      keyType,
                      end ? 1 : 0,
                      {},
                      {},
                      {},
                      edited ? edited->head.note.sourceOrder : std::numeric_limits<std::size_t>::max() - 1},
                     beginTime,
                     1,
                     document.Timeline().IsPositionActive(position)});
    if (end)
        notes.push_back(
            {{*end,
              keyType,
              2,
              {},
              {},
              {},
              edited && edited->tail ? edited->tail->note.sourceOrder : std::numeric_limits<std::size_t>::max()},
             endTime,
             1,
             document.Timeline().IsPositionActive(*end)});
    // Play's long-note rule (GAME-06): a long note that starts at or before the end of an earlier one, its end
    // included, would be dropped, and so would an ordinary note inside a long note.
    const auto chart = ResolveTaikoNotes(std::move(notes));
    if (std::ranges::any_of(chart.roles, [](const auto &role) { return role.fate == LongNoteFate::Overlapped; }))
        return EditError{"Taiko long notes cannot overlap another long note."};
    const bool inside = std::ranges::find(chart.places, LongNotePlace::Inside) != chart.places.end();
    if (inside || !std::ranges::includes(endNotesBefore, NotesAtLongNoteEnds(chart)))
        return EditError{"A Taiko ordinary note cannot be placed inside a long note or at its end."};
    return std::nullopt;
}
