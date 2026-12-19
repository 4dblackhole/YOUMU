#include "TaikoRealtimeView.h"
#include "../../EditorSupport.h"
#include "../../EditorTime.h"
#include "../../EditorTimeAxis.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "TaikoEditorMode.h"
#include "TaikoEditorNoteLook.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
using namespace PhantomCore;

using namespace editor_ui;
using namespace taiko_note_look;

namespace
{
    constexpr float CaptionInset = 4, CaptionWidth = 220, CaptionHeight = 16, SelectionRing = 3;
    // A long note's ticks closer than this on screen are drawn once (as play thins them, PERF-01).
    constexpr float MinimumNoteTickGap = 2;

    // A tick's colour by the note value of its reduced position; other values share OtherTickColor.
    struct TickColor
    {
        Rational::Representation denominator;
        Color color;
    };
    constexpr Color QuarterTick = White, EighthTick{1, .2F, .2F, 1}, SixteenthTick{.2F, .5F, 1, 1};
    constexpr Color ThirtySecondTick{1, .9F, .1F, 1}, SixtyFourthTick{.65F, .65F, .65F, 1};
    constexpr Color TripletTick{.15F, 1, .3F, 1}, TwentyFourthTick{.8F, .35F, 1, 1}, OtherTickColor{1, .55F, .1F, 1};
    constexpr std::array<TickColor, 11> TickColors{{{1, QuarterTick},
                                                     {2, QuarterTick},
                                                     {4, QuarterTick},
                                                     {8, EighthTick},
                                                     {16, SixteenthTick},
                                                     {32, ThirtySecondTick},
                                                     {64, SixtyFourthTick},
                                                     {3, TripletTick},
                                                     {6, TripletTick},
                                                     {12, TripletTick},
                                                     {24, TwentyFourthTick}}};

    Color RealtimeTickColor(const Rational &fraction)
    {
        // Reduced positions give the coarsest matching note value priority.
        const auto found = std::ranges::find(TickColors, fraction.Denominator(), &TickColor::denominator);
        return found == TickColors.end() ? OtherTickColor : found->color;
    }
} // namespace

