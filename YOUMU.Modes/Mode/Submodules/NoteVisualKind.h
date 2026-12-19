#pragma once
#include <cstddef>
#include <cstdint>

// Semantic appearance; Client alone maps these values to skin images.
enum class NoteVisualKind : std::uint8_t
{
    Unknown,
    Don,
    Kat,
    BigDon,
    BigKat,
    Purple,
    Roll,
    BigRoll,
    Balloon,
    DengDeng,
    DonBuzz,
    KatBuzz
};
// Tables indexed by the kind have this many entries, in the order above.
inline constexpr std::size_t NoteVisualKindCount = static_cast<std::size_t>(NoteVisualKind::KatBuzz) + 1;
