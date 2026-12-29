#pragma once
#include "Contract/ContractFailure.h"
#include "Mode/Submodules/PlaySessionTypes.h"
#include "Model/Submodules/TimedChart.h"
#include "Note/Submodules/NoteTypes.h"
#include "TaikoChartAudio.h"
#include "TaikoInputBinding.h"
#include "TaikoNoteOptions.h"
#include <array>
#include <optional>
#include <string_view>

[[nodiscard]] inline NoteAction ActionValue(const TaikoAction action) noexcept
{
    return static_cast<NoteAction>(action);
}
// The side of a note whose type does not name one (TimedNote::side).
[[nodiscard]] inline TaikoAction SideOf(const TimedNote &note)
{
    if (!note.side)
        FailContract("A Buzz note has no side.");
    return static_cast<TaikoAction>(*note.side);
}

// A cue whose names `names` (the session's table) owns.
[[nodiscard]] inline AudioCueRequest Cue(InternedNameTable &names, const std::string_view sound,
                                         const std::string_view bus = "HitSound")
{
    AudioCueRequest result;
    result.sound = names.Intern(sound);
    result.bus = names.Intern(bus);
    return result;
}

[[nodiscard]] inline NoteVisualKind LongNoteVisualId(const TaikoNoteType type, const TimedNote &note)
{
    return TaikoVisual(type, note.side ? SideOf(note) : TaikoAction::Don);
}
// A big or purple note with one hit left looks like the small note of that hit (UI-02.31).
inline constexpr std::array TaikoLastHitVisuals{
    LastHitVisual{static_cast<NoteAction>(TaikoAction::Don), NoteVisualKind::Don},
    LastHitVisual{static_cast<NoteAction>(TaikoAction::Kat), NoteVisualKind::Kat},
};
[[nodiscard]] inline NoteVisualKind TapVisualId(TaikoNoteType type) noexcept
{
    return TaikoVisual(type);
}
