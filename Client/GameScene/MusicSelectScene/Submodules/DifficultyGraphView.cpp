#include "DifficultyGraphView.h"
#include "Presentation/DisplayText.h"
#include "Presentation/LineGraph.h"
#include "SongSelectLayout.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <utility>

using namespace PhantomCore;
using namespace song_select;

namespace
{
    namespace theme = ui_colors::theme;
    // The plot's room to the area's edges: the names above, the values at the right, the times below.
    constexpr float PlotLeft = 12, PlotTop = 44, PlotRight = 48, PlotBottom = 30;
    constexpr float LegendTop = 12, LegendHeight = 18, LegendSize = 13, LegendGap = 16, SwatchGap = 6;
    constexpr Size Swatch{18, 4};
    constexpr float LabelHeight = 16, LabelSize = 12, ValueGap = 6, TimeGap = 6, TimeWidth = 60;
    constexpr float GridThickness = 1;
    // At most this many steps up the plot and along it.
    constexpr double MaximumValueSteps = 5, MaximumTimeSteps = 5;
    // A value step is one of these times a power of ten; a time step is one of these seconds.
    constexpr std::array ValueSteps{1.0, 2.0, 2.5, 5.0, 10.0};
    constexpr std::array TimeSteps{5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0, 1200.0, 3600.0};

    // The lines in the order they are drawn, the total over the others.
    struct Line
    {
        std::string_view nameKey;
        double DifficultyGraph::Hit::*value;
        Color color;
        float thickness;
    };
    constexpr std::array<Line, DifficultyGraphView::LineCount> Lines{{
        {"Difficulty.physical", &DifficultyGraph::Hit::physical, theme::Sun, 1.5F},
        {"Difficulty.reading", &DifficultyGraph::Hit::reading, theme::Sky, 1.5F},
        {"Difficulty.total", &DifficultyGraph::Hit::total, theme::Brand, 2.0F},
    }};

    [[nodiscard]] double Seconds(const RhythmTime time)
    {
        return std::chrono::duration<double>(time).count();
    }
    [[nodiscard]] double ValueStep(const double top)
    {
        const double power = std::pow(10.0, std::floor(std::log10(top / MaximumValueSteps)));
        const auto fits = std::ranges::find_if(ValueSteps, [&](const double step) { return top / (step * power) <= MaximumValueSteps; });
        return (fits != ValueSteps.end() ? *fits : ValueSteps.back()) * power;
    }
    [[nodiscard]] double TimeStep(const double length)
    {
        const auto fits = std::ranges::find_if(TimeSteps, [&](const double step) { return length / step <= MaximumTimeSteps; });
        return fits != TimeSteps.end() ? *fits : length;
    }
} // namespace

DifficultyGraphView::DifficultyGraphView(const UiTheme &theme, Visual2DCanvas &canvas, Visual2DNode &body,
                                         ScreenVisual2DManager *const visuals)
    : theme_(theme), canvas_(canvas), visuals_(visuals), body_(body), area_(CreatePanel(body, {}, "Difficulty.Graph"))
{
    ApplyFlatStyle(*area_, theme::Chip);
    style_ = CreateCaption(theme_->Fonts(), *area_, {}, L"", LegendSize, 800, theme::Ink, "Style");
    for (std::size_t i = 0; i < Lines.size(); ++i)
    {
        swatches_[i] = CreatePanel(*area_, {}, "Swatch");
        ApplyFlatStyle(*swatches_[i], Lines[i].color);
        names_[i] = CreateCaption(theme_->Fonts(), *area_, {}, L"", LegendSize, 700, theme::Ink, std::string(Lines[i].nameKey));
    }
}

void DifficultyGraphView::RefreshTexts(const TextCatalog &texts)
{
    for (std::size_t i = 0; i < Lines.size(); ++i)
        SetCaption(theme_->Fonts(), *names_[i], std::wstring(texts.Get(Lines[i].nameKey)));
}

