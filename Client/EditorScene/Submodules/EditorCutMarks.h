#pragma once
#include "Editing/IEditorDocument.h"
#include "EditorTimeAxis.h"
#include "PhantomCore.h"
#include "Presentation/UiColors.h"
#include <algorithm>

// The sections a negative delay removes (from the directive's new time up to its former time), marked the same way on
// every time axis that shows them: a red wash, diagonal hatching from the top down, and a red line at each end. The
// common time axis and a mode's realtime lane both draw them through MarkCuts, each with its own box function.
namespace editor_cut_marks
{
    inline constexpr PhantomCore::Color Wash = ui_colors::Faded(ui_colors::theme::Cut, .16F), Hatch = ui_colors::Faded(ui_colors::theme::Cut, .45F);
    inline constexpr PhantomCore::Color Edge = ui_colors::theme::Cut;
    // The hatching's stripes repeat every StripeGap along the axis and are drawn as steps StepHeight high.
    inline constexpr float StripeGap = 10, StepHeight = 3, StepWidth = 1.5F, EdgeWidth = 2;

    // Marks the document's cuts on axis between left and right, from top to bottom; the hatching reaches hatchHeight
    // down from top (no lower than bottom). box draws one filled rectangle: void(PhantomCore::Rect, PhantomCore::Color).
    template <class Box>
    void MarkCuts(const IEditorDocument &document, const EditorTimeAxis &axis, const float left, const float right,
                  const float top, const float bottom, const float hatchHeight, Box &&box)
    {
        const auto &timeline = document.Timeline();
        const float hatched = std::min(hatchHeight, bottom - top);
        for (const auto &directive : document.Timing())
        {
            const bool cut = directive.type == TimingDirectiveType::DelayMilliseconds && directive.value < 0;
            if (!cut || !timeline.IsPositionActive(directive.position))
                continue;
            const auto begin = timeline.Compile(directive.position);
            const auto end = begin + Microseconds(-directive.value);
            const float x0 = std::max(left, axis.X(begin)), x1 = std::min(right, axis.X(end));
            if (x1 <= x0)
                continue;
            box(PhantomCore::Rect{x0, top, x1 - x0, bottom - top}, Wash);
            for (float start = x0 - hatched; start < x1; start += StripeGap)
                for (float d = 0; d < hatched; d += StepHeight)
                {
                    const float x = start + d;
                    if (x >= x0 && x < x1)
                        box(PhantomCore::Rect{x, top + hatched - d - StepHeight, StepWidth, StepHeight}, Hatch);
                }
            for (const float x : {axis.X(begin), axis.X(end)})
                box(PhantomCore::Rect{x - EdgeWidth * .5F, top, EdgeWidth, bottom - top}, Edge);
        }
    }
} // namespace editor_cut_marks
