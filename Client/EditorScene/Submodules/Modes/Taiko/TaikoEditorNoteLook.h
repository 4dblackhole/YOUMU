#pragma once
#include "PhantomCore.h"
#include "Presentation/UiColors.h"
#include "TaikoEditorTool.h"
#include <array>

// How the Taiko editor draws a note, by visual tool ID (a persisted key type, or KatBuzzTool). The mode's note
// art and every Compose view read the same looks.
namespace taiko_note_look
{
    inline constexpr PhantomCore::Color Don{1, .33F, .43F, 1}, Kat{.10F, .76F, .82F, 1}, Gold{.96F, .80F, .29F, 1},
                                        PurpleLane{.65F, .30F, .85F, 1};

    enum class NoteHue
    {
        Don,
        Kat,
        Purple,
        Gold
    };
    struct NoteLook
    {
        int tool;
        NoteHue hue;
        bool big{}, focus{}, buzz{};
    };
    constexpr NoteLook Look(TaikoNoteType type, NoteHue hue, bool big = false, bool focus = false,
                            bool buzz = false) noexcept
    {
        return {static_cast<int>(type), hue, big, focus, buzz};
    }
    inline constexpr std::array NoteLooks{
        Look(TaikoNoteType::Don, NoteHue::Don),
        Look(TaikoNoteType::Kat, NoteHue::Kat),
        Look(TaikoNoteType::BigDon, NoteHue::Don, true),
        Look(TaikoNoteType::BigKat, NoteHue::Kat, true),
        Look(TaikoNoteType::Purple, NoteHue::Purple, true),
        Look(TaikoNoteType::Roll, NoteHue::Gold),
        Look(TaikoNoteType::TickRoll, NoteHue::Gold),
        Look(TaikoNoteType::BigRoll, NoteHue::Gold, true),
        Look(TaikoNoteType::BigTickRoll, NoteHue::Gold, true),
        Look(TaikoNoteType::Balloon, NoteHue::Don, false, true),
        Look(TaikoNoteType::DengDeng, NoteHue::Gold, false, true),
        Look(TaikoNoteType::Buzz, NoteHue::Don, false, false, true),
        NoteLook{KatBuzzTool, NoteHue::Kat, false, false, true}};
    constexpr NoteLook LookOf(int tool) noexcept
    {
        for (const auto &look : NoteLooks)
            if (look.tool == tool)
                return look;
        // An ID no tool makes (a hand-edited YMP) keeps the colour of the IDs around it: 6..10 lie with the rolls.
        const bool amongRolls =
            tool > static_cast<int>(TaikoNoteType::Purple) && tool < static_cast<int>(TaikoNoteType::Roll);
        return {tool, amongRolls ? NoteHue::Gold : NoteHue::Don};
    }
    // The lane colour of a hue: what the grey note art is tinted with, and the long-note bodies of its notes.
    constexpr PhantomCore::Color LaneColor(NoteHue hue) noexcept
    {
        constexpr std::array<PhantomCore::Color, 4> hues{Don, Kat, PurpleLane, Gold};
        return hues[static_cast<std::size_t>(hue)];
    }
    // The body of a long note in the Realtime lane: a balloon or DengDeng takes its hue, every other long note
    // (rolls, buzzes, an ID no tool makes) keeps the roll gold.
    constexpr PhantomCore::Color LongBodyColor(int tool) noexcept
    {
        const auto look = LookOf(tool);
        return look.focus ? LaneColor(look.hue) : Gold;
    }
    // Rolls drawn with the big body.
    constexpr bool IsBigRoll(int keyType) noexcept
    {
        const auto look = LookOf(keyType);
        return look.big && look.hue == NoteHue::Gold;
    }
    constexpr bool IsBig(int keyType) noexcept
    {
        return LookOf(keyType).big;
    }

    // Flat score colours (play's ambient note colours).
    inline constexpr PhantomCore::Color ScoreDon = ui_colors::Rgb(0xF2404A), ScoreKat = ui_colors::Rgb(0x2E94F2),
                                        ScorePurple = ui_colors::Rgb(0xA640E6), ScoreGold = ui_colors::Rgb(0xFFA31F);
    constexpr PhantomCore::Color ScoreColor(int visualTool) noexcept
    {
        constexpr std::array<PhantomCore::Color, 4> hues{ScoreDon, ScoreKat, ScorePurple, ScoreGold};
        return hues[static_cast<std::size_t>(LookOf(visualTool).hue)];
    }
} // namespace taiko_note_look
