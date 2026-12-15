#include "TaikoScoreView.h"
#include "../../EditorSupport.h"
#include "../../EditorTime.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "Taiko/Submodules/TaikoNoteOptions.h"
#include "TaikoEditorLayout.h"
#include "TaikoEditorMode.h"
#include "TaikoEditorNoteLook.h"
#include <algorithm>
#include <cmath>
#include <limits>
using namespace PhantomCore;

using namespace editor_ui;
using namespace taiko_editor_layout;
using namespace taiko_note_look;
using namespace taiko_score;

namespace
{
    // Grid ticks closer than this on screen are left out (their positions still snap); beats are always drawn.
    constexpr float MinimumTickGap = 3;
    // The press area of a range edge on screen, whatever the zoom.
    constexpr float EdgeGrab = 5;
} // namespace

const TaikoScoreView::Cell *TaikoScoreView::CellNear(Point point) const
{
    // The cell whose row band (number band to lane band plus half the row gap) holds the point.
    // A bar line belongs to the measure it starts; the row's outer margins to its first and last cells.
    const Cell *margin = nullptr;
    for (const auto &cell : cells_)
    {
        const bool row = point.y >= cell.top && point.y <= cell.rowBottom;
        if (!row)
            continue;
        if (point.x >= cell.x0 && point.x < cell.x0 + cell.width)
            return &cell;
        if (point.x >= cell.bandLeft && point.x <= cell.bandRight)
            margin = &cell;
    }
    return margin;
}

const TaikoScoreView::Cell *TaikoScoreView::CellAt(std::int64_t measure) const
{
    const auto found = std::ranges::find(cells_, measure, &Cell::measure);
    return found == cells_.end() ? nullptr : &*found;
}

std::optional<Point> TaikoScoreView::PointOf(const MusicalTimeline &timeline, MusicalPosition position) const
{
    const auto *cell = CellAt(position.measure);
    if (!cell)
        return std::nullopt;
    const long double length = std::max(1e-9L, timeline.MeasureLength(position.measure).Value());
    return Point{cell->x0 + cell->width * static_cast<float>(position.fraction.Value() / length),
                 cell->laneTop + cell->laneHeight * .5F};
}

std::span<const std::pair<Point, MusicalPosition>> TaikoScoreView::GridOf(const std::int64_t measure) const
{
    const auto byMeasure = [](const auto &g) { return g.second.measure; };
    const auto begin = std::ranges::lower_bound(grid_, measure, {}, byMeasure);
    const auto end = std::ranges::upper_bound(grid_, measure, {}, byMeasure);
    return {begin, end};
}

bool TaikoScoreView::RowInView(const std::int64_t row, const RowGeometry &rows, const bool whole) const noexcept
{
    // The row's number band and lane band against the view's height in content units.
    const double top = RowTop(row, rows), bottom = top + rows.numberHeight + LaneHeight;
    const double viewTop = view_.y, viewBottom = view_.y + (area_ ? area_->height : 0) / view_.Zoom();
    if (whole)
        return top >= viewTop && bottom <= viewBottom;
    return bottom > viewTop && top < viewBottom;
}

std::optional<EditorScoreScroll> TaikoScoreView::Scroll() const noexcept
{
    if (!area_)
        return std::nullopt;
    EditorScoreScroll scroll;
    scroll.offset = view_.y;
    scroll.view = area_->height / view_.Zoom();
    scroll.content = contentHeight_;
    scroll.current = currentMiddle_;
    scroll.row = RowsAt(view_.Zoom()).pitch;
    scroll.zoomIn = view_.zoom + 1 < Zooms.size();
    scroll.zoomOut = view_.zoom > 0;
    return scroll;
}

bool TaikoScoreView::ScrollTo(const double offset) noexcept
{
    if (!area_)
        return false;
    const auto before = view_;
    view_.y = offset;
    view_.Clamp({area_->width, area_->height}, contentHeight_);
    return view_.y != before.y;
}

bool TaikoScoreView::ZoomBy(const int direction, const std::optional<Point> anchor) noexcept
{
    if (!area_)
        return false;
    const Point at = anchor ? Point{anchor->x - area_->x, anchor->y - area_->y}
                            : Point{area_->width * .5F, area_->height * .5F};
    if (!view_.ZoomBy(direction, at))
        return false;
    // The content's height follows the rows' pitch; the next draw measures it again.
    contentHeight_ = std::numeric_limits<double>::max();
    view_.Clamp({area_->width, area_->height}, contentHeight_);
    return true;
}

