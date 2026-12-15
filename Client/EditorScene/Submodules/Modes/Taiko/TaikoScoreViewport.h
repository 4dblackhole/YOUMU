#pragma once
#include "PhantomCore.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

// The score view's sizes at 100% and the part of the score in view. Content units are the score's pixels at 100%
// from its top-left; the content is as wide as the score's area. A row is the measure numbers' band, the lane band
// and the gap under it.
namespace taiko_score
{
    inline constexpr float PadX = 12, PadY = 10, LaneHeight = 34, RowGap = 12, EndLineWidth = 4;
    // The measure numbers: their band and size, and the smallest size they keep on screen when the score shrinks.
    inline constexpr float NumberHeight = 16, NumberSize = 13, NumberMinimum = 12;
    // The note radii over half the lane, ordinary and big (the taiko wiki's scores).
    inline constexpr float NormalShare = .74F, BigShare = 1.02F;
    inline constexpr std::array<float, 6> Zooms{.5F, .75F, 1, 1.5F, 2, 3};
    inline constexpr std::size_t DefaultZoom = 2;

    // A row's heights at a zoom. Under 100% the numbers grow back to NumberMinimum on screen and their band with them.
    struct RowGeometry
    {
        float numberSize{}, numberHeight{}, pitch{};
    };
    [[nodiscard]] inline RowGeometry RowsAt(const float zoom) noexcept
    {
        const float size = std::max(NumberSize, NumberMinimum / zoom);
        const float band = std::max(NumberHeight, std::ceil(size + 3));
        return {size, band, band + LaneHeight + RowGap};
    }
    // The content's height with rows rows.
    [[nodiscard]] inline double ContentHeight(const std::int64_t rows, const RowGeometry &geometry) noexcept
    {
        return PadY * 2.0 + static_cast<double>(rows) * geometry.pitch - RowGap;
    }
    // Where row `row` starts, from the content's top.
    [[nodiscard]] inline double RowTop(const std::int64_t row, const RowGeometry &geometry) noexcept
    {
        return PadY + static_cast<double>(row) * geometry.pitch;
    }

    // The part of the score in view: the zoom step and the content point at the view's top-left. A value the score view
    // keeps while the editor is open; the editor does not save it.
    struct Viewport
    {
        std::size_t zoom{DefaultZoom};
        double x{}, y{};

        [[nodiscard]] float Zoom() const noexcept { return Zooms[zoom]; }
        // Keeps the view on the content (view: the area on screen). A score narrower than the view stands in its
        // middle.
        void Clamp(const PhantomCore::Size view, const double contentHeight) noexcept
        {
            const double zoomed = Zoom(), width = view.width / zoomed, height = view.height / zoomed;
            y = std::clamp(y, 0.0, std::max(0.0, contentHeight - height));
            x = width > view.width ? (view.width - width) * .5 : std::clamp(x, 0.0, view.width - width);
        }
        // One zoom step in direction (+1 larger); anchor, from the view's top-left on screen, keeps showing the same
        // point of the score. False at either end. The caller clamps after it.
        bool ZoomBy(const int direction, const PhantomCore::Point anchor) noexcept
        {
            const auto last = static_cast<std::ptrdiff_t>(Zooms.size() - 1);
            const auto next = static_cast<std::size_t>(
                std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(zoom) + direction, 0, last));
            if (next == zoom)
                return false;
            const double from = Zoom(), to = Zooms[next];
            // The anchor's place counted in rows: the pitch changes with the numbers' band.
            const double row = (y + anchor.y / from - PadY) / RowsAt(Zooms[zoom]).pitch;
            x += anchor.x / from - anchor.x / to;
            y = PadY + row * RowsAt(Zooms[next]).pitch - anchor.y / to;
            zoom = next;
            return true;
        }
        // Moves the content with the pointer by delta on screen. The caller clamps after it.
        void Pan(const PhantomCore::Point delta) noexcept
        {
            x -= delta.x / Zoom();
            y -= delta.y / Zoom();
        }
    };

    // When the view goes to the cursor's row (ChartEditor.md, Score). The score view keeps one and asks it at each draw.
    struct RowFollow
    {
        // The cursor's row at the last draw, and the user's seeks counted then (IEditorContext::Seeks).
        std::optional<std::int64_t> row;
        std::uint64_t seeks{};
        // A press on the score moved the cursor: the next draw keeps the view.
        bool hold{};

        // Whether to show `current` now. inView(row, whole): whether that row is in view, wholly or at all.
        template <class InView> [[nodiscard]] bool Reveal(const std::int64_t current, const std::uint64_t seeksNow,
                                                          const InView &inView)
        {
            const std::optional<std::int64_t> last = std::exchange(row, current);
            const bool sought = std::exchange(seeks, seeksNow) != seeksNow;
            if (std::exchange(hold, false))
                return false;
            // Opening, and any move of the user's: the cursor's row unless it is wholly in view.
            if (!last || sought)
                return !inView(current, true);
            // Playback: the next row only while the row it left was in view. A view moved elsewhere stays.
            if (current == *last || !inView(*last, false))
                return false;
            return !inView(current, true);
        }
    };
} // namespace taiko_score
