#pragma once
#include <algorithm>
#include <cstdint>
#include <span>

namespace taiko_editor_layout
{
    // The score view lays four measures per row; the row count follows the area's height.
    inline constexpr int MeasuresPerRow = 4;

    // The first measure of the score row holding a measure. Rows start at measure 0 and at each YMP system
    // break (---, sorted next-measure numbers), then every MeasuresPerRow measures.
    inline std::int64_t ScoreRowStart(std::span<const std::int64_t> breaks, std::int64_t measure)
    {
        const auto after = std::ranges::upper_bound(breaks, measure);
        const std::int64_t start = after == breaks.begin() ? 0 : std::max<std::int64_t>(0, *std::prev(after));
        return start + (measure - start) / MeasuresPerRow * MeasuresPerRow;
    }

    // The first measure of the row after the one starting at rowStart.
    inline std::int64_t NextScoreRowStart(std::span<const std::int64_t> breaks, std::int64_t rowStart)
    {
        const auto next = std::ranges::upper_bound(breaks, rowStart);
        const std::int64_t full = rowStart + MeasuresPerRow;
        return next == breaks.end() ? full : std::min(full, *next);
    }

    // The rows of the measures between two row starts (the last one shorter when the length is not a multiple).
    [[nodiscard]] constexpr std::int64_t ScoreRowsIn(const std::int64_t measures) noexcept
    {
        return (measures + MeasuresPerRow - 1) / MeasuresPerRow;
    }

    // The number of the score row holding a measure, the first row 0. One step per system break, not per row.
    inline std::int64_t ScoreRowIndex(std::span<const std::int64_t> breaks, const std::int64_t measure)
    {
        std::int64_t rows = 0, start = 0;
        for (const std::int64_t next : breaks)
        {
            if (next > measure)
                break;
            if (next <= start)
                continue;
            rows += ScoreRowsIn(next - start);
            start = next;
        }
        return rows + (measure - start) / MeasuresPerRow;
    }

    // The first measure of score row `row` (ScoreRowIndex's inverse).
    inline std::int64_t ScoreRowMeasure(std::span<const std::int64_t> breaks, std::int64_t row)
    {
        std::int64_t start = 0;
        for (const std::int64_t next : breaks)
        {
            if (next <= start)
                continue;
            const std::int64_t rows = ScoreRowsIn(next - start);
            if (row < rows)
                break;
            row -= rows;
            start = next;
        }
        return start + row * MeasuresPerRow;
    }
} // namespace taiko_editor_layout
