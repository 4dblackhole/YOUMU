#pragma once
#include "Editing/IEditorDocument.h"
#include "EditorScene/Submodules/EditorMessage.h"
#include <map>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

// Find/Replace note patterns. A pattern is drawn on a lane of grid cells at one Beat division:
// short notes on cells, and a window [begin, end] (both edges included) that also covers the
// blanks before and after them. A match is a chart window of the same length that holds exactly
// those notes and nothing else: no other note, no long note, on either edge or inside.
struct NotePattern
{
    int division{16};         // Beat division: cells per whole note.
    int cells{16};            // Lane length in cells.
    int begin{0}, end{4};     // Window edges in cells, begin < end.
    std::map<int, int> notes; // Cell -> persisted key of a short note.

    [[nodiscard]] Rational CellLength() const { return Rational{1, static_cast<Rational::Representation>(division)}; }
    [[nodiscard]] bool Usable() const noexcept;
};

// Moves the window's begin edge (else its end edge) to `cell`, keeping one cell at least between the edges. False when
// the edge stays where it was: the matches found for the pattern still stand.
[[nodiscard]] bool MoveWindowEdge(NotePattern &pattern, bool begin, int cell) noexcept;

struct PatternMatch
{
    Rational begin;                  // Window start in whole notes from the chart's start.
    std::vector<std::size_t> notes;  // Source IDs of the matched notes.
};

using PatternScope = std::optional<std::pair<MusicalPosition, MusicalPosition>>;

// Matches from the start, never sharing a note with an earlier match. A scope keeps whole windows inside it. The
// search is refused with the reason when a window's fractions have no exact value (very fine N/D in the chart).
[[nodiscard]] std::variant<std::vector<PatternMatch>, EditorMessage> FindNotePattern(const IEditorDocument &,
                                                                                     const NotePattern &,
                                                                                     const PatternScope &);

// The document's pattern with every match removed and `replacement` placed at each match's window
// start. A replacement note replaces the notes it lands on (a long note whole), as click placement does.
// An empty replacement, a chart with no note ID left, or a placed position with no exact value is refused with the
// reason.
[[nodiscard]] std::variant<PatternDocument, EditorMessage> ReplaceNotePattern(const IEditorDocument &,
                                                                              const NotePattern &replacement,
                                                                              std::span<const PatternMatch> matches);