bool TaikoScoreView::Pan(const Point delta) noexcept
{
    if (!area_)
        return false;
    const auto before = view_;
    view_.Pan(delta);
    view_.Clamp({area_->width, area_->height}, contentHeight_);
    return view_.x != before.x || view_.y != before.y;
}

void TaikoScoreView::Draw(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                          const TextCatalog &)
{
    // Score: the pattern alone, four measures per row with every beat the same width (taiko wiki style). A YMP system
    // break (---) starts a new row early. Rows run a screen past the later of the timeline's end and the cursor.
    const auto &timeline = state.Document().Timeline();
    const Rect area = mode.areas_.score;
    area_ = area;
    pixel_ = 1 / std::max(.001F, canvas.PixelScale());
    const float zoom = view_.Zoom();
    const auto rows = RowsAt(zoom);
    normalRadius_ = LaneHeight * .5F * NormalShare * zoom;
    bigRadius_ = LaneHeight * .5F * BigShare * zoom;
    const auto &breaks = state.Document().Header().SystemBreakMeasures();
    const auto current = MeasureNearTime(timeline, state.TimeMilliseconds());
    const auto currentRow = ScoreRowIndex(breaks, current);
    const auto end = FindMeasureNearTime(timeline, state.TimelineRangeMilliseconds().second);
    const auto endMeasure = std::max(current, std::holds_alternative<std::int64_t>(end) ? std::get<std::int64_t>(end)
                                                                                        : MaximumMeasureCount - 1);
    const double viewHeight = area.height / zoom;
    const auto screenRows = static_cast<std::int64_t>(std::ceil(viewHeight / rows.pitch));
    const auto rowCount = std::min(ScoreRowIndex(breaks, endMeasure) + 1 + screenRows,
                                   ScoreRowIndex(breaks, MaximumMeasureCount - 1) + 1);
    contentHeight_ = ContentHeight(rowCount, rows);
    currentMiddle_ = RowTop(currentRow, rows) + (rows.numberHeight + LaneHeight) * .5;
    // The cursor's row with one row above it, as the score opens.
    const auto inView = [&](const std::int64_t row, const bool whole) { return RowInView(row, rows, whole); };
    if (follow_.Reveal(currentRow, state.Seeks(), inView))
        view_.y = RowTop(currentRow, rows) - PadY - (currentRow > 0 ? rows.pitch : 0);
    view_.Clamp({area.width, area.height}, contentHeight_);

    const auto firstRow = std::max<std::int64_t>(0, static_cast<std::int64_t>(std::floor((view_.y - PadY) / rows.pitch)));
    const auto lastRow = std::min(rowCount - 1, static_cast<std::int64_t>(std::floor((view_.y + viewHeight - PadY) / rows.pitch)));
    const auto first = ScoreRowMeasure(breaks, firstRow);
    const auto last = DrawCells(canvas, state, rows, firstRow, lastRow, current);
    const auto visibleNotes = mode.playable_.InTimeRange(state.Document(), state.DocumentKey(),
                                                         timeline.MeasureSpan(first).begin, timeline.MeasureSpan(last).begin);
    DrawBodies(mode, canvas, state, visibleNotes);
    DrawHeads(mode, canvas, state, visibleNotes);
    DrawRangeAndCursor(mode, canvas, state);
}

