#pragma once
#include "Judgement/AccuracyRange.h"
#include "PhantomCore.h"
#include "Presentation/DisplayText.h"
#include "Presentation/LaneKeyBeam.h"
#include "Presentation/UiColors.h"

#include <format>
#include <string>

namespace song_select
{
    // A grade's half window as the tooltip writes it: "±", the milliseconds rounded half up to two decimals without
    // trailing zeros, the milliseconds suffix (4500 µs is "±4.5 ms", 140625 µs "±140.63 ms", 90000 µs "±90 ms"). It
    // rounds in whole numbers: formatting a double would round an exact half to even (140.625 to 140.62).
    [[nodiscard]] inline std::wstring HalfWindowText(const RhythmDuration halfWindow, const std::wstring_view suffix)
    {
        constexpr RhythmDuration::rep MicrosecondsPerHundredth = 10, HundredthsPerMillisecond = 100;
        // Half windows are never negative.
        const RhythmDuration::rep hundredths =
            (halfWindow.count() + MicrosecondsPerHundredth / 2) / MicrosecondsPerHundredth;
        std::wstring number = std::format(L"{}.{:02}", hundredths / HundredthsPerMillisecond,
                                          hundredths % HundredthsPerMillisecond);
        number.erase(number.find_last_not_of(L'0') + 1);
        if (number.ends_with(L'.'))
            number.pop_back();
        return std::wstring(display_text::PlusMinus) + number + std::wstring(suffix);
    }

    // Whether dark text reads on a grade's fill; a darker fill (BAD) takes white text.
    [[nodiscard]] constexpr bool TakesDarkText(const PhantomCore::Color fill) noexcept
    {
        // Rec. 709 luma weights; at or above half the fill counts as light.
        constexpr float Red = 0.2126F, Green = 0.7152F, Blue = 0.0722F, LightLuma = 0.5F;
        return fill.red * Red + fill.green * Green + fill.blue * Blue >= LightLuma;
    }

    // The JudgeLevel cell's tooltip: a band per grade from MAX to BAD, top down, in the grade's colour with its half
    // window at the chart's JudgeLevel. The windows come from the judgement's own scaling (AccuracyRange) of the
    // default level-50 windows; a play option's JudgeLevel is not applied. Every band names its text colour (dark ink
    // or white), so the look does not hang on the tooltip style's band colour.
    // millisecondsSuffix: the text table's display_text::MillisecondsSuffixKey.
    [[nodiscard]] inline PhantomCore::TooltipContent JudgementWindowHint(const JudgeLevel level,
                                                                         const std::wstring_view millisecondsSuffix)
    {
        PhantomCore::TooltipContent content;
        for (const JudgementBand &band : AccuracyRange("SongSelect", level).Bands())
        {
            const PhantomCore::Color fill = LaneKeyBeam::GradeColor(band.grade);
            const PhantomCore::Color text = TakesDarkText(fill) ? ui_colors::theme::Ink : ui_colors::White;
            content.bands.push_back({HalfWindowText(band.halfWindow, millisecondsSuffix), fill, text});
        }
        return content;
    }
} // namespace song_select
