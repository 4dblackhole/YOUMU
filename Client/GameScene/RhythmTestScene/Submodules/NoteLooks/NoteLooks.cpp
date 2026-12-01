#include "NoteLooks.h"
#include "BalloonNoteLook.h"
#include "BuzzNoteLook.h"
#include "DengDengNoteLook.h"
#include "RollNoteLook.h"
#include "TintedNoteLook.h"

namespace
{
    constexpr TintedNoteLook NormalNote{&NoteArt::note};
    constexpr TintedNoteLook BigNote{&NoteArt::bigNote};
    constexpr RollNoteLook Roll{&NoteArt::note, &NoteArt::parts};
    constexpr RollNoteLook BigRoll{&NoteArt::bigNote, &NoteArt::bigParts};
    constexpr BuzzNoteLook Buzz;
    constexpr BalloonNoteLook Balloon;
    constexpr DengDengNoteLook DengDeng;
}

const INoteLook &NoteLookFor(const NoteVisualKind kind) noexcept
{
    // style-allow(enum-switch): the one place that maps a kind to its look; the looks hold the behaviour.
    switch (kind)
    {
    case NoteVisualKind::BigDon:
    case NoteVisualKind::BigKat:
    case NoteVisualKind::Purple:
        return BigNote;
    case NoteVisualKind::Roll:
        return Roll;
    case NoteVisualKind::BigRoll:
        return BigRoll;
    case NoteVisualKind::Balloon:
        return Balloon;
    case NoteVisualKind::DengDeng:
        return DengDeng;
    case NoteVisualKind::DonBuzz:
    case NoteVisualKind::KatBuzz:
        return Buzz;
    default:
        return NormalNote; // Unknown, Don and Kat.
    }
}
