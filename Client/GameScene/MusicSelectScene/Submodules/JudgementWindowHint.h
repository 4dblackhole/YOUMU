#pragma once
#include "Judgement/AccuracyRange.h"
#include "PhantomCore.h"
#include "Presentation/LaneKeyBeam.h"
#include "Presentation/UiColors.h"

#include <format>
#include <optional>
#include <string>
#include <utility>

namespace song_select
{
    // A grade's half window as the tooltip writes it: "±", the milliseconds to two decimals without trailing zeros,
    // " ms" (4500 µs is "±4.5 ms", 90000 µs "±90 ms").
    [[nodiscard]] inline std::wstring HalfWindowText(const RhythmDuration halfWindow)
    {
        constexpr double MicrosecondsPerMillisecond = 1000.0;
        const double milliseconds = static_cast<double>(halfWindow.count()) / MicrosecondsPerMillisecond;
        std::wstring number = std::format(L"{:.2f}", milliseconds);
        number.erase(number.find_last_not_of(L'0') + 1);
        if (number.ends_with(L'.'))
            number.pop_back();
        return L"\u00B1" + number + L" ms";
    }

    // Whether the tooltip's dark band text reads on a grade's fill; a darker fill (BAD) takes white text.
    [[nodiscard]] constexpr bool TakesDarkText(const PhantomCore::Color fill) noexcept
    {
        // Rec. 709 luma weights; at or above half the fill counts as light.
        constexpr float Red = 0.2126F, Green = 0.7152F, Blue = 0.0722F, LightLuma = 0.5F;
        return fill.red * Red + fill.green * Green + fill.blue * Blue >= LightLuma;
    }

    // The JudgeLevel cell's tooltip: a band per grade from MAX to BAD, top down, in the grade's colour with its half
    // window at the chart's JudgeLevel. The windows come from the judgement's own scaling (AccuracyRange); a play
    // option's JudgeLevel is not applied.
    [[nodiscard]] inline PhantomCore::TooltipContent JudgementWindowHint(const JudgeLevel level)
    {
        PhantomCore::TooltipContent content;
        for (const JudgementBand &band : AccuracyRange("SongSelect", level).Bands())
        {
            const PhantomCore::Color fill = LaneKeyBeam::GradeColor(band.grade);
            PhantomCore::TooltipBand shown{HalfWindowText(band.halfWindow), fill, std::nullopt};
            if (!TakesDarkText(fill))
                shown.textColor = ui_colors::White;
            content.bands.push_back(std::move(shown));
        }
        return content;
    }
} // namespace song_select