void TaikoRealtimeView::Draw(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                             const TextCatalog &catalog)
{
    const auto labels = TaikoEditor(catalog);
    const auto &timeline = state.Document().Timeline();
    const auto lane = mode.areas_.lane, notes = mode.areas_.laneNotes;
    const float right = lane.x + lane.width, centerY = notes.y + notes.height * .5F;
    // Bar lines run from the lane's top to the waveform under the notes.
    const float barHeight = notes.y + notes.height - lane.y;
    const int division = state.Score().division;
    const float pixelScale = std::max(.001F, canvas.PixelScale());
    // Bar lines are 5 and grid ticks 2 device pixels wide at any window size.
    const float tickWidth = 2.0F / pixelScale, measureWidth = 5.0F / pixelScale;
    // The editor's time axis stays uniform across Whole and Separate speed effects.
    const auto axis =
        EditorTimeAxis::Realtime(timeline, state.Score().realtimeZoom, mode.areas_.judgeX, state.TimeMilliseconds());
    const float normalRadius = EditorTimeAxis::NormalHeadDiameter * .5F, bigRadius = normalRadius * 1.5F;
    canvas.Box(lane, {.031F, .031F, .094F, 1});
    // A range an edit left off the clock or too fine is not drawn.
    const auto &range = state.NoteSelectionRange();
    if (range && !timeline.CheckPosition(range->first) && !timeline.CheckPosition(range->second))
    {
        const float first = axis.X(timeline.Compile(range->first));
        const float last = axis.X(timeline.Compile(range->second));
        const float left = std::clamp(std::min(first, last), lane.x, right);
        const float end = std::clamp(std::max(first, last), lane.x, right);
        canvas.Box({left, lane.y, std::max(2.0F, end - left), lane.height}, {.3F, .61F, 1, .18F});
        // The common view draws the gold edges over the ruler and lane; they are grabbed here.
        for (const auto &[x, otherEdge] : {std::pair{first, range->second}, std::pair{last, range->first}})
            if (x >= lane.x && x <= right)
                mode.rangeEdgeHits_.push_back({{x - 5, lane.y, 10, lane.height}, otherEdge});
    }
    std::int64_t currentMeasure{};
    if (auto refused = Assign(currentMeasure, MeasureNearTime(timeline, state.TimeMilliseconds())))
        return canvas.FailBuild(std::move(*refused));
    const auto gridBegin = std::max<std::int64_t>(0, currentMeasure - 1);
    const auto visibleBegin = axis.TimeAt(lane.x - bigRadius);
    const auto visibleEnd = axis.TimeAt(right + bigRadius);
    // Drawing and input share the same visible snap positions.
    for (std::int64_t m = gridBegin; m < std::min(currentMeasure + 64, MaximumMeasureCount); ++m)
    {
        const int count = static_cast<int>(std::min<std::int64_t>(4096, GridStepsInMeasure(timeline, m, division)));
        MusicalTimeline::MeasureTimeSpan span;
        if (auto refused = Assign(span, timeline.TryMeasureSpan(m)))
            return canvas.FailBuild(std::move(*refused));
        if (span.begin > visibleEnd)
            break;
        if (span.end < visibleBegin)
            continue;
        const float barX = axis.X(span.begin);
        const bool barInLane = barX >= lane.x && barX <= right;
        if (span.end > span.begin && barInLane &&
            canvas.DisplayValues().EffectValueAt(state.Document(), EffectCommandType::MeasureLineVisible,
                                                 span.sourceBegin) >= .5)
            canvas.Box({barX - measureWidth * .5F, lane.y, measureWidth, barHeight}, {1, 1, 1, .85F});
        float lastDrawnX = -std::numeric_limits<float>::infinity();
        for (int i = 0; i < count; ++i)
        {
            const MusicalPosition p{m, {i, division}};
            if (auto refused = EditorMessage::From(timeline.CheckPosition(p)))
                return canvas.FailBuild(std::move(*refused));
            if (!timeline.IsPositionActive(p))
                continue;
            const float x = axis.X(timeline.Compile(p));
            if (x < lane.x || x > right)
                continue;
            if (i != 0 && std::abs(x - lastDrawnX) >= tickWidth)
            {
                auto color = RealtimeTickColor(p.fraction);
                color.alpha = .55F;
                canvas.Box({x - tickWidth * .5F, notes.y + notes.height * .18F, tickWidth, notes.height * .64F}, color);
                lastDrawnX = x;
            }
            grid_.push_back({x, p});
        }
    }
    const float judgement = 144 * editor_layout::LaneScale;
    canvas.Image({mode.areas_.judgeX - judgement * .5F, centerY - judgement * .5F, judgement, judgement},
                 mode.SkinImage(canvas.Skin(), L"JudgementCircle"), White);
    std::optional<float> headX;
    // Borrowed from the visible notes, which live until this Draw returns.
    const PatternNote *realtimeHead{};
    const auto visibleNotes = mode.playable_.InTimeRange(state.Document(), state.DocumentKey(), visibleBegin, visibleEnd);
    heads_.clear();
    for (const auto *visible : visibleNotes)
    {
        const auto &n = *visible;
        const float x = axis.X(n.timing);
        if (n.note.actionType == 1 && !headX)
        {
            headX = x;
            realtimeHead = &n.note;
        }
        if (n.note.actionType == 2 && headX && realtimeHead->keyType == n.note.keyType)
        {
            const float left = std::max(*headX, lane.x), end = std::min(x, right);
            const bool big = IsBigRoll(realtimeHead->keyType);
            DrawLongNote(mode, canvas, state, *realtimeHead, n.note, {left, end, x, centerY});
            // Its caption runs over the notes from the head's left edge.
            const float headRadius = big ? bigRadius : normalRadius;
            if (realtimeHead && *headX >= lane.x - headRadius && *headX <= right)
                canvas.Text({std::max(lane.x + CaptionInset, *headX - headRadius), lane.y - 1, CaptionWidth,
                             CaptionHeight},
                            mode.LongNoteCaption(state.Document(), *realtimeHead, n.note, labels), 12, White);
            headX.reset();
        }
        heads_.emplace_back(&n, x);
    }
    for (const auto &[source, x] : heads_)
    {
        const auto &n = *source;
        const bool big = IsBig(n.note.keyType);
        const float radius = big ? bigRadius : normalRadius;
        if (x < lane.x + radius || x > right - radius)
            continue;
        if (state.SelectedNoteIds().contains(n.note.sourceOrder))
            canvas.Box({x - radius - SelectionRing, centerY - radius - SelectionRing,
                        (radius + SelectionRing) * 2, (radius + SelectionRing) * 2},
                       ui_colors::theme::Sun, radius + SelectionRing);
        const float alpha = mode.Replacing(n.note.sourceOrder) ? TaikoEditorMode::ReplacedAlpha : 1;
        mode.Circle(canvas, x, centerY, TaikoEditorMode::VisualTool(n.note), radius, alpha);
        mode.noteHits_.push_back({{x, centerY}, n.note.sourceOrder, n.note.position});
    }
}

