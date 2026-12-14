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
#include <tuple>
using namespace PhantomCore;

using namespace editor_ui;
using namespace taiko_editor_layout;
using namespace taiko_note_look;

const TaikoScoreView::Cell *TaikoScoreView::CellNear(Point point) const
{
    // The cell whose row band (number band to lane band plus half the row gap) holds the point.
    // A bar line belongs to the measure it starts; the row's outer margins to its first and last cells.
    const Cell *margin = nullptr;
    for (const auto &cell : cells_)
    {
        const bool row = point.y >= cell.top && point.y <= cell.laneTop + cell.laneHeight + 5;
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

void TaikoScoreView::Draw(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                          const TextCatalog &)
{
    // Score: the pattern alone, four measures per row with every beat the same width (taiko wiki
    // style). A YMP system break (---) starts a new row early. It follows the cursor and keeps one
    // row above the current one.
    const auto &timeline = state.Document().Timeline();
    const auto area = mode.areas_.score;
    constexpr float padX = 20, padY = 10, numberHeight = 16, gap = 10;
    const float lane = std::round(std::clamp((area.width - padX * 2) / MeasuresPerRow * .1F, 22.0F, 34.0F));
    const float pitch = numberHeight + lane + gap;
    const int rows = std::max(1, static_cast<int>((area.height - padY * 2 + gap) / pitch));
    normalRadius_ = lane * .5F * .74F;
    bigRadius_ = lane * .5F * 1.02F;
    const float indent = std::round(bigRadius_ + 4);
    const float cellWidth = (area.width - padX * 2 - indent * 2) / MeasuresPerRow;
    const auto current = MeasureNearTime(timeline, state.TimeMilliseconds());
    const auto &breaks = state.Document().Header().SystemBreakMeasures();
    const auto currentRow = ScoreRowStart(breaks, current);
    const auto first = currentRow == 0 ? std::int64_t{0} : ScoreRowStart(breaks, currentRow - 1);
    // Measure, row and column of every drawn cell, row by row.
    std::vector<std::tuple<std::int64_t, int, int>> cells;
    auto last = first;
    for (int row = 0; row < rows && last < MaximumMeasureCount; ++row)
    {
        const auto rowBegin = last;
        last = std::min(NextScoreRowStart(breaks, rowBegin), MaximumMeasureCount);
        for (auto m = rowBegin; m < last; ++m)
            cells.emplace_back(m, row, static_cast<int>(m - rowBegin));
    }
    const int subdivisions = state.Score().division;
    cells_.clear();
    for (std::size_t cell = 0; cell < cells.size(); ++cell)
    {
        const auto [m, row, column] = cells[cell];
        const float x0 = area.x + padX + indent + cellWidth * static_cast<float>(column);
        const float top = area.y + padY + pitch * static_cast<float>(row);
        const float laneTop = top + numberHeight;
        const bool rowStart = column == 0;
        const bool rowEnd = cell + 1 == cells.size() || std::get<2>(cells[cell + 1]) == 0;
        const float bandLeft = rowStart ? area.x + padX : x0;
        const float bandRight = rowEnd ? x0 + cellWidth + indent : x0 + cellWidth;
        cells_.push_back({m, x0, top, laneTop, cellWidth, lane, bandLeft, bandRight});
        canvas.Box({bandLeft, laneTop, bandRight - bandLeft, lane}, ui_colors::Rgb(0x141A2C));
        canvas.Box({bandLeft, laneTop, bandRight - bandLeft, 1}, {1, 1, 1, .07F});
        canvas.Box({bandLeft, laneTop + lane - 1, bandRight - bandLeft, 1}, {1, 1, 1, .07F});
        const long double length = std::max(1e-9L, timeline.MeasureLength(m).Value());
        const auto count = static_cast<int>(std::min<std::int64_t>(4096, GridStepsInMeasure(timeline, m, subdivisions)));
        // Beats and grid; positions cut away by a negative delay are washed red and do not snap.
        for (int i = 0; i < count; ++i)
        {
            const MusicalPosition p{m, {i, subdivisions}};
            const float x = x0 + cellWidth * static_cast<float>(p.fraction.Value() / length);
            if (!timeline.IsPositionActive(p))
            {
                const float next = x0 + cellWidth * static_cast<float>(std::min(1.0L, (i + 1.0L) / subdivisions / length));
                canvas.Box({x, laneTop, std::max(1.0F, next - x), lane}, ui_colors::Rgb(0xE5484D, .4F));
                continue;
            }
            grid_.push_back({{x, laneTop + lane * .5F}, p});
            if (i == 0)
                continue;
            const bool beat = IsQuarterNoteStep(i, subdivisions);
            canvas.Box({std::round(x), laneTop + (beat ? 0 : lane * .3F), 1, beat ? lane : lane * .4F},
                       {1, 1, 1, beat ? .22F : .08F});
        }
        const bool now = m == current;
        canvas.Box({std::round(x0), top + 2, now ? 2.0F : 1.5F, numberHeight + lane - 2},
                   now ? ui_colors::theme::Brand : ui_colors::Faded(ui_colors::theme::BrandDeep, .7F));
        canvas.Box({std::round(x0), laneTop, 2, lane}, White);
        canvas.Text({x0 + 5, top, 60, 14}, std::to_wstring(m + 1), now ? 14.0F : 13.0F,
                    now ? ui_colors::theme::Brand : ui_colors::Rgb(0x2A4269, .75F));
        if (now)
            canvas.Box({x0, laneTop + lane + 1, cellWidth, 3}, ui_colors::theme::Sun);
    }

    const auto visibleNotes = mode.playable_.InTimeRange(state.Document(), state.DocumentKey(), timeline.MeasureSpan(first).begin,
                                                         timeline.MeasureSpan(last).begin);
    DrawBodies(mode, canvas, state, visibleNotes);
    // Heads back to front, so an earlier note overlaps a later one as in the wiki scores.
    for (auto it = visibleNotes.rbegin(); it != visibleNotes.rend(); ++it)
    {
        const auto &n = (*it)->note;
        if (n.actionType == 2)
            continue;
        const auto point = PointOf(timeline, n.position);
        if (!point)
            continue;
        const int visual = TaikoEditorMode::VisualTool(n);
        const float radius = IsBig(n.keyType) ? bigRadius_ : normalRadius_;
        if (mode.inspector_.IsSelected(n.sourceOrder) || state.SelectedNoteIds().contains(n.sourceOrder))
            canvas.Box({point->x - radius - 4, point->y - radius - 4, (radius + 4) * 2, (radius + 4) * 2},
                       ui_colors::theme::Sun, radius + 4);
        canvas.Box({point->x - radius - 1, point->y - radius - 1, (radius + 1) * 2, (radius + 1) * 2}, White, radius + 1);
        canvas.Box({point->x - radius + 1, point->y - radius + 1, (radius - 1) * 2, (radius - 1) * 2}, ColorOf(visual),
                   radius - 1);
        if (n.keyType == static_cast<int>(TaikoNoteType::Buzz))
            canvas.Box({point->x - radius * .2F, point->y - radius * .55F, radius * .4F, radius * 1.1F}, White, 1);
        mode.noteHits_.push_back({*point, n.sourceOrder, n.position});
    }
    DrawRangeAndCursor(mode, canvas, state);
}

void TaikoScoreView::DrawBodies(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state,
                                std::span<const CompiledPatternNote *const> notes)
{
    // Long notes: a bar of the note's height through the cells, a round tail, and tick marks.
    const auto &timeline = state.Document().Timeline();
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
        const auto color = ColorOf(TaikoEditorMode::VisualTool(*head));
        for (auto m = head->position.measure; m <= n.position.measure; ++m)
        {
            const auto *cell = CellAt(m);
            if (!cell)
                continue;
            const long double length = std::max(1e-9L, timeline.MeasureLength(m).Value());
            const float from = m == head->position.measure ? static_cast<float>(head->position.fraction.Value() / length) : 0;
            const float to = m == n.position.measure ? static_cast<float>(n.position.fraction.Value() / length) : 1;
            const float middle = cell->laneTop + cell->laneHeight * .5F;
            const Rect body{cell->x0 + cell->width * from, middle - thickness * .5F, cell->width * (to - from), thickness};
            canvas.Box(body, color);
            canvas.Box({body.x, body.y, body.width, 1.5F}, {1, 1, 1, .9F});
            canvas.Box({body.x, body.y + body.height - 1.5F, body.width, 1.5F}, {1, 1, 1, .9F});
            mode.bodyHits_.push_back({body, head->sourceOrder});
        }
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
            for (int count = 0; position <= n.position && count < 1024; ++count)
            {
                if (const auto tick = PointOf(timeline, position))
                {
                    if (head->keyType == static_cast<int>(TaikoNoteType::Buzz))
                        canvas.Box({tick->x - 1.2F, tick->y - thickness * .38F, 2.4F, thickness * .76F}, White, 1);
                    else
                        canvas.Box({tick->x - 1.8F, tick->y - 1.8F, 3.6F, 3.6F}, White, 1.8F);
                }
                position = timeline.AddWholeNotes(position, step);
            }
        }
        head = nullptr;
    }
}

