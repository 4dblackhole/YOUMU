#include "../EditorTime.h"
#include "../EditorCutMarks.h"
#include "../EditorTimeAxis.h"
#include "EditorComposeTab.h"
#include <algorithm>
#include <cmath>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

namespace
{
    // How far down from the strip's top a cut's hatching reaches.
    constexpr float HatchHeight = 64;
} // namespace

void EditorComposeTab::DrawTimeAxis()
{
    const auto &places = view_->Places();
    const auto axis = EditorTimeAxis::Realtime(state_->Document().Timeline(), state_->Score().realtimeZoom,
                                               places.ruler.x + layout::TimeAxisNowOffset, state_->TimeMilliseconds());
    DrawRuler(axis);
    DrawStrip(axis);
    Row().DrawGraph({axis, places.graph});
    DrawRowRules();
    DrawCutsAndRange(axis);
    DrawShownRange(axis);
    // The current time crosses the ruler, the strip and the graph on one gold line.
    const Rect all = places.TimeAxis();
    Box({axis.judgeX - 1, all.y, 2, all.height}, theme::Sun);
    Box({axis.judgeX - 4, all.y, 8, 4}, theme::Sun);
}

void EditorComposeTab::DrawStrip(const EditorTimeAxis &axis)
{
    // Every row's changes as ticks of their kinds' colours; a row higher among the heads draws over a lower one. A
    // press on a tick chooses its row and selects the change.
    constexpr float Tick = 3, SelectedTick = 7, Reach = 4;
    const Rect &strip = view_->Places().strip;
    const float right = strip.x + strip.width;
    Box(strip, ui_colors::Faded(ui_colors::theme::EditorStrip, .97F));
    Box({strip.x, strip.y + strip.height - 1, strip.width, 1}, ui_colors::Faded(theme::Brand, .25F));
    for (std::size_t index = channels_.size(); index-- > 0;)
    {
        const EditorPanel row = state_->RowAt(index);
        IComposeChannel &channel = ChannelOf(row);
        const bool open = state_->Panel() == row;
        // Only the changes in the strip's time span (the list is sorted by compiled time).
        const auto &changes = channel.Entries();
        const auto first = std::ranges::lower_bound(changes, axis.TimeAt(strip.x - Reach), {}, &ComposeChange::time);
        for (auto change = first; change != changes.end(); ++change)
        {
            const float x = std::round(axis.X(change->time));
            if (x > right + Reach)
                break;
            if (x < strip.x - Reach)
                continue;
            if (open && state_->IsListRowSelected(change->row))
                Box({x - (SelectedTick - 1) * .5F, strip.y, SelectedTick, strip.height - 1}, theme::Sun);
            Box({x - (Tick - 1) * .5F, strip.y + 1, Tick, strip.height - 3}, change->mark);
            Control({x - Reach, strip.y, Reach * 2, strip.height},
                    [&channel, row = change->row](const EditorActionContext &context)
                    { channel.SelectChange(context, row, false); });
        }
    }
}

