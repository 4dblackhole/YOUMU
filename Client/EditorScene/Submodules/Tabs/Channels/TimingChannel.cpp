#include "TimingChannel.h"
#include "../../EditorTimingKinds.h"
#include "Presentation/DisplayText.h"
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
    const auto &document = state_->Document();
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
    const auto &document = state_->Document();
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
        const auto bpm = texts_->Get(display_text::BpmSuffixKey);
        const auto delayText = std::format(L"{} {}{:g}{}", texts_->Get("Editor.delayType"),
                                       directive.value > 0 ? display_text::Plus : display_text::Minus,
                                       std::abs(directive.value), texts_->Get(display_text::MillisecondsSuffixKey));
        const auto text = directive.type == TimingDirectiveType::Bpm ? Decimal(directive.value) + std::wstring(bpm)
                          : directive.type == TimingDirectiveType::MeasureLength
                              ? Wide(MeasureLengthText(directive.ratio))
                              : delayText;
        const bool selected = state_->Panel() == EditorPanel::Timing && state_->IsListRowSelected(i);
        Chip(x, top + h * .5F, text, color, selected);
    }
}

void TimingChannel::DrawPanel(Rect body)
{
    const auto &text = Texts();
    const auto &timing = state_->Document().Timing();
    const auto &form = state_->TimingForm();
    const auto &kind = TimingKind(form.kind);
    const bool cut = kind.Cuts(form);
    // The form keeps its height; the list takes what remains above it.
    const float formHeight = 36 + 54 * 2 + (cut ? 34 : 0) + ActionHeight + 18;
    const auto visibleRows = static_cast<std::size_t>(std::max(3.0F, (body.height - formHeight - 26) / RowHeight));
    const float typeWidth = 84, positionWidth = 96;
    const std::array<std::pair<std::wstring_view, float>, 3> columns{
        std::pair{texts_->Get("Editor.position"), positionWidth}, std::pair{texts_->Get("Editor.type"), typeWidth},
        std::pair{texts_->Get("Editor.value"), body.width - positionWidth - typeWidth}};
    DrawListHeader(body, columns);
    float y = body.y + 26;
    std::size_t selected = 0;
    for (std::size_t i = 0; i < timing.size(); ++i)
    {
        selected += state_->IsListRowSelected(i) ? 1 : 0;
        if (i < state_->ListOffset() || i >= state_->ListOffset() + visibleRows)
            continue;
        const auto &t = timing[i];
        const auto type = t.type == TimingDirectiveType::Bpm             ? std::wstring(texts_->Get("Editor.bpm"))
                          : t.type == TimingDirectiveType::MeasureLength ? std::wstring(text.measureType)
                                                                         : std::wstring(text.delayType);
        const bool removes = t.type == TimingDirectiveType::DelayMilliseconds && t.value < 0;
        const auto value = t.type == TimingDirectiveType::MeasureLength ? Wide(MeasureLengthText(t.ratio))
                           : t.type == TimingDirectiveType::Bpm
                               ? Decimal(t.value)
                               : std::format(L"{}{:g}{}", t.value > 0 ? display_text::Plus : display_text::Minus,
                                             std::abs(t.value), texts_->Get(display_text::MillisecondsSuffixKey));
        const std::array<std::pair<std::wstring, float>, 3> cells{
            std::pair{PositionCell(t.position), positionWidth}, std::pair{type, typeWidth},
            std::pair{value, body.width - positionWidth - typeWidth}};
        DrawListRow({body.x, y, body.width, RowHeight}, cells, state_->IsListRowSelected(i), state_->ListAnchor() == i,
                    [t, i](const EditorActionContext &context) {
                        auto &state = context.state;
                        if (state.ReportRefusal(state.SelectListRow(i, context.view.ToggleSelection(), context.view.RangeSelection())))
                            return;
                        state.EditTimingForm([&t](auto &edited) {
                            edited.measure = std::to_string(t.position.measure + 1);
                            edited.fraction = Fraction(t.position.fraction);
                            edited.kind = TimingKindOf(t.type);
                            TimingKind(edited.kind).Load(edited, t);
                        });
                        state.RequestRebuild();
                    },
                    removes ? theme::Danger : theme::Ink);
        y += RowHeight;
    }
    if (timing.empty())
        Label({body.x + 8, y, body.width, RowHeight}, std::wstring(display_text::NoValue), {15, theme::Caption});

    float formTop = body.y + 26 + RowHeight * static_cast<float>(visibleRows) + 12;
    const std::array<std::wstring, 3> kinds{std::wstring(texts_->Get("Editor.bpm")), std::wstring(text.measureType),
                                            std::wstring(text.delayType)};
    Segmented({body.x, formTop, body.width, 30}, kinds, static_cast<std::size_t>(form.kind), [](const EditorActionContext &context, std::size_t i) {
        context.state.EditTimingForm([i](auto &edited) { edited.kind = static_cast<EditorTimingKind>(i); });
        context.state.RequestRebuild();
    });
    formTop += 36 + 18;
    const float half = (body.width - 8) * .5F;
    // Measure and beat leave room for the current-position button at the row's end.
    const float position = (body.width - 8 - 8 - PositionButtonWidth) * .5F;
    const auto field = [this, &form](Rect r, std::wstring_view label, std::string EditorTimingForm::*member) {
        DraftField(r, label, form.*member, [member](EditorWorkspace &state, const std::string &typed) {
            state.EditTimingForm([&](auto &edited) { edited.*member = typed; });
        });
    };
    field({body.x, formTop, position, 32}, text.startMeasure, &EditorTimingForm::measure);
    const bool lengthOnly = !kind.HasBeat();
    if (!lengthOnly)
        field({body.x + position + 8, formTop, position, 32}, text.changePosition, &EditorTimingForm::fraction);
    // A measure length starts its measure, so only the measure is typed then.
    CursorPositionButton({body.x + (position + 8) * (lengthOnly ? 1.0F : 2.0F), formTop, PositionButtonWidth, 32},
                         [](EditorWorkspace &state, const std::string &measure, const std::string &fraction) {
                             state.EditTimingForm([&](auto &edited) {
                                 edited.measure = measure;
                                 if (TimingKind(edited.kind).HasBeat())
                                     edited.fraction = fraction;
                             });
                         });
    formTop += 54;
    field({body.x, formTop, half, 32}, kind.ValueCaption(*texts_, text), kind.ValueField());
    if (cut)
    {
        // The field may hold a half-typed value such as "-"; it then reads as no cut.
        const auto delay = TryNumber(form.delay);
        const double removed = delay ? -*delay : 0;
        Icon({body.x, formTop + 42, 15, 15}, L"alert", theme::Danger);
        Text({body.x + 20, formTop + 40, body.width - 20, 34},
             WrapCaption(texts_->Format("Editor.delayCutFormat", removed), 12, body.width - 20), 12, theme::Danger);
    }
    DrawPanelActions(body, selected, [](const EditorActionContext &context) { context.state.ReportRefusal(context.state.DeleteSelection()); },
                     [](const EditorActionContext &context) { context.state.ReportRefusal(context.state.AddTiming()); },
                     [](const EditorActionContext &context) { context.state.ReportRefusal(context.state.ApplyTimingRow()); });
}
