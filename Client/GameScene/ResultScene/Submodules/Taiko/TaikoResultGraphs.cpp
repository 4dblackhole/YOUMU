#include "TaikoResultGraphs.h"
#include "Judgement/AccuracyRange.h"
#include "Presentation/HpGaugeColors.h"
#include "TaikoResultLayout.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
using namespace PhantomCore;

namespace taiko_result_ui
{

    namespace
    {
        constexpr std::size_t GradeCount = AccuracyRange::BandCount;
        struct HistogramBin
        {
            std::array<std::size_t, GradeCount + 1> grades{};
            std::size_t total{};
        };
        using HistogramBins = std::map<std::int64_t, HistogramBin>;

        std::size_t GraphColorIndex(JudgementGrade grade) noexcept
        {
            const auto index = static_cast<std::size_t>(grade);
            return index < GradeCount ? index : GradeCount;
        }

        Color GraphColor(std::size_t index) noexcept
        {
            return index < GradeCount ? layout::Markers[index] : layout::Markers[6];
        }

        std::int64_t HistogramMillisecond(RhythmDuration error) noexcept
        {
            // Round symmetrically around zero without overflowing the us value
            // or losing its sub-millisecond precision in a floating conversion.
            const auto remainder = error.count() % 1000;
            return error.count() / 1000 + (remainder >= 500 ? 1 : remainder <= -500 ? -1 : 0);
        }

        void AppendHistogram(GraphData &data, const HistogramBins &bins, Rect histogram, float minimumBarWidth)
        {
            if (data.maximumBinCount == 0)
                return;
            const double binWidth = histogram.width / (2 * data.halfRangeMilliseconds);
            // Widen only the footprint at subpixel scales, never the 1ms
            // aggregation interval or its total. Keep edge bins inside the plot.
            const double barWidth = std::min<double>(histogram.width, std::max<double>(binWidth * .9, minimumBarWidth));
            const double inversePeak = 1.0 / static_cast<double>(data.maximumBinCount);
            for (const auto &[millisecond, bin] : bins)
            {
                const double center =
                    (static_cast<double>(millisecond) / data.halfRangeMilliseconds + 1) * .5 * histogram.width;
                const auto left =
                    static_cast<float>(std::clamp(center - barWidth / 2, 0.0, histogram.width - barWidth));
                std::size_t cumulativeCount{};
                // Preserve every recorded grade, including mixed judgement
                // windows in one bin. Peak scaling uses the whole bin total.
                for (std::size_t grade = 0; grade < bin.grades.size(); ++grade)
                {
                    const auto count = bin.grades[grade];
                    if (count == 0)
                        continue;
                    const double bottom = static_cast<double>(cumulativeCount) * inversePeak;
                    cumulativeCount += count;
                    const double top = static_cast<double>(cumulativeCount) * inversePeak;
                    data.rectangles.push_back(
                        {{histogram.x + left, histogram.y + static_cast<float>(histogram.height * bottom),
                          static_cast<float>(barWidth), static_cast<float>(histogram.height * (top - bottom))},
                         GraphColor(grade),
                         0});
                }
            }
        }

        constexpr float HpLineThickness = 2;
        // How much of the gauge's colour the wash under its curve has.
        constexpr float HpWashOpacity = 0.16F;

