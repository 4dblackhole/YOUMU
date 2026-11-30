#include "TimingChannel.h"
#include <algorithm>
#include <cmath>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

namespace
{
    std::wstring PositionCell(MusicalPosition position)
    {
        return std::format(L"{} · {}", position.measure + 1, Wide(Fraction(position.fraction)));
    }
    std::wstring Decimal(double value)
    {
        return std::format(L"{:g}", value);
    }
} // namespace

std::wstring TimingChannel::HeadValue(MusicalPosition cursor) const
{
    const auto &document = state_.Document();
    const auto &timeline = document.Timeline();
    double bpm = timeline.BaseBpm();
    std::optional<MusicalPosition> latest;
    for (const auto &directive : document.Timing())
    {
        const bool before = directive.type == TimingDirectiveType::Bpm && directive.position <= cursor;
        if (before && (!latest || *latest <= directive.position))
        {
            latest = directive.position;
            bpm = directive.value;
        }
    }
    // Lengths read in quarter notes, as in the Timing panel (4/4, 3/4 ...).
    return std::format(L"{:g} · {}", bpm, Wide(MeasureLengthText(timeline.MeasureLength(cursor.measure))));
}

void TimingChannel::DrawLane(const ComposeLane &lane)
{
    // BPM and length chips, delay chips (red cuts the section before it, dark gold pushes).
    const auto &document = state_.Document();
    const auto &timeline = document.Timeline();
    constexpr float top = layout::ChannelTop(layout::Channel::Timing), h = layout::ChannelHeight(layout::Channel::Timing);
    const auto &timing = document.Timing();
    for (std::size_t i = 0; i < timing.size(); ++i)
    {
        const auto &directive = timing[i];
        const float x = lane.axis.X(timeline.Compile(directive.position));
        if (!lane.Visible(x, 120))
            continue;
        const bool delay = directive.type == TimingDirectiveType::DelayMilliseconds;
        const bool cut = delay && directive.value < 0;
        const auto color = !delay ? theme::Brand : cut ? ui_colors::Rgb(0xC8323A) : ui_colors::Rgb(0xB7790B);
        Box({x - 1, top + 4, 2, h - 8}, color);
        const auto text = directive.type == TimingDirectiveType::Bpm ? Decimal(directive.value) + L" BPM"
                          : directive.type == TimingDirectiveType::MeasureLength
                              ? Wide(MeasureLengthText(directive.ratio))
                              : std::format(L"Delay {}{:g} ms", directive.value > 0 ? L"+" : L"−", std::abs(directive.value));
        const bool selected = state_.Panel() == EditorPanel::Timing && state_.IsListRowSelected(i);
        Chip(x, top + h * .5F, text, color, selected);
    }
}

