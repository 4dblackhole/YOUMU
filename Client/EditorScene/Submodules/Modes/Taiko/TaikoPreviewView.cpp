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

// The play gear Preview draws in the score area: the input panel at the left, the lane to its right.
struct TaikoPreviewView::Gear
{
    float panelLeft{}, panelTop{};
    Rect lane;
    // The judgement circle's centre.
    float judgeX{}, centerY{};
};

// Where a time sits on the lane: Whole integrated over time (as in play), times each note's fixed Separate multiplier.
struct TaikoPreviewView::Scroll
{
    const IEditorDocument &document;
    RhythmTime now;
    double nowMilliseconds{};
    long double pixelsPerMicrosecond{};
    float judgeX{};
    [[nodiscard]] float X(RhythmTime time, double separate) const
    {
        return judgeX + static_cast<float>(document.ScrollDistance(time, now) * pixelsPerMicrosecond * separate);
    }
};

// The automatic performance up to now: the keys notes reached in the last 90 ms light, the combo of every note
// reached from the start, and when the last of them was reached.
struct TaikoPreviewView::AutoPlay
{
    std::array<bool, 4> lit{};
    int combo{};
    std::optional<RhythmTime> lastHit;
};

namespace
{
    constexpr float k = editor_layout::LaneScale, laneHeight = editor_layout::LaneHeight;
    constexpr RhythmDuration LightTime{90'000};
} // namespace

void TaikoPreviewView::Draw(TaikoEditorMode &mode, IEditorModeCanvas &canvas, const IEditorContext &state, const TextCatalog &)
{
    const auto &document = state.Document();
    const auto gear = DrawGear(mode, canvas);
    const auto now = Microseconds(state.TimeMilliseconds());
    const auto axis = EditorTimeAxis::Realtime(document.Timeline(), 1, gear.judgeX, state.TimeMilliseconds());
    const Scroll scroll{document, now, state.TimeMilliseconds(), axis.pixelsPerMicrosecond, gear.judgeX};
    DrawMeasureLines(canvas, gear, scroll);
    const float judgement = 144 * k;
    canvas.Image({gear.judgeX - judgement * .5F, gear.centerY - judgement * .5F, judgement, judgement},
                 mode.SkinImage(canvas.Skin(), L"JudgementCircle"), White);

    // The chart's pairing counts the reached notes without visiting them when it can; then the notes before the
    // last 90 ms are neither lit nor drawn, and the query starts there.
    const auto reached = mode.playable_.ReachedBy(document, state.DocumentKey(), now);
    const auto queryBegin = reached ? now - LightTime : RhythmTime{std::numeric_limits<RhythmTime::rep>::min() / 2};
    const auto notes = mode.playable_.InTimeRange(document, state.DocumentKey(), queryBegin, now + RhythmDuration{10'000'000});
    const auto play = Perform(notes, reached, now);
    DrawKeys(mode, canvas, gear, play);
    DrawNotes(mode, canvas, gear, scroll, notes);
    if (play.lastHit && now - *play.lastHit < RhythmDuration{300'000})
    {
        const float fade = 1 - static_cast<float>((now - *play.lastHit).count()) / 300'000.0F;
        canvas.Text({gear.judgeX - 40, gear.panelTop + 6, 80, 26}, L"MAX", 22, {1, 1, 1, fade});
    }
}

TaikoPreviewView::Gear TaikoPreviewView::DrawGear(TaikoEditorMode &mode, IEditorModeCanvas &canvas)
{
    const auto area = mode.areas_.score;
    canvas.Box(area, ui_colors::Rgb(0xBCD3F7));
    // The whole BG at its own ratio inside the area (user decision); the play offset does not apply here.
    if (!mode.areas_.background.empty())
        canvas.ContainedImage(area, mode.areas_.background, White);
    canvas.Box(area, ui_colors::Rgb(0xF0F8FF, .32F));
    const float gearTop = std::round(area.y + area.height * .5F - 160);
    Gear gear;
    gear.panelTop = gearTop + 4;
    gear.panelLeft = area.x + 28;
    gear.lane = {gear.panelLeft + laneHeight, gear.panelTop, area.x + area.width - gear.panelLeft - laneHeight,
                 laneHeight};
    gear.judgeX = gear.lane.x + laneHeight * .5F;
    gear.centerY = gear.panelTop + laneHeight * .5F;
    canvas.Box({area.x, gearTop, area.width, 160}, ui_colors::theme::Brand);
    canvas.Image({gear.panelLeft, gear.panelTop, laneHeight, laneHeight}, mode.SkinImage(canvas.Skin(), L"InputPanel"),
                 ui_colors::Rgb(0xBAD1ED));
    canvas.Box(gear.lane, ui_colors::Rgb(0x080818));
    return gear;
}

void TaikoPreviewView::DrawMeasureLines(IEditorModeCanvas &canvas, const Gear &gear, const Scroll &scroll)
{
    const auto &document = scroll.document;
    const auto &timeline = document.Timeline();
    const auto visibleEnd = scroll.now + RhythmDuration{10'000'000};
    for (auto m = MeasureNearTime(timeline, scroll.nowMilliseconds); m < MaximumMeasureCount; ++m)
    {
        const auto span = timeline.MeasureSpan(m);
        if (span.begin > visibleEnd)
            break;
        if (span.end <= span.begin || span.begin < scroll.now)
            continue;
        if (document.EffectValueAt(EffectCommandType::MeasureLineVisible, span.sourceBegin) < .5)
            continue;
        const float x = scroll.X(span.begin, document.EffectValueAt(EffectCommandType::NoteSpeed, span.sourceBegin));
        if (x > gear.lane.x + gear.lane.width)
            break;
        canvas.Box({x - 1, gear.lane.y, 2, gear.lane.height}, ui_colors::Rgb(0xC7D9E6, .5F));
    }
}

TaikoPreviewView::AutoPlay TaikoPreviewView::Perform(std::span<const CompiledPatternNote *const> notes,
                                                     const std::optional<TaikoPlayableNotes::Reached> &reached,
                                                     RhythmTime now)
{
    AutoPlay play;
    play.combo = reached ? reached->count : 0;
    play.lastHit = reached ? reached->last : std::nullopt;
    for (const auto *played : notes)
    {
        const auto &note = *played;
        if (note.note.actionType == 2 || note.timing > now)
            continue;
        if (!reached)
        {
            ++play.combo;
            play.lastHit = note.timing;
        }
        if (now - note.timing >= LightTime)
            continue;
        const bool kat = note.note.keyType == static_cast<int>(TaikoNoteType::Kat) ||
                         note.note.keyType == static_cast<int>(TaikoNoteType::BigKat);
        const bool both = IsBig(note.note.keyType);
        const bool left = note.note.sourceOrder % 2 == 1;
        if (both || left)
            play.lit[kat ? 0 : 1] = true;
        if (both || !left)
            play.lit[kat ? 3 : 2] = true;
    }
    return play;
}

void TaikoPreviewView::DrawKeys(TaikoEditorMode &mode, IEditorModeCanvas &canvas, const Gear &gear, const AutoPlay &play)
{
    const auto &faces = TaikoPresentation.keyOverlay->faces;
    for (std::size_t i = 0; i < faces.size() && i < play.lit.size(); ++i)
    {
        const auto &face = faces[i];
        const Rect bounds{gear.panelLeft + face.sourceBounds.x * k, gear.panelTop + face.sourceBounds.y * k,
                          face.sourceBounds.width * k, face.sourceBounds.height * k};
        auto tint = face.tint;
        if (play.lit[i])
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
    const auto comboText = std::to_wstring(play.combo);
    const float comboWidth = EstimateTextWidth(comboText, 26);
    canvas.Text({gear.panelLeft + (laneHeight - comboWidth) * .5F, gear.panelTop + 104, comboWidth + 4, 30}, comboText, 26,
                ui_colors::theme::Ink);
    canvas.Text({gear.panelLeft + (laneHeight - EstimateTextWidth(L"Combo", 12)) * .5F, gear.panelTop + 134, 60, 16},
                L"Combo", 12, ui_colors::theme::InkSoft);
}

void TaikoPreviewView::DrawNotes(TaikoEditorMode &mode, IEditorModeCanvas &canvas, const Gear &gear,
                                 const Scroll &scroll, std::span<const CompiledPatternNote *const> notes)
{
    // Passed notes disappear; a long note's head waits at the judgement circle while it lasts.
    const auto now = scroll.now;
    const auto &lane = gear.lane;
    std::optional<std::pair<const CompiledPatternNote *, float>> open;
    heads_.clear();
    for (const auto *played : notes)
    {
        const auto &note = *played;
        const auto &n = note.note;
        if (n.actionType == 1)
        {
            open.emplace(&note, scroll.X(note.timing, note.scrollMultiplier));
            continue;
        }
        if (n.actionType == 2 && open)
        {
            const auto *head = open->first;
            const float end = scroll.X(note.timing, head->scrollMultiplier);
            if (note.timing >= now)
            {
                const float start = std::max(gear.judgeX, open->second);
                const bool big = IsBigRoll(head->note.keyType);
                const float thickness = EditorTimeAxis::NormalHeadDiameter * (big ? 1.5F : 1) * .75F;
                if (end > start && !LookOf(head->note.keyType).focus)
                    canvas.Box({start, gear.centerY - thickness * .5F, std::min(end, lane.x + lane.width) - start, thickness},
                               ui_colors::Rgb(0xFFA31F), thickness * .5F);
                heads_.emplace_back(head, start);
            }
            open.reset();
            continue;
        }
        if (note.timing >= now)
            heads_.emplace_back(&note, scroll.X(note.timing, note.scrollMultiplier));
    }
    for (auto it = heads_.rbegin(); it != heads_.rend(); ++it)
    {
        const auto &[note, x] = *it;
        const float radius = EditorTimeAxis::NormalHeadDiameter * .5F * (IsBig(note->note.keyType) ? 1.5F : 1);
        if (x - radius > lane.x + lane.width || x + radius < lane.x)
            continue;
        mode.Circle(canvas, x, gear.centerY, TaikoEditorMode::VisualTool(note->note), radius);
    }
}
