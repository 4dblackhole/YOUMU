#include "TaikoRealtimeView.h"
#include "../../EditorSupport.h"
#include "../../EditorTime.h"
#include "../../EditorCutMarks.h"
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
using namespace taiko_editor_layout;

namespace
{
    constexpr float CaptionInset = 4, CaptionWidth = 220, SelectionRing = 3;
    // A measure's number stands over its bar line, beside a short mark above the band.
    constexpr float MeasureNumberInset = 4, MeasureNumberWidth = 60, MeasureMarkHeight = 6, MeasureMarkWidth = 2;
    // The labels over the band (measure numbers, long notes' captions) are 12 high; in each row a label is drawn only
    // where it starts LabelGap past the end of the last one drawn, so none runs into another.
    constexpr float LabelSize = 12, LabelGap = 4;
    // Where the row's next label may start after one at x.
    [[nodiscard]] float LabelEnd(const float x, const std::wstring &text) noexcept
    {
        return x + editor_ui::EstimateTextWidth(text, LabelSize) + LabelGap;
    }
    // The game's judgement circle (144 pixels) around its normal head (128).
    constexpr float JudgementShare = 144.0F / 128;
    constexpr Color AreaFill = ui_colors::Rgb(0x0E1424), BandFill{.031F, .031F, .094F, 1};
    constexpr Color RangeWash{.3F, .61F, 1, .18F}, BarLine{1, 1, 1, .85F};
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

    // The lane's time axis: the ruler's kind of axis at the lane's note size, its current time on the judgement line.
    EditorTimeAxis LaneAxis(const IEditorContext &state, const RealtimeLane &lane)
    {
        return EditorTimeAxis::Realtime(state.Document().Timeline(), state.Score().realtimeZoom, lane.judgeX,
                                        state.TimeMilliseconds(), RealtimeNoteDiameter);
    }
} // namespace

std::pair<RhythmTime, RhythmTime> TaikoRealtimeView::ShownTimeRange(const IEditorContext &state,
                                                                    const EditorModeAreas &areas)
{
    const Rect &area = areas.edit;
    const auto axis = LaneAxis(state, RealtimeLaneIn(area));
    return {axis.TimeAt(area.x), axis.TimeAt(area.x + area.width)};
}

