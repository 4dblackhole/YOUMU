#include "../EditorTime.h"
#include "../EditorTimeAxis.h"
#include "EditorComposeTab.h"
#include <algorithm>
#include <cmath>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

void EditorComposeTab::DrawTimeAxis()
{
    const auto axis = EditorTimeAxis::Realtime(state_->Document().Timeline(), state_->Score().realtimeZoom, Areas().judgeX,
                                               state_->TimeMilliseconds());
    const auto &places = view_.Places();
    DrawRuler(axis);
    DrawStrip(axis);
    Row().DrawGraph({axis, places.graph});
    state_->Mode().DrawChart(view_, *state_, *texts_);
    DrawWaveform(axis);
    DrawCutsAndRange(axis);
    // The current time crosses the ruler, the lane and the graph at the judgement line.
    const Rect all = places.TimeAxis();
    Box({axis.judgeX - 1, all.y, 2, all.height}, theme::Sun);
    Box({axis.judgeX - 4, all.y, 8, 4}, theme::Sun);
}

void EditorComposeTab::DrawStrip(const EditorTimeAxis &axis)
{
    // Every row's changes as ticks of their kinds' colours; a row higher among the heads draws over a lower one. A
    // press on a tick chooses its row and selects the change.
    constexpr float Tick = 3, SelectedTick = 7, Reach = 4;
    const Rect &strip = view_.Places().strip;
    const float right = strip.x + strip.width;
    Box(strip, ui_colors::Rgb(0xEAF1FA, .97F));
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
    const auto &places = view_.Places();
    const Rect &ruler = places.ruler, &graph = places.graph;
    const float right = ruler.x + ruler.width;
    Box(ruler, ui_colors::Rgb(0xEAF1FA, .97F));
    Box({ruler.x, ruler.y + ruler.height - 1, ruler.width, 1}, ui_colors::Faded(ui_colors::theme::Brand, .25F));
    Box(graph, {1, 1, 1, .72F});
    const auto &timeline = state_->Document().Timeline();
    const int division = state_->Score().division;
    std::int64_t first{}, last{};
    if (auto refused = Assign(first, MeasureNearTime(timeline, axis.TimeAt(ruler.x).count() / 1000.0)))
        return view_.FailBuild(std::move(*refused));
    if (auto refused = Assign(last, MeasureNearTime(timeline, axis.TimeAt(right).count() / 1000.0)))
        return view_.FailBuild(std::move(*refused));
    for (auto m = std::max<std::int64_t>(0, first - 1); m <= std::min(last + 1, MaximumMeasureCount - 1); ++m)
    {
        MusicalTimeline::MeasureTimeSpan span;
        if (auto refused = Assign(span, timeline.TryMeasureSpan(m)))
            return view_.FailBuild(std::move(*refused));
        if (span.end <= span.begin)
            continue;
        const int count = static_cast<int>(
            std::min(4096.0L, std::ceil(timeline.MeasureLength(m).Value() * division * 4)));
        float lastX = -1e9F;
        for (int i = 0; i < count; ++i)
        {
            const MusicalPosition p{m, {i, division * 4}};
            if (auto refused = EditorMessage::From(timeline.CheckPosition(p)))
                return view_.FailBuild(std::move(*refused));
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

void EditorComposeTab::DrawWaveform(const EditorTimeAxis &axis)
{
    constexpr float Step = 3, Height = layout::LaneWaveHeight;
    const Rect strip = view_.Places().LaneWave();
    const float middle = strip.y + Height * .5F;
    // A full-scale sample reaches this share of the strip on each side of its middle.
    constexpr float Reach = .45F;
    const float left = strip.x, right = strip.x + strip.width;
    Box(strip, ui_colors::Rgb(0x0E1424));
    Box({left, strip.y, strip.width, 1}, ui_colors::Rgb(0xFFFFFF, .12F));
    const auto &sounds = state_->Analysis().Data().sounds;
    const auto music = sounds.find("Music");
    if (music == sounds.end() || !music->second.pcm)
        return;
    const double begin = axis.TimeAt(left).count() / 1'000'000.0;
    const double window = axis.TimeAt(right).count() / 1'000'000.0 - begin;
    const auto columns = static_cast<std::size_t>(std::max(1.0F, (right - left) / Step));
    const auto peaks = BuildAudioWaveform(*music->second.pcm, begin, window, columns);
    for (std::size_t column = 0; column < peaks.size(); ++column)
    {
        const float upper = std::clamp(peaks[column].maximum, -1.0F, 1.0F) * Height * Reach;
        const float lower = std::clamp(peaks[column].minimum, -1.0F, 1.0F) * Height * Reach;
        if (upper > lower)
            Box({left + Step * static_cast<float>(column), middle - upper, Step - 1, upper - lower},
                ui_colors::Rgb(0x35C47A));
    }
}

void EditorComposeTab::DrawCutsAndRange(const EditorTimeAxis &axis)
{
    const auto &document = state_->Document();
    const auto &timeline = document.Timeline();
    const auto &places = view_.Places();
    const Rect &ruler = places.ruler;
    const float left = ruler.x, right = ruler.x + ruler.width;
    // A negative delay removes the section from its new time up to the directive's former time.
    const float top = places.lane.y, bottom = places.graph.y + places.graph.height;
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
        Box({x0, top, x1 - x0, bottom - top}, ui_colors::Rgb(0xE5484D, .16F));
        // Diagonal hatching over the lane down to the waveform, drawn as short steps.
        constexpr float Hatched = layout::LaneHeight - layout::LaneWaveHeight;
        for (float start = x0 - Hatched; start < x1; start += 10)
            for (float d = 0; d < Hatched; d += 3)
            {
                const float x = start + d;
                if (x >= x0 && x < x1)
                    Box({x, top + Hatched - d - 3, 1.5F, 3}, ui_colors::Rgb(0xE5484D, .45F));
            }
        Box({axis.X(begin) - 1, top, 2, bottom - top}, ui_colors::Rgb(0xE5484D));
        Box({axis.X(end) - 1, top, 2, bottom - top}, ui_colors::Rgb(0xE5484D));
    }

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
            Box({x - 1, ruler.y, 2, ruler.height + places.lane.height}, theme::Sun);
}
