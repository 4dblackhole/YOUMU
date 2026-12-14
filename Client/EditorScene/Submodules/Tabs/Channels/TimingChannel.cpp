#include "TimingChannel.h"
#include "../../EditorTimingKinds.h"
#include "Presentation/DisplayText.h"
#include <algorithm>
#include <cmath>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace theme = ui_colors::theme;

namespace
{
    // The warning that a negative delay cuts a section.
    constexpr float WarningSize = 12, WarningHeight = 68;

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

void TimingChannel::DrawGraph(const ComposeGraph &graph)
{
    // BPM and length chips, delay chips (red cuts the section before it, dark gold pushes).
    const auto &document = state_->Document();
    const auto &timeline = document.Timeline();
    const float top = graph.area.y, h = graph.area.height;
    const auto &timing = document.Timing();
    for (std::size_t i = 0; i < timing.size(); ++i)
    {
        const auto &directive = timing[i];
        const float x = graph.axis.X(timeline.Compile(directive.position));
        if (!graph.Visible(x, 120))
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
        Chip(x, top + h * .5F, text, color, SelectedRow(i));
    }
}

std::size_t TimingChannel::ListSize() const
{
    return state_->Document().Timing().size();
}

void TimingChannel::DrawList(const Rect list)
{
    const auto &timing = state_->Document().Timing();
    const auto read = [&](const std::size_t index) -> ListRow {
        const auto &text = Texts();
        const auto &directive = timing[index];
        const auto position = PositionCell(directive.position);
        if (directive.type == TimingDirectiveType::Bpm)
            return {index, position, std::wstring(texts_->Get("Editor.bpm")), Decimal(directive.value)};
        if (directive.type == TimingDirectiveType::MeasureLength)
            return {index, position, std::wstring(text.measureType), Wide(MeasureLengthText(directive.ratio))};
        const bool cut = directive.value < 0;
        return {index, position, std::wstring(text.delayType),
                std::format(L"{}{:g}{}", cut ? display_text::Minus : display_text::Plus, std::abs(directive.value),
                            texts_->Get(display_text::MillisecondsSuffixKey)),
                cut ? theme::Danger : theme::Ink};
    };
    DrawRows(list, timing.size(), read, [](const EditorActionContext &context, const std::size_t row) {
        auto &state = context.state;
        if (state.ReportRefusal(
                state.SelectListRow(row, context.view.ToggleSelection(), context.view.RangeSelection())))
            return;
        const auto directive = state.Document().Timing()[row];
        state.EditTimingForm([&directive](auto &edited) {
            edited.measure = std::to_string(directive.position.measure + 1);
            edited.fraction = Fraction(directive.position.fraction);
            edited.kind = TimingKindOf(directive.type);
            TimingKind(edited.kind).Load(edited, directive);
        });
    });
}

void TimingChannel::ShowPanel(EditorForm &form, const Rect body)
{
    const auto &draft = state_->TimingForm();
    const auto &kind = TimingKind(draft.kind);
    const PanelShape shape{texts_->Revision(), draft.kind, kind.Cuts(draft)};
    const bool declared = panel_.has_value() && form.Node(panel_->actions.remove) != nullptr;
    if (!declared || panel_->shape != shape)
    {
        form.Reset();
        panel_ = Declare(form, body, shape);
    }
    std::size_t selected = 0;
    for (std::size_t row = 0; row < ListSize(); ++row)
        selected += state_->IsListRowSelected(row) ? 1 : 0;
    ShowActions(form, panel_->actions, selected);
    form.SetChosen(panel_->kinds, static_cast<std::size_t>(draft.kind));
    form.SetText(panel_->position.measure, Wide(draft.measure));
    if (kind.HasBeat())
        form.SetText(panel_->position.beat, Wide(draft.fraction));
    form.SetText(panel_->value, Wide(draft.*kind.ValueField()));
    if (!shape.cut)
        return;
    // The field may hold a half-typed value such as "-"; it then reads as no cut.
    const auto delay = TryNumber(draft.delay);
    form.SetText(panel_->warning,
                 WrapCaption(texts_->Format("Editor.delayCutFormat", delay ? -*delay : 0.0), WarningSize, body.width));
}

TimingChannel::Panel TimingChannel::Declare(EditorForm &form, const Rect body, const PanelShape &shape) const
{
    const auto &text = Texts();
    const auto &kind = TimingKind(shape.kind);
    // What is typed goes into the draft as it is; Add and Apply check it.
    const auto field = [](std::string EditorTimingForm::*const member) -> EditorFieldCommit {
        return [member](const EditorActionContext &context, const std::string &typed) -> std::optional<std::string> {
            context.state.EditTimingForm([&](auto &edited) { edited.*member = typed; });
            return std::nullopt;
        };
    };
    Panel panel;
    panel.shape = shape;
    float y = body.y;
    panel.kinds = PanelChoice(form, {body.x, y, body.width, PanelRow},
                              {std::wstring(texts_->Get("Editor.bpm")), std::wstring(text.measureType),
                               std::wstring(text.delayType)},
                              [](const EditorActionContext &context, const std::size_t index) {
                                  context.state.EditTimingForm(
                                      [index](auto &edited) { edited.kind = static_cast<EditorTimingKind>(index); });
                              });
    y += PanelRow + PanelGap;
    PanelCaptionAt(form, body, y, std::wstring(texts_->Get("Editor.position")));
    // A measure length starts its measure, so only the measure is typed then.
    panel.position = PanelPosition(form, PanelCell(body, y), field(&EditorTimingForm::measure),
                                   kind.HasBeat() ? std::optional{field(&EditorTimingForm::fraction)} : std::nullopt,
                                   [](EditorWorkspace &state, const std::string &measure, const std::string &fraction) {
                                       state.EditTimingForm([&](auto &edited) {
                                           edited.measure = measure;
                                           if (TimingKind(edited.kind).HasBeat())
                                               edited.fraction = fraction;
                                       });
                                   });
    y += PanelRow;
    PanelCaptionAt(form, body, y, std::wstring(kind.ValueCaption(*texts_, text)));
    panel.value = form.Field(PanelCell(body, y), L"", true, field(kind.ValueField()));
    y += PanelRow + PanelGap;
    if (shape.cut)
    {
        auto look = view_.Theme().Compose().panelCaption;
        look.size = WarningSize;
        look.color = theme::Danger;
        panel.warning = form.Label({body.x, y, body.width, WarningHeight}, L"", look);
    }
    panel.actions = DeclareActions(
        form, body, [](const EditorActionContext &context) { context.state.ReportRefusal(context.state.AddTiming()); },
        [](const EditorActionContext &context) { context.state.ReportRefusal(context.state.ApplyTimingRow()); });
    return panel;
}