void TaikoRealtimeView::Draw(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                             const TextCatalog &catalog)
{
    const auto labels = TaikoEditor(catalog);
    const auto &timeline = state.Document().Timeline();
    const Rect area = mode.areas_.edit;
    const RealtimeLane lane = RealtimeLaneIn(area);
    const Rect band = lane.band;
    const float right = area.x + area.width, centerY = lane.centerY;
    // The measure numbers' row, then the long notes' captions' row, over the band.
    const float numbersY = band.y - RealtimeCaptionHeight * 2, captionsY = band.y - RealtimeCaptionHeight;
    const int division = state.Score().division;
    const float pixelScale = std::max(.001F, canvas.PixelScale());
    // Bar lines are 5 and grid ticks 2 device pixels wide at any window size.
    const float tickWidth = 2.0F / pixelScale, measureWidth = 5.0F / pixelScale;
    // The editor's time axis stays uniform across the speed effects (Scroll, Note, Overall).
    const auto axis = LaneAxis(state, lane);
    const float normalRadius = RealtimeNoteDiameter * .5F, bigRadius = normalRadius * 1.5F;
    canvas.Box(area, AreaFill);
    canvas.Box(band, BandFill);
    // A range an edit left off the clock or too fine is not drawn.
    const auto &range = state.NoteSelectionRange();
    if (range && !timeline.CheckPosition(range->first) && !timeline.CheckPosition(range->second))
    {
        const float first = axis.X(timeline.Compile(range->first));
        const float last = axis.X(timeline.Compile(range->second));
        const float left = std::clamp(std::min(first, last), area.x, right);
        const float end = std::clamp(std::max(first, last), area.x, right);
        canvas.Box({left, band.y, std::max(2.0F, end - left), band.height}, RangeWash);
        // Its gold edges, which a press grabs.
        for (const auto &[x, otherEdge] : {std::pair{first, range->second}, std::pair{last, range->first}})
        {
            if (x < area.x || x > right)
                continue;
            canvas.Box({x - 1, band.y, 2, band.height}, ui_colors::theme::Sun);
            mode.rangeEdgeHits_.push_back({{x - 5, band.y, 10, band.height}, otherEdge});
        }
    }
    std::int64_t currentMeasure{};
    if (auto refused = Assign(currentMeasure, MeasureNearTime(timeline, state.TimeMilliseconds())))
        return canvas.FailBuild(std::move(*refused));
    const auto gridBegin = std::max<std::int64_t>(0, currentMeasure - 1);
    float numbersFree = -std::numeric_limits<float>::infinity();
    const auto visibleBegin = axis.TimeAt(area.x - bigRadius);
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
        const bool barInLane = barX >= area.x && barX <= right;
        if (span.end > span.begin && barInLane)
        {
            if (canvas.DisplayValues().EffectValueAt(state.Document(), EffectCommandType::MeasureLineVisible,
                                                     span.sourceBegin) >= .5)
                canvas.Box({barX - measureWidth * .5F, band.y, measureWidth, band.height}, BarLine);
            canvas.Box({barX - MeasureMarkWidth * .5F, band.y - MeasureMarkHeight, MeasureMarkWidth, MeasureMarkHeight},
                       White);
            const float numberX = barX + MeasureNumberInset;
            if (numberX >= numbersFree)
            {
                const std::wstring number = std::to_wstring(m + 1);
                canvas.Text({numberX, numbersY, MeasureNumberWidth, RealtimeCaptionHeight}, number, LabelSize, White);
                numbersFree = LabelEnd(numberX, number);
            }
        }
        float lastDrawnX = -std::numeric_limits<float>::infinity();
        for (int i = 0; i < count; ++i)
        {
            const MusicalPosition p{m, {i, division}};
            if (auto refused = EditorMessage::From(timeline.CheckPosition(p)))
                return canvas.FailBuild(std::move(*refused));
            if (!timeline.IsPositionActive(p))
                continue;
            const float x = axis.X(timeline.Compile(p));
            if (x < area.x || x > right)
                continue;
            if (i != 0 && std::abs(x - lastDrawnX) >= tickWidth)
            {
                auto color = RealtimeTickColor(p.fraction);
                color.alpha = .55F;
                canvas.Box({x - tickWidth * .5F, band.y + band.height * .18F, tickWidth, band.height * .64F}, color);
                lastDrawnX = x;
            }
            grid_.push_back({x, p});
        }
    }
    // The current time stays on the judgement line across the whole area.
    canvas.Box({lane.judgeX - 1, area.y, 2, area.height}, ui_colors::theme::Sun);
    const float judgement = RealtimeNoteDiameter * JudgementShare;
    canvas.Image({lane.judgeX - judgement * .5F, centerY - judgement * .5F, judgement, judgement},
                 mode.SkinImage(canvas.Skin(), L"JudgementCircle"), White);
    std::optional<float> headX;
    float captionsFree = -std::numeric_limits<float>::infinity();
    // Borrowed from the visible notes, which live until this Draw returns.
    const PatternNote *realtimeHead{};
    const auto visibleNotes = mode.playable_.InTimeRange(state.Document(), state.DocumentKey(), visibleBegin, visibleEnd);
    heads_.clear();
    for (const auto *visible : visibleNotes)
    {
        const auto &n = *visible;
        const float x = axis.X(n.timing);
        bool joined = false;
        if (n.note.actionType == 1 && !headX)
        {
            headX = x;
            realtimeHead = &n.note;
        }
        if (n.note.actionType == 2 && headX && realtimeHead->keyType == n.note.keyType)
        {
            const float left = std::max(*headX, area.x), end = std::min(x, right);
            const bool big = IsBigRoll(realtimeHead->keyType);
            DrawLongNote(mode, canvas, state, *realtimeHead, n.note, {left, end, x, centerY});
            // Its caption runs over the band from the head's left edge.
            const float headRadius = big ? bigRadius : normalRadius;
            const float captionX = std::max(area.x + CaptionInset, *headX - headRadius);
            const bool shown = *headX >= area.x - headRadius && *headX <= right;
            if (shown && captionX >= captionsFree)
            {
                std::wstring caption = mode.LongNoteCaption(state.Document(), *realtimeHead, n.note, labels);
                captionsFree = LabelEnd(captionX, caption);
                canvas.Text({captionX, captionsY, CaptionWidth, RealtimeCaptionHeight}, std::move(caption), LabelSize,
                            White);
            }
            headX.reset();
            joined = true;
        }
        heads_.push_back({&n, x, joined});
    }
    for (const auto &[source, x, joined] : heads_)
    {
        const auto &n = *source;
        const bool big = IsBig(n.note.keyType);
        const float radius = big ? bigRadius : normalRadius;
        // A note partly in the area is drawn (the area's clip cuts it) and can be pressed: every grid position a press
        // can place at lies in the area, so no placed note is hidden.
        if (x < area.x - radius || x > right + radius)
            continue;
        mode.noteHits_.push_back({{x, centerY}, n.note.sourceOrder, n.note.position});
        // A long note's end shows the tail DrawLongNote drew, as in play and the score, and can still be pressed. An end
        // without its start has no other picture, so it stays a circle the player can find and delete.
        if (joined)
            continue;
        if (state.SelectedNoteIds().contains(n.note.sourceOrder))
            canvas.Box({x - radius - SelectionRing, centerY - radius - SelectionRing,
                        (radius + SelectionRing) * 2, (radius + SelectionRing) * 2},
                       ui_colors::theme::Sun, radius + SelectionRing);
        const float alpha = mode.Replacing(n.note.sourceOrder) ? TaikoEditorMode::ReplacedAlpha : 1;
        mode.Circle(canvas, x, centerY, TaikoEditorMode::VisualTool(n.note), radius, alpha);
    }
    // The sections a negative delay removes, over the notes and hatched across the whole band, as on the time axis.
    editor_cut_marks::MarkCuts(state.Document(), axis, area.x, right, band.y, band.y + band.height, band.height,
                               [&canvas](const Rect r, const Color c) { canvas.Box(r, c); });
}

