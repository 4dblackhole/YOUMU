#include "TaikoPreviewView.h"
#include "../../EditorSupport.h"
#include "../../EditorTimeAxis.h"
#include "Presentation/ModePresentation.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "TaikoEditorMode.h"
#include "TaikoEditorNoteLook.h"
#include <algorithm>
#include <limits>
using namespace PhantomCore;

using namespace editor_ui;
using namespace taiko_note_look;

void TaikoPreviewView::Draw(TaikoEditorMode &mode, IEditorModeCanvas &canvas, const IEditorContext &state, const TextCatalog &)
{
    const auto &document = state.Document();
    const auto &timeline = document.Timeline();
    const auto area = mode.areas_.score;
    constexpr float k = editor_layout::LaneScale, laneHeight = editor_layout::LaneHeight;
    canvas.Box(area, ui_colors::Rgb(0xBCD3F7));
    // The whole BG at its own ratio inside the area (user decision); the play offset does not apply here.
    if (!mode.areas_.background.empty())
        canvas.ContainedImage(area, mode.areas_.background, White);
    canvas.Box(area, ui_colors::Rgb(0xF0F8FF, .32F));
    const float gearTop = std::round(area.y + area.height * .5F - 160);
    const float panelTop = gearTop + 4, panelLeft = area.x + 28;
    const Rect lane{panelLeft + laneHeight, panelTop, area.x + area.width - panelLeft - laneHeight, laneHeight};
    const float judgeX = lane.x + laneHeight * .5F, centerY = panelTop + laneHeight * .5F;
    canvas.Box({area.x, gearTop, area.width, 160}, ui_colors::theme::Brand);
    canvas.Image({panelLeft, panelTop, laneHeight, laneHeight}, mode.SkinImage(canvas.Skin(), L"InputPanel"),
                 ui_colors::Rgb(0xBAD1ED));
    canvas.Box(lane, ui_colors::Rgb(0x080818));

    const auto now = Microseconds(state.TimeMilliseconds());
    const auto axis = EditorTimeAxis::Realtime(timeline, 1, judgeX, state.TimeMilliseconds());
    // Distance: Whole integrated over time (as in play), times each note's fixed Separate multiplier.
    const auto xAt = [&](RhythmTime time, double separate) {
        return judgeX + static_cast<float>(document.ScrollDistance(time, now) * axis.pixelsPerMicrosecond * separate);
    };
    const auto visibleEnd = now + RhythmDuration{10'000'000};
    for (auto m = MeasureNearTime(timeline, state.TimeMilliseconds()); m < MaximumMeasureCount; ++m)
    {
        const auto span = timeline.MeasureSpan(m);
        if (span.begin > visibleEnd)
            break;
        if (span.end <= span.begin || span.begin < now)
            continue;
        if (document.EffectValueAt(EffectCommandType::MeasureLineVisible, span.sourceBegin) < .5)
            continue;
        const float x = xAt(span.begin, document.EffectValueAt(EffectCommandType::NoteSpeed, span.sourceBegin));
        if (x > lane.x + lane.width)
            break;
        canvas.Box({x - 1, lane.y, 2, lane.height}, ui_colors::Rgb(0xC7D9E6, .5F));
    }
    const float judgement = 144 * k;
    canvas.Image({judgeX - judgement * .5F, centerY - judgement * .5F, judgement, judgement},
                 mode.SkinImage(canvas.Skin(), L"JudgementCircle"), White);

    // The automatic performance: notes reached in the last 90 ms light their keys; the combo counts every note
    // reached from the start. The chart's pairing counts them without visiting them when it can; then the notes
    // before the last 90 ms are neither lit nor drawn, and the query starts there.
    constexpr RhythmDuration LightTime{90'000};
    const auto reached = mode.playable_.ReachedBy(document, now);
    const auto queryBegin = reached ? now - LightTime : RhythmTime{std::numeric_limits<RhythmTime::rep>::min() / 2};
    const auto notes = mode.playable_.InTimeRange(document, queryBegin, visibleEnd);
    std::array<bool, 4> lit{};
    int combo = reached ? reached->count : 0;
    std::optional<RhythmTime> lastHit = reached ? reached->last : std::nullopt;
    for (const auto *played : notes)
    {
        const auto &note = *played;
        if (note.note.actionType == 2 || note.timing > now)
            continue;
        if (!reached)
        {
            ++combo;
            lastHit = note.timing;
        }
        if (now - note.timing >= LightTime)
            continue;
        const bool kat = note.note.keyType == static_cast<int>(TaikoNoteType::Kat) ||
                         note.note.keyType == static_cast<int>(TaikoNoteType::BigKat);
        const bool both = IsBig(note.note.keyType);
        const bool left = note.note.sourceOrder % 2 == 1;
        if (both || left)
            lit[kat ? 0 : 1] = true;
        if (both || !left)
            lit[kat ? 3 : 2] = true;
    }
    const auto &faces = TaikoPresentation.keyOverlay->faces;
    for (std::size_t i = 0; i < faces.size() && i < lit.size(); ++i)
    {
        const auto &face = faces[i];
        const Rect bounds{panelLeft + face.sourceBounds.x * k, panelTop + face.sourceBounds.y * k,
                          face.sourceBounds.width * k, face.sourceBounds.height * k};
        auto tint = face.tint;
        if (lit[i])
        {
            canvas.Image({bounds.x - 10 * k * .5F, bounds.y - 10 * k * .5F, 49 * k, 80 * k}, mode.SkinImage(canvas.Skin(), L"KeyLight"),
                         face.tint);
            tint = {std::min(1.0F, tint.red * 1.38F + .1F), std::min(1.0F, tint.green * 1.38F + .1F),
                    std::min(1.0F, tint.blue * 1.38F + .1F), 1};
        }
        canvas.Image(bounds, mode.SkinImage(canvas.Skin(), std::wstring(face.skinImage.begin(), face.skinImage.end())),
                     tint);
    }
    // Combo under the keys, centred on the panel.
    const auto comboText = std::to_wstring(combo);
    const float comboWidth = EstimateTextWidth(comboText, 26);
    canvas.Text({panelLeft + (laneHeight - comboWidth) * .5F, panelTop + 104, comboWidth + 4, 30}, comboText, 26,
                ui_colors::theme::Ink);
    canvas.Text({panelLeft + (laneHeight - EstimateTextWidth(L"Combo", 12)) * .5F, panelTop + 134, 60, 16}, L"Combo", 12,
                ui_colors::theme::InkSoft);

    // Notes: passed ones disappear; a long note's head waits at the judgement circle while it lasts.
    std::optional<std::pair<const CompiledPatternNote *, float>> open;
    heads_.clear();
    for (const auto *played : notes)
    {
        const auto &note = *played;
        const auto &n = note.note;
        if (n.actionType == 1)
        {
            open.emplace(&note, xAt(note.timing, note.scrollMultiplier));
            continue;
        }
        if (n.actionType == 2 && open)
        {
            const auto *head = open->first;
            const float end = xAt(note.timing, head->scrollMultiplier);
            if (note.timing >= now)
            {
                const float start = std::max(judgeX, open->second);
                const bool big = IsBigRoll(head->note.keyType);
                const float thickness = EditorTimeAxis::NormalHeadDiameter * (big ? 1.5F : 1) * .75F;
                if (end > start && !LookOf(head->note.keyType).focus)
                    canvas.Box({start, centerY - thickness * .5F, std::min(end, lane.x + lane.width) - start, thickness},
                               ui_colors::Rgb(0xFFA31F), thickness * .5F);
                heads_.emplace_back(head, start);
            }
            open.reset();
            continue;
        }
        if (note.timing >= now)
            heads_.emplace_back(&note, xAt(note.timing, note.scrollMultiplier));
    }
    for (auto it = heads_.rbegin(); it != heads_.rend(); ++it)
    {
        const auto &[note, x] = *it;
        const float radius = EditorTimeAxis::NormalHeadDiameter * .5F * (IsBig(note->note.keyType) ? 1.5F : 1);
        if (x - radius > lane.x + lane.width || x + radius < lane.x)
            continue;
        mode.Circle(canvas, x, centerY, TaikoEditorMode::VisualTool(note->note), radius);
    }
    if (lastHit && now - *lastHit < RhythmDuration{300'000})
    {
        const float fade = 1 - static_cast<float>((now - *lastHit).count()) / 300'000.0F;
        canvas.Text({judgeX - 40, panelTop + 6, 80, 26}, L"MAX", 22, {1, 1, 1, fade});
    }
}
