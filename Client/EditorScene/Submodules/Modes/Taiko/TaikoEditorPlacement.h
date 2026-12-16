#pragma once
#include "Editing/IEditorDocument.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "Taiko/Submodules/TaikoNoteKinds.h"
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

// The ordinary notes of found and added that lie at the time a long note ends.
[[nodiscard]] inline LongNoteEndNotes EndNotesWith(std::vector<CompiledPatternNote> found,
                                                   std::span<const CompiledPatternNote> added,
                                                   const MusicalTimeline &timeline)
{
    found.insert(found.end(), added.begin(), added.end());
    return NotesAtLongNoteEnds(ResolveTaikoNotes(std::move(found), timeline));
}

// Checks the document as it will be after the replaced notes are removed: why the placement is refused, or nothing.
// `extra` is the head's options (TickDivision), which decide a long note's ticks.
[[nodiscard]] inline std::optional<EditorMessage> CheckPlacement(const IEditorDocument &document,
                                                                 MusicalPosition position, int keyType,
                                                                 std::optional<MusicalPosition> end = {},
                                                                 std::optional<std::size_t> editedId = {},
                                                                 std::span<const std::size_t> replaced = {},
                                                                 std::span<const std::string> extra = {})
{
    // A typed or drawn position may lie off the clock or be too fine for the chart's fractions.
    if (auto refused = EditorMessage::From(document.Timeline().CheckPosition(position)))
        return refused;
    if (auto refused = end ? EditorMessage::From(document.Timeline().CheckPosition(*end)) : std::nullopt)
        return refused;
    const auto beginTime = document.Timeline().Compile(position);
    const auto endTime = end ? document.Timeline().Compile(*end) : beginTime;
    if (end && *end <= position)
        return EditorMessage::Keyed("Editor.errors.longNoteOrder");
    // Play drops a long note whose ticks cannot be computed exactly (GAME-06).
    const PatternNote head{position, keyType, 1, {}, {extra.begin(), extra.end()}};
    const auto &kind = TaikoNoteKindOf(keyType);
    if (end && !kind.TicksComputable(head, {*end, keyType, 2}, document.Timeline()))
        return EditorMessage::Keyed("Editor.errors.longNoteTicks");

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
    const auto endNotesBefore = EndNotesWith(notes, original, document.Timeline());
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
    const auto chart = ResolveTaikoNotes(std::move(notes), document.Timeline());
    if (std::ranges::any_of(chart.roles, [](const auto &role) { return role.fate == LongNoteFate::Overlapped; }))
        return EditorMessage::Keyed("Editor.errors.longNoteOverlap");
    const bool inside = std::ranges::find(chart.places, LongNotePlace::Inside) != chart.places.end();
    if (inside || !std::ranges::includes(endNotesBefore, NotesAtLongNoteEnds(chart)))
        return EditorMessage::Keyed("Editor.errors.noteInsideLong");
    return std::nullopt;
}
