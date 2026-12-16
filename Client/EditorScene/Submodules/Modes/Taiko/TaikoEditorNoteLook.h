#pragma once
#include "PhantomCore.h"
#include "Presentation/ModePresentation.h"
#include "TaikoEditorTool.h"
#include <array>

// How the Taiko editor draws a note, by visual tool ID (a persisted key type, or KatBuzzTool). The mode's note
// art and every Compose view read the same looks.
namespace taiko_note_look
{
    // A tool's look. `kind` is the note's play visual (TaikoVisual), which names its colour in the mode's
    // presentation data (ModePresentation::noteColors): the editor keeps no colours of its own.
    struct NoteLook
    {
        int tool;
        NoteVisualKind kind;
        bool big{}, focus{}, buzz{};
    };
    constexpr NoteLook Look(TaikoNoteType type, bool big = false, bool focus = false, bool buzz = false,
                            TaikoAction buzzAction = TaikoAction::Don) noexcept
    {
        return {static_cast<int>(type), TaikoVisual(type, buzzAction), big, focus, buzz};
    }
    inline constexpr std::array NoteLooks{
        Look(TaikoNoteType::Don),
        Look(TaikoNoteType::Kat),
        Look(TaikoNoteType::BigDon, true),
        Look(TaikoNoteType::BigKat, true),
        Look(TaikoNoteType::Purple, true),
        Look(TaikoNoteType::Roll),
        Look(TaikoNoteType::TickRoll),
        Look(TaikoNoteType::BigRoll, true),
        Look(TaikoNoteType::BigTickRoll, true),
        Look(TaikoNoteType::Balloon, false, true),
        Look(TaikoNoteType::DengDeng, false, true),
        Look(TaikoNoteType::Buzz, false, false, true),
        NoteLook{KatBuzzTool, TaikoVisual(TaikoNoteType::Buzz, TaikoAction::Kat), false, false, true}};
    constexpr NoteLook LookOf(int tool) noexcept
    {
        for (const auto &look : NoteLooks)
            if (look.tool == tool)
                return look;
        // An ID no tool makes (a hand-edited YMP) keeps the colour of the IDs around it: 6..10 lie with the rolls.
        const bool amongRolls =
            tool > static_cast<int>(TaikoNoteType::Purple) && tool < static_cast<int>(TaikoNoteType::Roll);
        return {tool, amongRolls ? NoteVisualKind::Roll : NoteVisualKind::Don};
    }
    // Rolls drawn with the big body.
    constexpr bool IsBigRoll(int keyType) noexcept
    {
        return LookOf(keyType).kind == NoteVisualKind::BigRoll;
    }
    constexpr bool IsBig(int keyType) noexcept
    {
        return LookOf(keyType).big;
    }

    // Play's ambient note colour of the tool, the same in every view.
    inline PhantomCore::Color ColorOf(int visualTool) noexcept
    {
        return NoteColor(TaikoPresentation.modeId, LookOf(visualTool).kind);
    }
} // namespace taiko_note_look