        // The recorded HP as a line through the plot, left to right: from where the gauge starts at the first time to
        // where it stopped counting.
        std::vector<Point> HpLine(const PlayResultSummary &result, const Rect plot)
        {
            const auto firstControl = std::ranges::find_if(result.controls, [](const auto &control)
                { return control.pauseMenuShown || control.type == PlayControlType::Rewind; });
            const double stopped = static_cast<double>((firstControl == result.controls.end()
                ? result.endTime : firstControl->from).count());
            double first = std::min(static_cast<double>(result.initialTime.count()), stopped);
            double last = std::max(static_cast<double>(result.endTime.count()), stopped);
            for (const auto &point : *result.hpHistory)
            {
                first = std::min(first, static_cast<double>(point.time.count()));
                last = std::max(last, static_cast<double>(point.time.count()));
            }
            last = std::max(first + 1'000.0, last);
            const auto position = [&](double time, double percent)
            {
                return Point{plot.x + static_cast<float>(std::clamp((time - first) / (last - first), 0.0, 1.0)) * plot.width,
                             plot.y + static_cast<float>(std::clamp(percent / 100.0, 0.0, 1.0)) * plot.height};
            };
            const HpGaugeState *const judged = result.JudgedHp();
            double percent = judged == nullptr ? 0.0 : HpStartPercentOf(judged->kind);
            std::vector<Point> line{position(first, percent)};
            line.reserve(result.hpHistory->size() + 2);
            for (const auto &point : *result.hpHistory)
            {
                if (!std::isfinite(point.percent) || static_cast<double>(point.time.count()) > stopped)
                    continue;
                const auto next = position(static_cast<double>(point.time.count()), point.percent);
                if (next.x < line.back().x)
                    continue;
                line.push_back(next);
                percent = point.percent;
            }
            line.push_back(position(stopped, percent));
            return line;
        }
    } // namespace
    std::vector<RectanglePrimitive> BuildHpCurve(const PlayResultSummary &result, Rect plot, const float columnWidth)
    {
        std::vector<RectanglePrimitive> rectangles;
        const HpGaugeState *const judged = result.JudgedHp();
        if (!result.hpHistory || judged == nullptr || !judged->applicable)
            return rectangles;
        // The curve has its gauge's colour, over a light wash of it.
        const Color curve = HpGaugeColor(judged->kind), wash = ui_colors::Faded(curve, HpWashOpacity);
        if (plot.width <= 0 || plot.height <= 0)
            return rectangles;
        const auto line = HpLine(result, plot);
        // One column of the plot after another, each as wide as a pixel: its wash under its part of the line. No two
        // columns share a pixel, so the see-through wash has one shade however often the HP changed inside it.
        const float thickness = std::min(HpLineThickness, plot.height);
        const float left = line.front().x, right = std::max(line.back().x, std::min(left + columnWidth, plot.x + plot.width));
        const auto columns = static_cast<std::size_t>(std::max(1.0F, std::ceil((right - left) / columnWidth)));
        const auto edge = [&](const std::size_t column)
        { return std::min(left + static_cast<float>(column) * columnWidth, right); };
        rectangles.reserve(columns * 2);
        std::size_t next = 1; // The first point past the column's left edge.
        float entered = line.front().y;
        for (std::size_t column = 0; column < columns; ++column)
        {
            const float from = edge(column), to = edge(column + 1);
            if (to <= from)
                continue;
            float low = entered, high = entered;
            for (; next < line.size() && line[next].x <= to; ++next)
            {
                low = std::min(low, line[next].y);
                high = std::max(high, line[next].y);
                entered = line[next].y;
            }
            if (next < line.size())
            {
                const Point &before = line[next - 1], &after = line[next];
                entered = before.y + (after.y - before.y) * (to - before.x) / (after.x - before.x);
                low = std::min(low, entered);
                high = std::max(high, entered);
            }
            const float bottom = std::clamp(low, plot.y, plot.y + plot.height - thickness);
            // A light wash under the line reads the area without hiding the grid.
            if (bottom > plot.y)
                rectangles.push_back({{from, plot.y, to - from, bottom - plot.y}, wash, 0});
            const float height = std::min(std::max(high - low, thickness), plot.y + plot.height - bottom);
            rectangles.push_back({{from, bottom, to - from, height}, curve, 0});
        }
        return rectangles;
    }

    GraphData BuildGraphs(const TaikoPlayResult &result, Rect scatter, Rect histogram,
                          float minimumBarWidth)
    {
        GraphData data;
        auto first = result.summary.initialTime;
        auto last = result.summary.endTime;
        for (const auto &sample : result.timingErrors)
        {
            first = std::min(first, sample.inputTime);
            last = std::max(last, sample.inputTime);
            data.halfRangeMilliseconds =
                std::max(data.halfRangeMilliseconds, std::abs(static_cast<double>(sample.error.count()) / 1000));
        }
        data.halfRangeMilliseconds = std::ceil(data.halfRangeMilliseconds / 10) * 10;
        data.startSeconds = static_cast<double>(first.count()) / 1'000'000;
        data.endSeconds = std::max(data.startSeconds + .001, static_cast<double>(last.count()) / 1'000'000);
        const Color grid = ui_colors::theme::Axis;
        data.rectangles.reserve(result.timingErrors.size() + 50);
        // The view owns decorative backgrounds/grid. These zero references
        // are part of interpreting the data range, followed by points/bins.
        data.rectangles.push_back({{scatter.x, scatter.y + scatter.height / 2 - .5F, scatter.width, 1}, grid, 0});
        data.rectangles.push_back({{histogram.x + histogram.width / 2 - .5F, histogram.y, 1, histogram.height}, grid, 0});
        // Store occupied 1ms bins only, so an outlier never allocates a dense
        // array proportional to the entire displayed error range.
        HistogramBins bins;
        for (const auto &sample : result.timingErrors)
        {
            const double seconds = static_cast<double>(sample.inputTime.count()) / 1'000'000;
            const double error = static_cast<double>(sample.error.count()) / 1000;
            const float x = static_cast<float>((seconds - data.startSeconds) / (data.endSeconds - data.startSeconds));
            const float y = static_cast<float>((error / data.halfRangeMilliseconds + 1) / 2);
            const auto gradeIndex = GraphColorIndex(sample.grade);
            const auto color = GraphColor(gradeIndex);
            data.rectangles.push_back(
                {{scatter.x + x * (scatter.width - 4), scatter.y + y * (scatter.height - 4), 4, 4}, color, 2});
            auto &bin = bins[HistogramMillisecond(sample.error)];
            ++bin.grades[gradeIndex];
            data.maximumBinCount = std::max(data.maximumBinCount, ++bin.total);
        }
        AppendHistogram(data, bins, histogram, minimumBarWidth);
        return data;
    }
} // namespace taiko_result_ui