void DifficultyGraphView::Layout(const Rect area, const float columnWidth)
{
    area_->SetBounds(TopLeft(area, body_->NodeSize().height));
    columnWidth_ = columnWidth;
}

void DifficultyGraphView::SetVisible(const bool visible)
{
    area_->SetVisible(visible);
}

Rect DifficultyGraphView::PlotArea() const
{
    const auto size = area_->NodeSize();
    return {PlotLeft, PlotBottom, size.width - PlotLeft - PlotRight, size.height - PlotTop - PlotBottom};
}

WindowPlace DifficultyGraphView::PlaceInWindow() const
{
    const auto bounds = area_->BoundsInCanvas();
    const auto logical = canvas_->LogicalSize();
    const float pixels = canvas_->PixelScale();
    return {{(logical.width * 0.5F + bounds.x) * pixels, (logical.height * 0.5F + bounds.y) * pixels},
            pixels * bounds.width / area_->NodeSize().width};
}

DifficultyGraphView::Axes DifficultyGraphView::AxesOf(const DifficultyGraph &graph, const DifficultyRules &rules,
                                                      const DifficultyScale scale) const
{
    // From the song's start, or the first hit when it comes before.
    Axes axes{.plot = PlotArea()};
    axes.firstSecond = std::min(0.0, Seconds(graph.hits.front().time));
    axes.lastSecond = std::max(axes.firstSecond + 1, Seconds(graph.hits.back().time));
    double highest = 0;
    for (const auto &hit : graph.hits)
        for (const auto &line : Lines)
            highest = std::max(highest, rules.Shown(hit.*line.value, scale).value_or(0));
    axes.top = highest > 0 ? highest : 1;
    return axes;
}

void DifficultyGraphView::Show(std::wstring style, const DifficultyGraph *const graph, const DifficultyRules &rules,
                               const DifficultyScale scale)
{
    const bool named = !style.empty();
    SetCaption(theme_->Fonts(), *style_, std::move(style));
    const float height = area_->NodeSize().height;
    float x = PlotLeft;
    const auto place = [&](Visual2DNode &label, const float after) {
        const float width = CaptionWidth(RequireComponent<TextVisualComponent>(label));
        label.SetBounds(TopLeft({x, LegendTop, width + 2, LegendHeight}, height));
        x += width + after;
    };
    place(*style_, named ? LegendGap : 0);
    for (std::size_t i = 0; i < Lines.size(); ++i)
    {
        swatches_[i]->SetBounds(TopLeft({x, LegendTop + (LegendHeight - Swatch.height) * 0.5F, Swatch.width, Swatch.height}, height));
        x += Swatch.width + SwatchGap;
        place(*names_[i], LegendGap);
    }

    for (const auto *const labels : {&times_, &values_})
        for (const auto &label : *labels)
            label->SetVisible(false);
    std::vector<RectanglePrimitive> rectangles;
    const Rect plot = PlotArea();
    rectangles.push_back({{plot.x, plot.y - GridThickness, plot.width, GridThickness}, theme::RuleStrong, 0});
    if (graph == nullptr || graph->hits.empty())
    {
        Draw(std::move(rectangles));
        return;
    }
    const auto axes = AxesOf(*graph, rules, scale);
    LabelTimes(axes);
    MarkValues(axes, rectangles);
    std::vector<Point> points(graph->hits.size());
    for (const auto &line : Lines)
    {
        std::ranges::transform(graph->hits, points.begin(), [&](const DifficultyGraph::Hit &hit) {
            const double along = (Seconds(hit.time) - axes.firstSecond) / (axes.lastSecond - axes.firstSecond);
            const double up = rules.Shown(hit.*line.value, scale).value_or(0) / axes.top;
            return Point{plot.x + plot.width * static_cast<float>(along), plot.y + plot.height * static_cast<float>(up)};
        });
        for (const auto &column : line_graph::ColumnsOf(points, columnWidth_, plot.x + plot.width))
            rectangles.push_back({line_graph::LineIn(column, line.thickness, plot), line.color, 0});
    }
    Draw(std::move(rectangles));
}

