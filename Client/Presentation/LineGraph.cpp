#include "Presentation/LineGraph.h"
#include <algorithm>
#include <cmath>
#include <cstddef>

using namespace PhantomCore;

namespace line_graph
{
    std::vector<Column> ColumnsOf(const std::span<const Point> points, const float columnWidth, const float plotRight)
    {
        const float left = points.front().x;
        const float right = std::max(points.back().x, std::min(left + columnWidth, plotRight));
        const auto count = static_cast<std::size_t>(std::max(1.0F, std::ceil((right - left) / columnWidth)));
        const auto edge = [&](const std::size_t column) {
            return std::min(left + static_cast<float>(column) * columnWidth, right);
        };
        std::vector<Column> columns;
        columns.reserve(count);
        std::size_t next = 1; // The first point past the column's left edge.
        float entered = points.front().y;
        for (std::size_t column = 0; column < count; ++column)
        {
            const float from = edge(column), to = edge(column + 1);
            if (to <= from)
                continue;
            float low = entered, high = entered;
            for (; next < points.size() && points[next].x <= to; ++next)
            {
                low = std::min(low, points[next].y);
                high = std::max(high, points[next].y);
                entered = points[next].y;
            }
            if (next < points.size())
            {
                const Point &before = points[next - 1], &after = points[next];
                entered = before.y + (after.y - before.y) * (to - before.x) / (after.x - before.x);
                low = std::min(low, entered);
                high = std::max(high, entered);
            }
            columns.push_back({from, to, low, high});
        }
        return columns;
    }

    Rect LineIn(const Column &column, const float thickness, const Rect plot) noexcept
    {
        const float top = plot.y + plot.height;
        const float bottom = std::clamp(column.low, plot.y, top - thickness);
        const float height = std::min(std::max(column.high - column.low, thickness), top - bottom);
        return {column.left, bottom, column.right - column.left, height};
    }
} // namespace line_graph
