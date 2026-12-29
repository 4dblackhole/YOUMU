#include "Mode/PlayedNote.h"
#include <algorithm>

std::vector<PlayedNote> PlayedNotesOf(const TimedChart &chart)
{
    std::vector<PlayedNote> played;
    played.reserve(chart.notes.size());
    for (const auto &note : chart.notes)
        played.push_back({note.time, note.keyType, note.longNote ? std::optional(note.longNote->end) : std::nullopt});
    std::ranges::stable_sort(played, {}, &PlayedNote::time);
    return played;
}
