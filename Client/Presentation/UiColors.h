#pragma once
#include "PhantomCore.h"

// Shared UI colors. Scene layouts map these tokens to their local roles;
// note/judgement colors remain owned by their gameplay presentation policy.
// One name per meaning: a value two places need has its name here, and one value with two meanings has two names
// (check_colors.py).
namespace ui_colors
{
    constexpr PhantomCore::Color Rgb(unsigned rgb, float alpha = 1)
    {
        return {static_cast<float>((rgb >> 16) & 255) / 255, static_cast<float>((rgb >> 8) & 255) / 255,
                static_cast<float>(rgb & 255) / 255, alpha};
    }
    // colour drawn at opacity (0 to 1) of its own alpha: for fades.
    [[nodiscard]] constexpr PhantomCore::Color Faded(PhantomCore::Color colour, const float opacity) noexcept
    {
        colour.alpha *= opacity;
        return colour;
    }
    // A colour of the rainbow, as bright as it gets: `turn` goes once round it from 0 to 1 (red, yellow, green, cyan,
    // blue, magenta) and on from there. `saturation` is how far it is from white: 1 the full colour, 0 white.
    [[nodiscard]] constexpr PhantomCore::Color FullHue(const float turn) noexcept
    {
        constexpr float Sixths = 6.0F;
        const float around = turn - static_cast<float>(static_cast<long long>(turn));
        const float position = (around < 0 ? around + 1.0F : around) * Sixths;
        const int sixth = static_cast<int>(position) % 6;
        const float rise = position - static_cast<float>(static_cast<int>(position)), fall = 1.0F - rise;
        constexpr int Red = 0, Yellow = 1, Green = 2, Cyan = 3, Blue = 4;
        if (sixth == Red)
            return {1, rise, 0, 1};
        if (sixth == Yellow)
            return {fall, 1, 0, 1};
        if (sixth == Green)
            return {0, 1, rise, 1};
        if (sixth == Cyan)
            return {0, fall, 1, 1};
        if (sixth == Blue)
            return {rise, 0, 1, 1};
        return {1, 0, fall, 1};
    }
    [[nodiscard]] constexpr PhantomCore::Color Hue(const float turn, const float saturation) noexcept
    {
        const PhantomCore::Color full = FullHue(turn);
        return {1 - saturation * (1 - full.red), 1 - saturation * (1 - full.green), 1 - saturation * (1 - full.blue), 1};
    }
    inline constexpr PhantomCore::Color White{1, 1, 1, 1}, Ink{.08F, .28F, .52F, 1}, Error{.75F, .17F, .21F, 1};
    // Nothing drawn: a fill a node needs for its states and does not show.
    inline constexpr PhantomCore::Color Transparent{1, 1, 1, 0};
    inline constexpr auto ClearBackground = Rgb(0xF0F8FF);
    // Redesign palette (UI-02). Cobalt with a hatch texture is the base surface,
    // navy the darkest one, and dawn gold marks selection only.
    namespace theme
    {
        inline constexpr auto Brand = Rgb(0x1F4C99), BrandDeep = Rgb(0x142F5E), BrandText = Rgb(0x1D4590);
        // A brand button that is off: the whole button at 40%, a pale brand plate its white caption still reads on.
        inline constexpr auto BrandOff = Faded(Brand, .4F);
        // A tone lighter than navy: the editor's strip of tools beside the navy one of their sides.
        inline constexpr auto ToolStrip = Rgb(0x24477F);
        inline constexpr auto Sun = Rgb(0xF2B23A);
        // The light plate of an alert and a corner toast, and the warning icon on it: a gold icon on the plate would
        // fall under 3:1 contrast, so it is darker.
        inline constexpr auto NoticePlate = Rgb(0xF0F8FF, .98F), SunOnPlate = Rgb(0xB7790B);
        inline constexpr auto Ink = Rgb(0x16294A), InkSoft = Rgb(0x2A4269), Caption = Rgb(0x4B6184);
        inline constexpr auto Rule = Rgb(0x3F6FA8, .2F), RuleStrong = Rgb(0x3F6FA8, .38F);
        // The pale well an image preview sits in (the editor's BG thumbnail).
        inline constexpr auto ImageWell = Rgb(0xDCE7F5);
        // Light cobalt of the small icons before a song's artist and chart creator.
        inline constexpr auto NameIcon = Rgb(0x5B8FE6);
        // The skin's base colour: opaque for controls, a plate over a chart BG, a sheet under a column.
        inline constexpr auto Surface = Rgb(0xF0F8FF), SurfacePlate = Rgb(0xF0F8FF, .92F);
        inline constexpr auto SurfaceSheet = Rgb(0xF0F8FF, .65F), SheetShadow = Faded(Brand, .22F);
        inline constexpr auto Plot = Rgb(0xFFFFFF, .62F), Grid = Rgb(0xE3EEF8), Axis = Rgb(0x0F2A47);
        inline constexpr auto Chip = Rgb(0xFFFFFF, .8F), Badge = Rgb(0xE6EEFC);
        inline constexpr auto Ok = Rgb(0x17794F), Danger = Rgb(0xB42340), DangerSurface = Rgb(0xFDECEF);
        // Sky blue: the reading line of the difficulty graph, beside the gold of its physical line.
        inline constexpr auto Sky = Rgb(0x1FA9D6);
        // A record's band (UI-02.30). A clear has the colour of the gauge that decided it: Easy and Normal two greens
        // apart, Hard a blue apart from the navy of practice, Lunatic purple. A full combo is yellow. A 100% accuracy
        // is a white band with moving colours (RecordPerfectLamp) inside this edge.
        inline constexpr auto PerfectEdge = Rgb(0x5B8FE6);
        inline constexpr auto ClearedEasy = Rgb(0x0F6B45), ClearedNormal = Rgb(0x2DB56A), ClearedHard = Rgb(0x2E63E6);
        inline constexpr auto ClearedLunatic = Rgb(0x8B45D6), FullCombo = Rgb(0xF5D020);
        // The colours gauges have of their own, on the play's gauge and the result's graph (HpGaugeFillOf): Easy
        // below its clear line, Hard and Lunatic. Easy's green is as bright as the other fills, brighter than the
        // green of an Easy clear's band.
        inline constexpr auto EasyGauge = Rgb(0x1E9E57), HardGauge = Rgb(0xD92B3A), LunaticGauge = Rgb(0x8B45D6);
        inline constexpr auto Curve = Rgb(0x3570C8), ClearLine = Rgb(0x33598A);
        inline constexpr auto Letterbox = Rgb(0x04070D);
        // Light controls on a panel: a white field at rest, full white under the pointer, off, its 2px underline,
        // and the pale blue a light control turns while it is pressed.
        inline constexpr auto Field = Rgb(0xFFFFFF, .74F), FieldHover = Rgb(0xFFFFFF);
        inline constexpr auto FieldDisabled = Rgb(0xFFFFFF, .4F), FieldLine = Rgb(0xB5CFF5);
        inline constexpr auto PalePressed = Rgb(0xE6EEFC);
        // The resting face of a pale blue button on a white card.
        inline constexpr auto PaleFace = Rgb(0xE6EEFC);
        // A modal window over the dimmed screen, the chosen row of its lists and the spark beside its title.
        inline constexpr auto ModalSurface = Rgb(0xF0F8FF, .98F), RowChosen = Rgb(0xDCE9FB);
        inline constexpr auto Sparkle = Rgb(0x5B8FE6);
        // The sheet a list of such a window lies on.
        inline constexpr auto ListSheet = Rgb(0xFFFFFF, .8F);
        // The editor: the strip behind rulers and graph heads, its panels, a read-only field of its dialogs, the
        // track of a switch that is off and the chip of a delay in the timing graph.
        inline constexpr auto EditorStrip = Rgb(0xEAF1FA), EditorPanel = Rgb(0xF4F8FD);
        inline constexpr auto EditorField = Rgb(0xEAF1FA), SwitchOff = Rgb(0x0F2A47, .2F);
        inline constexpr auto DelayChip = Rgb(0xB7790B);
        // The lane of a score drawn on a dark ground, the sections a negative delay removes and a highlighted one.
        inline constexpr auto ScoreLane = Rgb(0x141A2C), Cut = Rgb(0xE5484D), Highlight = Rgb(0xF29A1E);
        // The thin dark rim of a judgement mark, so a white one stays visible.
        inline constexpr auto MarkRim = Rgb(0x0F2A47, .25F);
    } // namespace theme
    namespace sky
    {
        inline constexpr PhantomCore::Color Background{.918F, .965F, 1, 1}, Surface{.976F, .992F, 1, .98F};
        inline constexpr PhantomCore::Color Accent{.310F, .624F, .878F, 1}, AccentHover{.365F, .690F, .930F, 1};
        inline constexpr PhantomCore::Color Border{.569F, .769F, .890F, 1}, PaleBorder{.725F, .851F, .929F, 1};
        inline constexpr PhantomCore::Color Pale{.937F, .973F, .996F, 1}, Viewport{.933F, .973F, .992F, .62F};
        inline constexpr PhantomCore::Color Focus{.906F, .965F, 1, 1}, Row{.929F, .973F, .996F, 1};
        inline constexpr PhantomCore::Color Ink{.157F, .325F, .455F, 1}, Muted{.290F, .471F, .592F, 1};
        inline constexpr PhantomCore::Color SoftText{.455F, .659F, .784F, 1}, Disabled{.70F, .78F, .84F, .55F};
    } // namespace sky
    namespace logo
    {
        inline constexpr PhantomCore::Color Selected{.22F, .56F, .88F, .94F}, SelectedHover{.30F, .66F, .96F, 1};
        inline constexpr PhantomCore::Color SelectedPressed{.12F, .39F, .72F, 1}, SelectedDisabled{.20F, .35F, .52F, .55F};
        inline constexpr PhantomCore::Color Button{.78F, .89F, .98F, .88F}, Pressed{.20F, .48F, .78F, 1};
        inline constexpr PhantomCore::Color Disabled{.55F, .64F, .72F, .50F};
    } // namespace logo
    namespace options
    {
        // Reuse the existing sky border shade as a stronger panel surface.
        inline constexpr auto Background = sky::PaleBorder;
        inline constexpr auto Field = sky::Pale, Hover = sky::Focus, Pressed = sky::Accent;
        inline constexpr auto Disabled = sky::Disabled, Label = sky::Ink;
    } // namespace options
    namespace editor
    {
        inline constexpr PhantomCore::Color Background{.914F, .961F, 1, 1}, Paper{.973F, .988F, 1, 1};
        inline constexpr PhantomCore::Color Ink{.17F, .34F, .47F, 1}, Accent{.31F, .62F, .88F, 1}, Pale{.82F, .91F, .96F, 1};
    } // namespace editor
    namespace result
    {
        inline constexpr auto Banner = Rgb(0x4B7897);
        inline constexpr auto Ink = Rgb(0x285374), Muted = Rgb(0x5783A0), Accent = Rgb(0x4F9FDF);
        inline constexpr auto Surface = Rgb(0xF9FDFF), Plot = Rgb(0xEAF6FF), Keyline = Rgb(0xBEDFF3);
        // The words in place of a graph without data.
        inline constexpr auto EmptyText = Rgb(0x5B7194);
    } // namespace result
    // The judgement counts the beam colours (LaneKeyBeam::GradeColor) do not cover, on the play and the result.
    namespace judgement
    {
        inline constexpr auto Ok = Rgb(0x4F9FDF), Miss = Rgb(0x829AB3), Poor = Rgb(0xFF3A26);
    } // namespace judgement
    namespace pause
    {
        inline constexpr auto Ink = result::Ink, Surface = result::Surface, Focus = result::Accent;
        inline constexpr auto Keyline = result::Keyline, Selector = result::Plot;
        inline constexpr auto Hover = sky::AccentHover, Pressed = sky::Ink, Disabled = sky::Disabled;
    } // namespace pause
} // namespace ui_colors