void TaikoRealtimeView::DrawPlacement(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                                      const MusicalPosition begin, const MusicalPosition end, const int tool)
{
    // The same axis Draw used; the long note's pictures as DrawLongNote draws them, faded, and its head.
    const auto &timeline = state.Document().Timeline();
    const auto axis =
        EditorTimeAxis::Realtime(timeline, state.Score().realtimeZoom, mode.areas_.judgeX, state.TimeMilliseconds());
    const auto lane = mode.areas_.lane, notes = mode.areas_.laneNotes;
    const float centerY = notes.y + notes.height * .5F, right = lane.x + lane.width;
    if (timeline.CheckPosition(begin) || timeline.CheckPosition(end))
        return;
    const float head = axis.X(timeline.Compile(begin)), tail = axis.X(timeline.Compile(end));
    const float radius = EditorTimeAxis::NormalHeadDiameter * .5F * (IsBig(tool) ? 1.5F : 1.0F);
    const float left = std::max(head, lane.x), stop = std::min(tail, right);
    const bool tailShown = !LookOf(tool).focus && tail >= lane.x - radius && tail <= right;
    static_cast<void>(mode.LongNoteParts(canvas, left, stop, centerY, tool, radius * 2, tailShown,
                                         TaikoEditorMode::PlacementAlpha));
    if (head >= lane.x && head <= right)
        mode.Circle(canvas, head, centerY, tool, radius, TaikoEditorMode::PlacementAlpha);
}

void TaikoRealtimeView::DrawLongNote(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                                     const PatternNote &head, const PatternNote &tail, const LongNoteSpan span)
{
    // As the score draws it (TaikoEditorMode::LongNoteParts): the body over the lane, the tail where its end is in
    // view (none for the notes play processes in the middle of the screen), and the ticks in the lane.
    const auto lane = mode.areas_.lane;
    const float right = lane.x + lane.width;
    const float radius = EditorTimeAxis::NormalHeadDiameter * .5F * (IsBig(head.keyType) ? 1.5F : 1);
    const float diameter = radius * 2;
    const int visual = TaikoEditorMode::VisualTool(head);
    // The tail stands at the end; an end past the lane's right edge (clipped to it) has none drawn there.
    const bool tailShown = !LookOf(head.keyType).focus && span.end >= lane.x - radius && span.end <= right;
    // A note the long note being placed would replace is faded.
    const float alpha = mode.Replacing(head.sourceOrder) ? TaikoEditorMode::ReplacedAlpha : 1;
    const float across =
        mode.LongNoteParts(canvas, span.left, span.right, span.y, visual, diameter, tailShown, alpha);
    if (span.right > span.left)
        mode.bodyHits_.push_back({{span.left, span.y - across * .5F, span.right - span.left, across}, head.sourceOrder});
    const auto step = TaikoEditorMode::TickStep(head);
    if (!step)
        return;
    const auto &timeline = state.Document().Timeline();
    const auto axis =
        EditorTimeAxis::Realtime(timeline, state.Score().realtimeZoom, mode.areas_.judgeX, state.TimeMilliseconds());
    float drawn = -std::numeric_limits<float>::infinity();
    const auto tickSize = mode.LongNoteTickSize(canvas, visual, diameter);
    MusicalPosition position;
    if (auto refused = Assign(position, timeline.TryAddWholeNotes(head.position, *step)))
        return canvas.FailBuild(std::move(*refused));
    for (int count = 0; position <= tail.position && count < TaikoEditorMode::MaximumTicks; ++count)
    {
        if (auto refused = EditorMessage::From(timeline.CheckPosition(position)))
            return canvas.FailBuild(std::move(*refused));
        const float x = axis.X(timeline.Compile(position));
        if (auto refused = Assign(position, timeline.TryAddWholeNotes(position, *step)))
            return canvas.FailBuild(std::move(*refused));
        const bool inLane = x >= lane.x && x <= right;
        if (!inLane || x - drawn < MinimumNoteTickGap)
            continue;
        mode.LongNoteTick(canvas, x, span.y, visual, tickSize, alpha);
        drawn = x;
    }
}

float TaikoRealtimeView::HitRadius() const noexcept
{
    return EditorTimeAxis::NormalHeadDiameter * .5F + 2;
}

std::optional<MusicalPosition> TaikoRealtimeView::PlacePosition(Point point) const
{
    if (grid_.empty())
        return {};
    return std::ranges::min_element(grid_, {}, [point](const auto &grid) { return std::abs(grid.first - point.x); })
        ->second;
}
