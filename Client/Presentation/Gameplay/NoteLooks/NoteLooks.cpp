#include "NoteLooks.h"
#include "BalloonNoteLook.h"
#include "BuzzNoteLook.h"
#include "DengDengNoteLook.h"
#include "RollNoteLook.h"
#include "TintedNoteLook.h"
#include <array>
#include <functional>

namespace
{
    constexpr TintedNoteLook NormalNote{&NoteArt::note};
    constexpr TintedNoteLook BigNote{&NoteArt::bigNote};
    constexpr RollNoteLook Roll{&NoteArt::note, &NoteArt::parts};
    constexpr RollNoteLook BigRoll{&NoteArt::bigNote, &NoteArt::bigParts};
    constexpr BuzzNoteLook Buzz;
    constexpr BalloonNoteLook Balloon;
    constexpr DengDengNoteLook DengDeng;
    // In NoteVisualKind order; the looks hold the behaviour.
    constexpr std::array<std::reference_wrapper<const INoteLook>, NoteVisualKindCount> Looks{
        NormalNote, // Unknown
        NormalNote, // Don
        NormalNote, // Kat
        BigNote,    // BigDon
        BigNote,    // BigKat
        BigNote,    // Purple
        Roll,
        BigRoll,
        Balloon,
        DengDeng,
        Buzz, // DonBuzz
        Buzz, // KatBuzz
    };
}

const INoteLook &NoteLookFor(const NoteVisualKind kind) noexcept
{
    const auto index = static_cast<std::size_t>(kind);
    return index < Looks.size() ? Looks[index].get() : NormalNote;
}