std::int64_t TaikoScoreView::DrawCells(IEditorModeDrawing &canvas, const IEditorContext &state, const RowGeometry &rows,
                                       const std::int64_t firstRow, const std::int64_t lastRow, const std::int64_t current)
{
    const auto &timeline = state.Document().Timeline();
    const auto &breaks = state.Document().Header().SystemBreakMeasures();
    const Rect area = *area_;
    const float zoom = view_.Zoom();
    // Content units to the screen.
    const auto screenX = [&](const double x) { return area.x + static_cast<float>((x - view_.x) * zoom); };
    const auto screenY = [&](const double y) { return area.y + static_cast<float>((y - view_.y) * zoom); };
    // The lane runs a big note's radius past the row's first and last bar lines, so notes on them stay on the band.
    const float indent = std::round(LaneHeight * .5F * BigShare + 4);
    const float cellWidth = (area.width - PadX * 2 - indent * 2) / MeasuresPerRow;
    const float lane = LaneHeight * zoom, numbers = rows.numberHeight * zoom;
    const int subdivisions = state.Score().division;
    cells_.clear();
    auto measure = ScoreRowMeasure(breaks, firstRow);
    for (auto row = firstRow; row <= lastRow && measure < MaximumMeasureCount; ++row)
    {
        const auto rowEnd = std::min(NextScoreRowStart(breaks, measure), MaximumMeasureCount);
        const float top = screenY(RowTop(row, rows)), laneTop = top + numbers;
        for (auto m = measure; m < rowEnd; ++m)
        {
            const auto column = static_cast<float>(m - measure);
            const float x0 = screenX(PadX + indent + cellWidth * column), width = cellWidth * zoom;
            const bool rowStart = m == measure, rowLast = m + 1 == rowEnd;
            const float bandLeft = rowStart ? screenX(PadX) : x0;
            const float bandRight = rowLast ? x0 + width + indent * zoom : x0 + width;
            cells_.push_back({m, x0, top, laneTop, width, lane, bandLeft, bandRight, laneTop + lane + RowGap * .5F * zoom});
            canvas.Box({bandLeft, laneTop, bandRight - bandLeft, lane}, ui_colors::Rgb(0x141A2C));
            canvas.Box({bandLeft, laneTop, bandRight - bandLeft, Line(1)}, {1, 1, 1, .07F});
            canvas.Box({bandLeft, laneTop + lane - Line(1), bandRight - bandLeft, Line(1)}, {1, 1, 1, .07F});
            const long double length = std::max(1e-9L, timeline.MeasureLength(m).Value());
            const auto count = static_cast<int>(std::min<std::int64_t>(4096, GridStepsInMeasure(timeline, m, subdivisions)));
            // Beats and grid; positions cut away by a negative delay are washed red and do not snap.
            float drawnTick = x0;
            for (int i = 0; i < count; ++i)
            {
                const MusicalPosition p{m, {i, subdivisions}};
                const float x = x0 + width * static_cast<float>(p.fraction.Value() / length);
                if (!timeline.IsPositionActive(p))
                {
                    const float next = x0 + width * static_cast<float>(std::min(1.0L, (i + 1.0L) / subdivisions / length));
                    canvas.Box({x, laneTop, std::max(pixel_, next - x), lane}, ui_colors::Rgb(0xE5484D, .4F));
                    continue;
                }
                grid_.push_back({{x, laneTop + lane * .5F}, p});
                const bool beat = IsQuarterNoteStep(i, subdivisions);
                if (i == 0 || (!beat && x - drawnTick < MinimumTickGap))
                    continue;
                drawnTick = x;
                canvas.Box({std::round(x), laneTop + (beat ? 0 : lane * .3F), Line(1), beat ? lane : lane * .4F},
                           {1, 1, 1, beat ? .22F : .08F});
            }
            const bool now = m == current;
            canvas.Box({std::round(x0), top + Line(2), Line(now ? 2.0F : 1.5F), numbers + lane - Line(2)},
                       now ? ui_colors::theme::Brand : ui_colors::Faded(ui_colors::theme::BrandDeep, .7F));
            canvas.Box({std::round(x0), laneTop, Line(2), lane}, White);
            // The row's end: a thick bar line.
            if (rowLast)
                canvas.Box({x0 + width - Line(EndLineWidth) * .5F, laneTop, Line(EndLineWidth), lane}, White);
            const float size = (now ? rows.numberSize + 1 : rows.numberSize) * zoom;
            canvas.Text({x0 + 5 * zoom, top, width - 5 * zoom, numbers}, std::to_wstring(m + 1), size,
                        now ? ui_colors::theme::Brand : ui_colors::Rgb(0x2A4269, .75F));
            if (now)
                canvas.Box({x0, laneTop + lane + Line(1), width, Line(3)}, ui_colors::theme::Sun);
        }
        measure = rowEnd;
    }
    return measure;
}

void TaikoScoreView::DrawHeads(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                               std::span<const CompiledPatternNote *const> notes)
{
    // Heads back to front, so an earlier note overlaps a later one as in the wiki scores.
    const auto &timeline = state.Document().Timeline();
    const float ring = Line(1), halo = 4 * view_.Zoom();
    for (auto it = notes.rbegin(); it != notes.rend(); ++it)
    {
        const auto &n = (*it)->note;
        if (n.actionType == 2)
            continue;
        const auto point = PointOf(timeline, n.position);
        if (!point)
            continue;
        const int visual = TaikoEditorMode::VisualTool(n);
        const float radius = IsBig(n.keyType) ? bigRadius_ : normalRadius_;
        const float alpha = mode.Replacing(n.sourceOrder) ? TaikoEditorMode::ReplacedAlpha : 1;
        const auto faded = [alpha](Color color) {
            color.alpha *= alpha;
            return color;
        };
        if (state.SelectedNoteIds().contains(n.sourceOrder))
            canvas.Box({point->x - radius - halo, point->y - radius - halo, (radius + halo) * 2, (radius + halo) * 2},
                       ui_colors::theme::Sun, radius + halo);
        canvas.Box({point->x - radius - ring, point->y - radius - ring, (radius + ring) * 2, (radius + ring) * 2},
                   faded(White), radius + ring);
        canvas.Box({point->x - radius + ring, point->y - radius + ring, (radius - ring) * 2, (radius - ring) * 2},
                   faded(ColorOf(visual)), radius - ring);
        if (n.keyType == static_cast<int>(TaikoNoteType::Buzz))
            canvas.Box({point->x - radius * .2F, point->y - radius * .55F, radius * .4F, radius * 1.1F}, White, 1);
        mode.noteHits_.push_back({*point, n.sourceOrder, n.position});
    }
}

