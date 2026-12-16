#pragma once
#include "Model/Submodules/CompiledChart.h"
#include "Model/Submodules/LongNotePairing.h"
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

// Where an ordinary note lies among the long notes play keeps.
enum class LongNotePlace : std::uint8_t
{
    Outside,
    // In authored order between the head and tail of a Played long note, or after a head no tail closes. Play ignores
    // such a note (the RPG Lane's one active long note per lane).
    Inside,
    // At the very time a Played long note ends, whichever line comes first. Play keeps the note and warns: the long
    // note must be done before it can be hit. The editor refuses to make one.
    AtEnd
};

class MusicalTimeline;

// A Taiko chart's notes in authored order (musical position, then source ID), paired before gameplay sorts by
// timestamp: a negative delay may move a tail before its head without changing either source ID. Taiko has one
// lane, so the long-note rule (Model/Submodules/LongNotePairing.h) sees every note of the chart.
struct TaikoResolvedNotes
{
    // Without the ordinary notes a negative delay skips and without Reversed long notes, which play drops silently.
    // Overlapped and Uncomputable long notes stay for their Warning.
    std::vector<CompiledPatternNote> notes;
    // What the long-note rule makes of each note, at the same index; a partner is an index into `notes`.
    std::vector<LongNoteRole> roles;
    // Where each note that is not a long-note endpoint lies; Outside for an endpoint.
    std::vector<LongNotePlace> places;
};
// Long notes whose ticks the timeline cannot compute exactly (ITaikoNoteKind::TicksComputable) are Uncomputable.
[[nodiscard]] TaikoResolvedNotes ResolveTaikoNotes(std::vector<CompiledPatternNote> notes,
                                                   const MusicalTimeline &timeline);
// The editor's form until its callers pass the timeline: no long note is Uncomputable.
[[nodiscard]] TaikoResolvedNotes ResolveTaikoNotes(std::vector<CompiledPatternNote> notes);

// The AtEnd notes by source ID and time, sorted. An edit makes a new one exactly when its result has an entry that the
// chart before it lacks.
using LongNoteEndNotes = std::set<std::pair<std::size_t, RhythmTime>>;
[[nodiscard]] LongNoteEndNotes NotesAtLongNoteEnds(const TaikoResolvedNotes &chart);

// The notes play keeps, in authored order: ResolveTaikoNotes without Overlapped and Uncomputable long notes. The long
// notes left do not overlap, so pairing each head with the next tail of its type finds the same pairs.
[[nodiscard]] std::vector<CompiledPatternNote> PlayableInSourceOrder(std::vector<CompiledPatternNote> notes,
                                                                    const MusicalTimeline &timeline);
// The form without the tick check, for callers that do not pass the timeline yet.
[[nodiscard]] std::vector<CompiledPatternNote> PlayableInSourceOrder(std::vector<CompiledPatternNote> notes);