void EditorComposeTab::DrawRuler(const EditorTimeAxis &axis)
{
    const auto &places = view_->Places();
    const Rect &ruler = places.ruler, &graph = places.graph;
    const float right = ruler.x + ruler.width;
    Box(ruler, ui_colors::Faded(ui_colors::theme::EditorStrip, .97F));
    Box({ruler.x, ruler.y + ruler.height - 1, ruler.width, 1}, ui_colors::Faded(ui_colors::theme::Brand, .25F));
    Box(graph, {1, 1, 1, .72F});
    const auto &timeline = state_->Document().Timeline();
    const int division = state_->Score().division;
    std::int64_t first{}, last{};
    if (auto refused = Assign(first, MeasureNearTime(timeline, axis.TimeAt(ruler.x).count() / 1000.0)))
        return view_->FailBuild(std::move(*refused));
    if (auto refused = Assign(last, MeasureNearTime(timeline, axis.TimeAt(right).count() / 1000.0)))
        return view_->FailBuild(std::move(*refused));
    for (auto m = std::max<std::int64_t>(0, first - 1); m <= std::min(last + 1, MaximumMeasureCount - 1); ++m)
    {
        MusicalTimeline::MeasureTimeSpan span;
        if (auto refused = Assign(span, timeline.TryMeasureSpan(m)))
            return view_->FailBuild(std::move(*refused));
        if (span.end <= span.begin)
            continue;
        const int count = static_cast<int>(
            std::min(4096.0L, std::ceil(timeline.MeasureLength(m).Value() * division * 4)));
        float lastX = -1e9F;
        for (int i = 0; i < count; ++i)
        {
            const MusicalPosition p{m, {i, division * 4}};
            if (auto refused = EditorMessage::From(timeline.CheckPosition(p)))
                return view_->FailBuild(std::move(*refused));
            if (!timeline.IsPositionActive(p))
                continue;
            const float x = axis.X(timeline.Compile(p));
            if (x < ruler.x || x > right || x - lastX < 3)
                continue;
            lastX = x;
            const bool measureStart = i == 0, beat = i % division == 0;
            const float top = measureStart ? 3.0F : beat ? 10.0F : 14.0F;
            Box({x, ruler.y + top, measureStart ? 2.0F : 1.0F, ruler.height - top - 1},
                measureStart ? theme::Brand : ui_colors::Faded(ui_colors::theme::Brand, beat ? .55F : .25F));
            if (beat)
                Box({x, graph.y, 1, graph.height},
                    ui_colors::Faded(ui_colors::theme::Brand, measureStart ? .28F : .09F));
            if (measureStart)
                Label({x + 5, ruler.y + 2, 60, 16}, std::to_wstring(m + 1),
                      {13, theme::Brand, TextAlignment::Leading, 800, true});
        }
    }
    Control(ruler, [axis](const EditorActionContext &context) {
        if (const auto &pointer = context.view.LastPointer())
            context.state.ReportRefusal(context.state.Seek(axis.TimeAt(pointer->x).count() / 1000.0));
    });
}

void EditorComposeTab::DrawCutsAndRange(const EditorTimeAxis &axis)
{
    const auto &timeline = state_->Document().Timeline();
    const auto &places = view_->Places();
    const Rect &ruler = places.ruler;
    const float left = ruler.x, right = ruler.x + ruler.width;
    // Cuts over the strip and the graph, hatched HatchHeight down from the strip's top.
    editor_cut_marks::MarkCuts(state_->Document(), axis, left, right, places.strip.y,
                               places.graph.y + places.graph.height, HatchHeight,
                               [this](const Rect r, const Color c) { Box(r, c); });

    // The dragged beat range: a wash on the ruler and gold edges (its extent is written in the tools).
    // A range an edit left off the clock or too fine is not drawn.
    const auto &range = state_->NoteSelectionRange();
    if (!range || timeline.CheckPosition(range->first) || timeline.CheckPosition(range->second))
        return;
    const float a = axis.X(timeline.Compile(range->first)), b = axis.X(timeline.Compile(range->second));
    const float x0 = std::clamp(std::min(a, b), left, right), x1 = std::clamp(std::max(a, b), left, right);
    Box({x0, ruler.y, std::max(0.0F, x1 - x0), ruler.height},
        ui_colors::Faded(ui_colors::theme::Brand, .16F));
    for (const float x : {a, b})
        if (x >= left && x <= right)
            Box({x - 1, ruler.y, 2, ruler.height}, theme::Sun);
}

void EditorComposeTab::DrawShownRange(const EditorTimeAxis &axis)
{
    // Only Realtime shows the mode's edit area; the frame's edges stand at the span's ends, cut to the ruler.
    if (state_->Score().View() != ComposeView::Realtime)
        return;
    const auto shown = state_->Mode().ShownTimeRange(*state_, view_->Areas());
    if (!shown)
        return;
    constexpr float Edge = 2;
    const Rect &ruler = view_->Places().ruler;
    const float right = ruler.x + ruler.width;
    const float x0 = std::clamp(axis.X(shown->first), ruler.x, right);
    const float x1 = std::clamp(axis.X(shown->second), ruler.x, right);
    if (x1 - x0 < Edge * 2)
        return;
    Box({x0, ruler.y, x1 - x0, Edge}, theme::Sun);
    Box({x0, ruler.y + ruler.height - Edge, x1 - x0, Edge}, theme::Sun);
    Box({x0, ruler.y, Edge, ruler.height}, theme::Sun);
    Box({x1 - Edge, ruler.y, Edge, ruler.height}, theme::Sun);
}
