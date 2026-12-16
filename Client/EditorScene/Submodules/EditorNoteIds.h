#pragma once
#include "EditorScene/Submodules/EditorMessage.h"
#include "Model/Submodules/PatternDocument.h"
#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <variant>

// The first of `count` new note source IDs after every ID the pattern holds, or why there is no room for them.
// IDs stay below the largest size_t, so a chart that reached it takes no new note.
[[nodiscard]] inline std::variant<std::size_t, EditorMessage> NewNoteIds(const PatternDocument &pattern,
                                                                         const std::size_t count)
{
    constexpr auto Limit = std::numeric_limits<std::size_t>::max();
    std::size_t next = 0;
    for (const auto &note : pattern.notes)
    {
        if (note.sourceOrder == Limit)
            return EditorMessage::Keyed("Editor.errors.noteIdsExhausted");
        next = std::max(next, note.sourceOrder + 1);
    }
    if (count > Limit - next)
        return EditorMessage::Keyed("Editor.errors.noteIdsExhausted");
    return next;
}