void DifficultyGraphView::AddLabel(std::vector<Borrowed<Visual2DNode>> &labels, const char *const name,
                                   const TextAlignment alignment)
{
    labels.emplace_back(CreateNumber(theme_->Fonts(), *area_, {}, L"", LabelSize, 500, theme::Caption, name, alignment, false));
}

void DifficultyGraphView::LabelTimes(const Axes &axes)
{
    const double length = axes.lastSecond - axes.firstSecond;
    const double step = TimeStep(length);
    std::size_t label = 0;
    for (double second = 0; second <= axes.lastSecond; second += step, ++label)
    {
        if (label == times_.size())
            AddLabel(times_, "Time", TextAlignment::Center);
        auto &node = *times_[label];
        const float x = axes.plot.x + axes.plot.width * static_cast<float>((second - axes.firstSecond) / length);
        // The first and the last stay inside the area.
        const float left = std::clamp(x - TimeWidth * 0.5F, 0.0F, area_->NodeSize().width - TimeWidth);
        RequireComponent<TextVisualComponent>(node).SetText(display_text::MinutesSeconds(static_cast<std::int64_t>(second)));
        node.SetBounds({left, axes.plot.y - TimeGap - LabelHeight, TimeWidth, LabelHeight});
        node.SetVisible(true);
    }
}

void DifficultyGraphView::MarkValues(const Axes &axes, std::vector<RectanglePrimitive> &rectangles)
{
    const double step = ValueStep(axes.top);
    std::size_t label = 0;
    for (double value = 0; value <= axes.top; value += step, ++label)
    {
        if (label == values_.size())
            AddLabel(values_, "Value", TextAlignment::Leading);
        auto &node = *values_[label];
        const float y = axes.plot.y + axes.plot.height * static_cast<float>(value / axes.top);
        if (label > 0)
            rectangles.push_back({{axes.plot.x, y, axes.plot.width, GridThickness}, theme::Rule, 0});
        RequireComponent<TextVisualComponent>(node).SetText(std::format(L"{:g}", value));
        node.SetBounds({axes.plot.x + axes.plot.width + ValueGap, y - LabelHeight * 0.5F, PlotRight - ValueGap, LabelHeight});
        node.SetVisible(true);
    }
}

void DifficultyGraphView::Draw(std::vector<RectanglePrimitive> rectangles)
{
    Source source{std::move(rectangles), PlaceInWindow()};
    if (drawn_.node && source == source_)
        return;
    Clear();
    source_ = std::move(source);
    // The top grid line may stand on the plot's top edge, and the axis under its bottom one.
    const Rect plot = PlotArea();
    const Rect lines{plot.x, plot.y - GridThickness, plot.width, plot.height + 2 * GridThickness};
    drawn_ = ShowDrawnOnce(visuals_.Get(), *area_, source_.place, lines, source_.rectangles, "Lines");
}

void DifficultyGraphView::Clear() noexcept
{
    if (drawn_.node)
    {
        const auto id = drawn_.node->Id();
        drawn_.node = {};
        static_cast<void>(area_->RemoveChild(id));
    }
    drawn_ = {};
    source_ = {};
}

bool DifficultyGraphView::Source::operator==(const Source &other) const
{
    const auto numbers = [](const WindowPlace &where) { return std::array{where.corner.x, where.corner.y, where.scale}; };
    if (numbers(place) != numbers(other.place))
        return false;
    const auto fields = [](const RectanglePrimitive &rectangle) {
        const auto &[bounds, color, radius] = rectangle;
        return std::array{bounds.x,  bounds.y,    bounds.width, bounds.height, color.red,
                          color.green, color.blue, color.alpha,  radius};
    };
    return std::ranges::equal(rectangles, other.rectangles, {}, fields, fields);
}