void TimingChannel::DrawPanel(Rect body)
{
    const auto &text = Texts();
    const auto &timing = state_.Document().Timing();
    auto &form = state_.timingForm;
    const bool cut = form.kind == EditorTimingKind::Delay && !form.delay.empty() && form.delay.front() == '-';
    // The form keeps its height; the list takes what remains above it.
    const float formHeight = 36 + 54 * 2 + (cut ? 34 : 0) + ActionHeight + 18;
    const auto visibleRows = static_cast<std::size_t>(std::max(3.0F, (body.height - formHeight - 26) / RowHeight));
    const float typeWidth = 84, positionWidth = 96;
    const std::array<std::pair<std::wstring_view, float>, 3> columns{
        std::pair{texts_.Get("Editor.position"), positionWidth}, std::pair{texts_.Get("Editor.type"), typeWidth},
        std::pair{texts_.Get("Editor.value"), body.width - positionWidth - typeWidth}};
    DrawListHeader(body, columns);
    float y = body.y + 26;
    std::size_t selected = 0;
    for (std::size_t i = 0; i < timing.size(); ++i)
    {
        selected += state_.IsListRowSelected(i) ? 1 : 0;
        if (i < state_.listOffset || i >= state_.listOffset + visibleRows)
            continue;
        const auto &t = timing[i];
        const auto type = t.type == TimingDirectiveType::Bpm             ? std::wstring(texts_.Get("Editor.bpm"))
                          : t.type == TimingDirectiveType::MeasureLength ? std::wstring(text.measureType)
                                                                         : std::wstring(text.delayType);
        const bool removes = t.type == TimingDirectiveType::DelayMilliseconds && t.value < 0;
        const auto value = t.type == TimingDirectiveType::MeasureLength ? Wide(MeasureLengthText(t.ratio))
                           : t.type == TimingDirectiveType::Bpm
                               ? Decimal(t.value)
                               : std::format(L"{}{:g} ms", t.value > 0 ? L"+" : L"−", std::abs(t.value));
        const std::array<std::pair<std::wstring, float>, 3> cells{
            std::pair{PositionCell(t.position), positionWidth}, std::pair{type, typeWidth},
            std::pair{value, body.width - positionWidth - typeWidth}};
        DrawListRow({body.x, y, body.width, RowHeight}, cells, state_.IsListRowSelected(i), state_.ListAnchor() == i,
                    [this, t, i] {
                        state_.SelectListRow(i, view_.ToggleSelection(), view_.RangeSelection());
                        auto &edited = state_.timingForm;
                        edited.measure = std::to_string(t.position.measure + 1);
                        edited.fraction = Fraction(t.position.fraction);
                        if (t.type == TimingDirectiveType::Bpm)
                        {
                            edited.kind = EditorTimingKind::Bpm;
                            edited.bpm = std::format("{:g}", t.value);
                        }
                        else if (t.type == TimingDirectiveType::MeasureLength)
                        {
                            edited.kind = EditorTimingKind::MeasureLength;
                            edited.measureLength = MeasureLengthText(t.ratio);
                        }
                        else
                        {
                            edited.kind = EditorTimingKind::Delay;
                            edited.delay = std::format("{:g}", t.value);
                        }
                        state_.RequestRebuild();
                    },
                    removes ? theme::Danger : theme::Ink);
        y += RowHeight;
    }
    if (timing.empty())
        Label({body.x + 8, y, body.width, RowHeight}, L"—", {15, theme::Caption});

    float formTop = body.y + 26 + RowHeight * static_cast<float>(visibleRows) + 12;
    const std::array<std::wstring, 3> kinds{std::wstring(texts_.Get("Editor.bpm")), std::wstring(text.measureType),
                                            std::wstring(text.delayType)};
    Segmented({body.x, formTop, body.width, 30}, kinds, static_cast<std::size_t>(form.kind), [this](std::size_t i) {
        state_.timingForm.kind = static_cast<EditorTimingKind>(i);
        state_.RequestRebuild();
    });
    formTop += 36 + 18;
    const float half = (body.width - 8) * .5F;
    // Measure and beat leave room for the current-position button at the row's end.
    const float position = (body.width - 8 - 8 - PositionButtonWidth) * .5F;
    Field({body.x, formTop, position, 32}, text.startMeasure.data(), form.measure);
    const bool lengthOnly = form.kind == EditorTimingKind::MeasureLength;
    if (!lengthOnly)
        Field({body.x + position + 8, formTop, position, 32}, text.changePosition.data(), form.fraction);
    CursorPositionButton({body.x + (position + 8) * (lengthOnly ? 1.0F : 2.0F), formTop, PositionButtonWidth, 32},
                         form.measure, lengthOnly ? nullptr : &form.fraction);
    formTop += 54;
    if (form.kind == EditorTimingKind::Bpm)
        Field({body.x, formTop, half, 32}, texts_.Get("Editor.bpm").data(), form.bpm);
    else if (form.kind == EditorTimingKind::MeasureLength)
        Field({body.x, formTop, half, 32}, text.measureLength.data(), form.measureLength);
    else
        Field({body.x, formTop, half, 32}, texts_.Get("Editor.delayMilliseconds").data(), form.delay);
    if (cut)
    {
        // The field may hold a half-typed value such as "-"; it then reads as no cut.
        const auto delay = TryNumber(form.delay);
        const double removed = delay ? -*delay : 0;
        Icon({body.x, formTop + 42, 15, 15}, L"alert", theme::Danger);
        Text({body.x + 20, formTop + 40, body.width - 20, 34},
             WrapCaption(texts_.Format("Editor.delayCutFormat", removed), 12, body.width - 20), 12, theme::Danger);
    }
    DrawPanelActions(body, selected, [this] { state_.DeleteSelection(); }, [this] { state_.AddTiming(); },
                     [this] { state_.ApplyTimingRow(); });
}
