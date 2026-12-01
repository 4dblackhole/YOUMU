#pragma once
#include "Taiko/Submodules/TaikoInputBinding.h"
#include "Mode/Submodules/NoteVisualKind.h"
#include <optional>
#include <array>
#include <string_view>

enum class TaikoNoteType : int
{
    Don = 1,
    Kat = 2,
    BigDon = 3,
    BigKat = 4,
    Purple = 5,
    Roll = 11,
    TickRoll = 12,
    BigRoll = 13,
    BigTickRoll = 14,
    Balloon = 15,
    DengDeng = 16,
    Buzz = 17,
};

enum class TaikoPatternAction : int
{
    Down = 0,
    LongNoteStart = 1,
    LongNoteEnd = 2,
};

class ITaikoNoteKind;

// Each type's behaviour (TaikoNoteKinds.h); the kinds live for the whole process.
[[nodiscard]] const ITaikoNoteKind &TaikoDonKind() noexcept;
[[nodiscard]] const ITaikoNoteKind &TaikoKatKind() noexcept;
[[nodiscard]] const ITaikoNoteKind &TaikoBigDonKind() noexcept;
[[nodiscard]] const ITaikoNoteKind &TaikoBigKatKind() noexcept;
[[nodiscard]] const ITaikoNoteKind &TaikoPurpleKind() noexcept;
[[nodiscard]] const ITaikoNoteKind &TaikoRollKind() noexcept;
[[nodiscard]] const ITaikoNoteKind &TaikoTickRollKind() noexcept;
[[nodiscard]] const ITaikoNoteKind &TaikoBalloonKind() noexcept;
[[nodiscard]] const ITaikoNoteKind &TaikoDengDengKind() noexcept;
[[nodiscard]] const ITaikoNoteKind &TaikoBuzzKind() noexcept;

struct TaikoNoteDefinition
{
    TaikoNoteType type;
    NoteVisualKind visual;
    bool longNote;
    const ITaikoNoteKind &(*kind)() noexcept;
};

inline constexpr std::array TaikoNoteDefinitions{
    TaikoNoteDefinition{TaikoNoteType::Don, NoteVisualKind::Don, false, &TaikoDonKind},
    TaikoNoteDefinition{TaikoNoteType::Kat, NoteVisualKind::Kat, false, &TaikoKatKind},
    TaikoNoteDefinition{TaikoNoteType::BigDon, NoteVisualKind::BigDon, false, &TaikoBigDonKind},
    TaikoNoteDefinition{TaikoNoteType::BigKat, NoteVisualKind::BigKat, false, &TaikoBigKatKind},
    TaikoNoteDefinition{TaikoNoteType::Purple, NoteVisualKind::Purple, false, &TaikoPurpleKind},
    TaikoNoteDefinition{TaikoNoteType::Roll, NoteVisualKind::Roll, true, &TaikoRollKind},
    TaikoNoteDefinition{TaikoNoteType::TickRoll, NoteVisualKind::Roll, true, &TaikoTickRollKind},
    TaikoNoteDefinition{TaikoNoteType::BigRoll, NoteVisualKind::BigRoll, true, &TaikoRollKind},
    TaikoNoteDefinition{TaikoNoteType::BigTickRoll, NoteVisualKind::BigRoll, true, &TaikoTickRollKind},
    TaikoNoteDefinition{TaikoNoteType::Balloon, NoteVisualKind::Balloon, true, &TaikoBalloonKind},
    TaikoNoteDefinition{TaikoNoteType::DengDeng, NoteVisualKind::DengDeng, true, &TaikoDengDengKind},
    TaikoNoteDefinition{TaikoNoteType::Buzz, NoteVisualKind::DonBuzz, true, &TaikoBuzzKind},
};

[[nodiscard]] constexpr const TaikoNoteDefinition *FindTaikoNote(int persistedId) noexcept
{
    for (const auto &definition : TaikoNoteDefinitions)
        if (static_cast<int>(definition.type) == persistedId)
            return &definition;
    return nullptr;
}

[[nodiscard]] constexpr NoteVisualKind TaikoVisual(
    TaikoNoteType type, TaikoAction buzzAction = TaikoAction::Don) noexcept
{
    if (type == TaikoNoteType::Buzz && buzzAction == TaikoAction::Kat)
        return NoteVisualKind::KatBuzz;
    const auto *definition = FindTaikoNote(static_cast<int>(type));
    return definition ? definition->visual : NoteVisualKind::Unknown;
}