void TaikoRealtimeView::DrawPlacement(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                                      const MusicalPosition begin, const MusicalPosition end, const int tool)
{
    // The same axis Draw used; the long note's pictures as DrawLongNote draws them, faded, and its head.
    const auto &timeline = state.Document().Timeline();
    const Rect area = mode.areas_.edit;
    const RealtimeLane lane = RealtimeLaneIn(area);
    const auto axis = LaneAxis(state, lane);
    const float centerY = lane.centerY, right = area.x + area.width;
    if (timeline.CheckPosition(begin) || timeline.CheckPosition(end))
        return;
    const float head = axis.X(timeline.Compile(begin)), tail = axis.X(timeline.Compile(end));
    const float radius = RealtimeNoteDiameter * .5F * (IsBig(tool) ? 1.5F : 1.0F);
    const float left = std::max(head, area.x), stop = std::min(tail, right);
    const bool tailShown = !LookOf(tool).focus && tail >= area.x - radius && tail <= right;
    static_cast<void>(mode.LongNoteParts(canvas, left, stop, centerY, tool, radius * 2, tailShown,
                                         TaikoEditorMode::PlacementAlpha));
    if (head >= area.x && head <= right)
        mode.Circle(canvas, head, centerY, tool, radius, TaikoEditorMode::PlacementAlpha);
}

void TaikoRealtimeView::DrawLongNote(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                                     const PatternNote &head, const PatternNote &tail, const LongNoteSpan span)
{
    // As the score draws it (TaikoEditorMode::LongNoteParts): the body over the band, the tail where its end is in
    // view (none for the notes play processes in the middle of the screen), and the ticks along it.
    const Rect area = mode.areas_.edit;
    const float right = area.x + area.width;
    const float radius = RealtimeNoteDiameter * .5F * (IsBig(head.keyType) ? 1.5F : 1);
    const float diameter = radius * 2;
    const int visual = TaikoEditorMode::VisualTool(head);
    // The tail stands at the end; an end past the area's right edge (clipped to it) has none drawn there.
    const bool tailShown = !LookOf(head.keyType).focus && span.end >= area.x - radius && span.end <= right;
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
    const auto axis = LaneAxis(state, RealtimeLaneIn(area));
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
        const bool inLane = x >= area.x && x <= right;
        if (!inLane || x - drawn < MinimumNoteTickGap)
            continue;
        mode.LongNoteTick(canvas, x, span.y, visual, tickSize, alpha);
        drawn = x;
    }
}

float TaikoRealtimeView::HitRadius() const noexcept
{
    return RealtimeNoteDiameter * .5F + 2;
}

std::optional<MusicalPosition> TaikoRealtimeView::PlacePosition(Point point) const
{
    if (grid_.empty())
        return {};
    return std::ranges::min_element(grid_, {}, [point](const auto &grid) { return std::abs(grid.first - point.x); })
        ->second;
}