void TaikoScoreView::DrawRangeAndCursor(TaikoEditorMode &mode, IEditorModeDrawing &canvas, const IEditorContext &state)
{
    const auto &timeline = state.Document().Timeline();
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
            if (first)
            {
                canvas.Box({x - 1, cell.laneTop - 4, 2.5F, cell.laneHeight + 8}, ui_colors::theme::Sun);
                mode.rangeEdgeHits_.push_back({{x - 5, cell.laneTop - 8, 10, cell.laneHeight + 16}, range->second});
            }
            if (last)
            {
                canvas.Box({x + width - 1.5F, cell.laneTop - 4, 2.5F, cell.laneHeight + 8}, ui_colors::theme::Sun);
                mode.rangeEdgeHits_.push_back({{x + width - 5, cell.laneTop - 8, 10, cell.laneHeight + 16}, range->first});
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
        canvas.Box({point->x - 1, cell->laneTop - 4, 2.5F, cell->laneHeight + 8}, ui_colors::theme::Sun);
    }
}

std::optional<MusicalPosition> TaikoScoreView::PlacePosition(Point point) const
{
    const auto *cell = CellNear(point);
    if (!cell || point.x < cell->bandLeft || point.x > cell->bandRight)
        return {};
    const auto nearestGrid = std::ranges::min_element(grid_, {},
                                                      [&](const auto &g)
                                                      {
                                                          return g.second.measure == cell->measure
                                                                     ? std::abs(g.first.x - point.x)
                                                                     : std::numeric_limits<float>::infinity();
                                                      });
    if (nearestGrid == grid_.end() || nearestGrid->second.measure != cell->measure)
        return {};
    return nearestGrid->second;
}

std::optional<MusicalPosition> TaikoScoreView::DragPosition(Point point) const
{
    if (grid_.empty())
        return {};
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
    const auto measure = nearest->measure;
    const auto x = std::clamp(point.x, nearest->x0, nearest->x0 + nearest->width);
    const auto begin = std::ranges::lower_bound(grid_, measure, {}, [](const auto &g) { return g.second.measure; });
    const auto end = std::ranges::upper_bound(grid_, measure, {}, [](const auto &g) { return g.second.measure; });
    if (begin == end)
        return {};
    return std::min_element(begin, end, [x](const auto &a, const auto &b)
                            { return std::abs(a.first.x - x) < std::abs(b.first.x - x); })
        ->second;
}
