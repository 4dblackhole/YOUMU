#pragma once
#include "Model/Submodules/CompiledChart.h"
#include "Model/Submodules/LongNotePairing.h"
#include <vector>

// A Taiko chart's notes in authored order (musical position, then source ID), paired before gameplay sorts by
// timestamp: a negative delay may move a tail before its head without changing either source ID. Taiko has one
// lane, so the long-note rule (Model/Submodules/LongNotePairing.h) sees every note of the chart.
struct TaikoResolvedNotes
{
    // Without the ordinary notes a negative delay skips and without Reversed long notes, which play drops silently.
    std::vector<CompiledPatternNote> notes;
    // What the long-note rule makes of each note, at the same index; a partner is an index into `notes`.
    std::vector<LongNoteRole> roles;
    // True for a note that is not a long-note endpoint and comes, in authored order, between the head and tail of a
    // Played long note or after a head no tail closes. Play ignores such a note (the RPG Lane's one active long
    // note per lane).
    std::vector<bool> insideLongNote;
};
[[nodiscard]] TaikoResolvedNotes ResolveTaikoNotes(std::vector<CompiledPatternNote> notes);

// The notes play keeps, in authored order: ResolveTaikoNotes without Overlapped long notes. The long notes left
// do not overlap, so pairing each head with the next tail of its type finds the same pairs.
[[nodiscard]] std::vector<CompiledPatternNote> PlayableInSourceOrder(std::vector<CompiledPatternNote> notes);
