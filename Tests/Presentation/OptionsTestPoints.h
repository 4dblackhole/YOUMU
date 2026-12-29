#pragma once
#include "PhantomCore.h"
#include "Presentation/UiKit.h"

// Places on the options drawer for tests that drive it with the pointer, as a player does.
namespace options_test
{
    // Scrolls the drawer's body (viewport: its "Options.Viewport" scroll view) until node is inside it; +Y is up.
    inline void Reveal(PhantomCore::Visual2DCanvas &canvas, PhantomCore::Visual2DNode &viewport,
                       PhantomCore::Visual2DNode &node)
    {
        constexpr float Margin = 8;
        auto &view = *viewport.GetComponent<PhantomCore::ScrollViewComponent>();
        const auto shown = viewport.BoundsInCanvas();
        const auto bounds = node.BoundsInCanvas();
        // A node below the body needs a larger offset, one above it a smaller one.
        if (const float below = shown.y - bounds.y; below > 0)
            static_cast<void>(view.SetOffset(view.Offset() + below + Margin));
        else if (const float above = bounds.y + bounds.height - (shown.y + shown.height); above > 0)
            static_cast<void>(view.SetOffset(view.Offset() - above - Margin));
        canvas.Update(0);
    }
    // A point on a percent slider's track at ratio of its range; the value text follows the track.
    inline PhantomCore::Point SliderPoint(PhantomCore::Visual2DNode &slider, const float ratio)
    {
        const auto &look = ui_kit::SliderOf(slider).Style();
        const auto bounds = slider.BoundsInCanvas();
        const float track = bounds.width - look.valueWidth - look.valueGap;
        return {bounds.x + look.knobSize.width / 2 + (track - look.knobSize.width) * ratio,
                bounds.y + bounds.height / 2};
    }

    // node and everything under it.
    [[nodiscard]] inline std::size_t CountNodes(const PhantomCore::Visual2DNode &node)
    {
        std::size_t count = 1;
        for (const auto &child : node.Children())
            count += CountNodes(*child);
        return count;
    }
} // namespace options_test
