#pragma once
#include "Common/RhythmTypes.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

// The long-note rule every reader of a chart shares: play, the editor's audio preview and the editor's views and
// document pair and drop long notes through ResolveLongNotes, so they agree (GAME-06 in Docs/Design/Decisions.md).
// The rule sees one lane; a mode with several lanes calls it once per lane.

// What the mode says one note of the lane is. The rule does not know note kinds.
enum class LongNoteEndpoint : std::uint8_t
{
    None, // an ordinary note: the rule leaves it alone
    Head,
    Tail,
};

// One note of the lane. Give the notes in authored order: musical position, then source ID.
struct LongNoteMark
{
    LongNoteEndpoint endpoint{LongNoteEndpoint::None};
    // A tail closes the earliest open head of the same key type.
    int keyType{};
    RhythmTime timing{};
};

// What the rule makes of one mark.
enum class LongNoteFate : std::uint8_t
{
    Ordinary,   // not an endpoint
    Played,     // an endpoint of a long note play keeps
    Overlapped, // an endpoint of a long note that starts at or before the end of an earlier kept long note
    Reversed,   // an endpoint of a long note whose tail compiles before its head (a negative delay)
    Uncomputable, // an endpoint of a long note whose ticks the mode cannot compute exactly
    Unmatched,  // a tail with no open head, or a head no tail closes
};

struct LongNoteRole
{
    LongNoteFate fate{LongNoteFate::Ordinary};
    // The index of the other endpoint of a paired head or tail, whatever its fate.
    std::optional<std::size_t> partner;
};

// One role per mark, at the same index.
// - Pairing (authored order): a tail closes the earliest open head of its key type; heads and tails left over are
//   Unmatched.
// - Reversed: a pair whose tail compiles before its head. It is not played and holds no time.
// - Uncomputable: a pair `computable` refuses (GAME-06: its ticks cannot be computed exactly). It is not played and
//   holds no time; the mode reports it.
// - Overlap (time order, then authored order): the earliest long note is kept, and a later one whose head is at or
//   before the end of the last kept one is Overlapped with its tail, even when its head is exactly that end. A head
//   no tail closes is not played and holds the lane to the end of the chart, as play always treated it.
//   A long note that overlaps only an Overlapped one is kept.
// Whether the mode can compute the long note from lane[head] to lane[tail]; every pair when empty. Pairing does not
// depend on it, so the mode may look at the paired notes.
using LongNoteComputable = std::function<bool(std::size_t head, std::size_t tail)>;
[[nodiscard]] std::vector<LongNoteRole> ResolveLongNotes(std::span<const LongNoteMark> lane,
                                                         const LongNoteComputable &computable = {});
