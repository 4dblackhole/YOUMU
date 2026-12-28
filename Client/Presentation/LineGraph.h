#pragma once
#include "PhantomCore.h"
#include <span>
#include <vector>

// A line drawn as rectangles, one column of the plot after another. However many points a line has, it takes one
// rectangle for each columnWidth of the plot, and no two of them share a pixel, so a see-through one has one shade.
namespace line_graph
{
    // The lowest and the highest the line gets between left and right.
    struct Column
    {
        float left{};
        float right{};
        float low{};
        float high{};
    };
    // The columns of the line through `points`, which do not go back in x and are at least one. The line is at least one
    // column wide where the plot, which ends at plotRight, has the room.
    [[nodiscard]] std::vector<Column> ColumnsOf(std::span<const PhantomCore::Point> points, float columnWidth,
                                                float plotRight);
    // The rectangle of a column of a line this thick, kept inside plot.
    [[nodiscard]] PhantomCore::Rect LineIn(const Column &column, float thickness, PhantomCore::Rect plot) noexcept;
} // namespace line_graph