void TaikoScoreView::DrawBodies(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                                std::span<const CompiledPatternNote *const> notes)
{
    // Long notes: a bar of the note's height through the cells, a round tail, and tick marks.
    const auto &timeline = state.Document().Timeline();
    const float zoom = view_.Zoom();
    // Borrowed from `notes`, which outlive this call.
    const PatternNote *head{};
    for (const auto *compiled : notes)
    {
        const auto &n = compiled->note;
        if (n.actionType == 1 && !head)
        {
            head = &n;
            continue;
        }
        if (n.actionType != 2 || !head || head->keyType != n.keyType)
            continue;
        const float radius = IsBig(head->keyType) ? bigRadius_ : normalRadius_;
        const float thickness = radius * 2 * .82F;
        auto color = ColorOf(TaikoEditorMode::VisualTool(*head));
        color.alpha *= mode.Replacing(head->sourceOrder) ? TaikoEditorMode::ReplacedAlpha : 1;
        DrawBar(canvas, timeline, head->position, n.position, thickness, color, head->sourceOrder, mode);
        const bool focus = LookOf(head->keyType).focus;
        if (const auto tail = PointOf(timeline, n.position); tail && !focus)
            canvas.Box({tail->x - thickness * .5F, tail->y - thickness * .5F, thickness, thickness}, color, thickness * .5F);
        std::vector<Diagnostic> diagnostics;
        const bool ticked = UsesTickDivision(head->keyType);
        const auto division = ticked ? ReadPositiveOption(*head, TickDivision, 16, diagnostics) : std::nullopt;
        if (division)
        {
            const auto step = Rational{1, static_cast<std::int64_t>(*division)};
            auto position = timeline.AddWholeNotes(head->position, step);
            const float dot = 1.8F * zoom;
            for (int count = 0; position <= n.position && count < 1024; ++count)
            {
                if (const auto tick = PointOf(timeline, position))
                {
                    if (head->keyType == static_cast<int>(TaikoNoteType::Buzz))
                        canvas.Box({tick->x - 1.2F * zoom, tick->y - thickness * .38F, 2.4F * zoom, thickness * .76F},
                                   White, 1);
                    else
                        canvas.Box({tick->x - dot, tick->y - dot, dot * 2, dot * 2}, White, dot);
                }
                position = timeline.AddWholeNotes(position, step);
            }
        }
        head = nullptr;
    }
}

void TaikoScoreView::DrawBar(IEditorModeDrawing &canvas, const MusicalTimeline &timeline, const MusicalPosition begin,
                             const MusicalPosition end, const float thickness, const Color color,
                             const std::optional<std::size_t> hit, TaikoEditorMode &mode)
{
    const float edge = Line(1.5F);
    for (auto m = begin.measure; m <= end.measure; ++m)
    {
        const auto *cell = CellAt(m);
        if (!cell)
            continue;
        const long double length = std::max(1e-9L, timeline.MeasureLength(m).Value());
        const float from = m == begin.measure ? static_cast<float>(begin.fraction.Value() / length) : 0;
        const float to = m == end.measure ? static_cast<float>(end.fraction.Value() / length) : 1;
        const float middle = cell->laneTop + cell->laneHeight * .5F;
        const Rect body{cell->x0 + cell->width * from, middle - thickness * .5F, cell->width * (to - from), thickness};
        canvas.Box(body, color);
        canvas.Box({body.x, body.y, body.width, edge}, {1, 1, 1, .9F * color.alpha});
        canvas.Box({body.x, body.y + body.height - edge, body.width, edge}, {1, 1, 1, .9F * color.alpha});
        if (hit)
            mode.bodyHits_.push_back({body, *hit});
    }
}

void TaikoScoreView::DrawPlacement(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                                   const MusicalPosition begin, const MusicalPosition end, const int tool)
{
    const auto &timeline = state.Document().Timeline();
    const float radius = IsBig(tool) ? bigRadius_ : normalRadius_;
    auto color = ColorOf(tool);
    color.alpha *= TaikoEditorMode::PlacementAlpha;
    DrawBar(canvas, timeline, begin, end, radius * 2 * .82F, color, std::nullopt, mode);
    for (const auto &position : {end, begin})
        if (const auto point = PointOf(timeline, position))
            canvas.Box({point->x - radius, point->y - radius, radius * 2, radius * 2}, color, radius);
}

void TaikoScoreView::DrawRangeAndCursor(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state)
{
    const auto &timeline = state.Document().Timeline();
    const float zoom = view_.Zoom(), mark = Line(2.5F), over = 4 * zoom;
    if (const auto &range = state.NoteSelectionRange())
        for (const auto &cell : cells_)
        {
            if (cell.measure < range->first.measure || cell.measure > range->second.measure)
                continue;
            const long double length = std::max(1e-9L, timeline.MeasureLength(cell.measure).Value());
            const bool first = cell.measure == range->first.measure, last = cell.measure == range->second.measure;
            const float from = first ? static_cast<float>(range->first.fraction.Value() / length) : 0;
            const float to = last ? static_cast<float>(range->second.fraction.Value() / length) : 1;
            const float x = cell.x0 + cell.width * from, width = cell.width * (to - from);
            canvas.Box({x, cell.laneTop, width, cell.laneHeight}, {.3F, .61F, 1, .28F});
            const Rect grab{0, cell.laneTop - over * 2, EdgeGrab * 2, cell.laneHeight + over * 4};
            if (first)
            {
                canvas.Box({x - mark * .4F, cell.laneTop - over, mark, cell.laneHeight + over * 2}, ui_colors::theme::Sun);
                mode.rangeEdgeHits_.push_back({{x - EdgeGrab, grab.y, grab.width, grab.height}, range->second});
            }
            if (last)
            {
                canvas.Box({x + width - mark * .6F, cell.laneTop - over, mark, cell.laneHeight + over * 2},
                           ui_colors::theme::Sun);
                mode.rangeEdgeHits_.push_back({{x + width - EdgeGrab, grab.y, grab.width, grab.height}, range->first});
            }
        }
    // The playhead: the cursor's beat in its measure.
    const auto whole = timeline.WholeNotesAtTime(Microseconds(state.TimeMilliseconds()));
    if (whole < 0)
        return;
    const auto position = timeline.PositionAtWholeNotes(Rational{static_cast<std::int64_t>(std::floor(whole * 3840)), 3840});
    if (const auto point = PointOf(timeline, position))
    {
        const auto *cell = CellAt(position.measure);
        canvas.Box({point->x - mark * .4F, cell->laneTop - over, mark, cell->laneHeight + over * 2}, ui_colors::theme::Sun);
    }
}

std::optional<MusicalPosition> TaikoScoreView::PlacePosition(Point point) const
{
    const auto *cell = CellNear(point);
    if (!cell || point.x < cell->bandLeft || point.x > cell->bandRight)
        return {};
    const auto grid = GridOf(cell->measure);
    const auto nearest = std::ranges::min_element(grid, {}, [&](const auto &g) { return std::abs(g.first.x - point.x); });
    if (nearest == grid.end())
        return {};
    return nearest->second;
}

std::optional<MusicalPosition> TaikoScoreView::DragPosition(Point point) const
{
    // Dragging past a row edge keeps snapping inside the nearest drawn measure.
    const Cell *nearest = nullptr;
    float distance = std::numeric_limits<float>::infinity();
    for (const auto &cell : cells_)
    {
        const float dx = std::max({cell.bandLeft - point.x, 0.0F, point.x - cell.bandRight});
        const float dy = std::max({cell.top - point.y, 0.0F, point.y - (cell.laneTop + cell.laneHeight)});
        if (dx + dy < distance)
        {
            distance = dx + dy;
            nearest = &cell;
        }
    }
    if (!nearest)
        return {};
    const auto x = std::clamp(point.x, nearest->x0, nearest->x0 + nearest->width);
    const auto grid = GridOf(nearest->measure);
    const auto closest = std::ranges::min_element(grid, {}, [x](const auto &g) { return std::abs(g.first.x - x); });
    if (closest == grid.end())
        return {};
    return closest->second;
}
