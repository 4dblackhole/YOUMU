#include "TimingChannel.h"
#include "../../EditorChangeMarks.h"
#include "../../EditorNodes.h"
#include "../../EditorTimingKinds.h"
#include "Presentation/DisplayText.h"
#include "Utf8/Utf8.h"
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
        return std::format(L"{} · {}", position.measure + 1, utf8::ToWideLossy(Fraction(position.fraction)));
    }
    std::wstring Decimal(double value)
    {
        return std::format(L"{:g}", value);
    }
    // The BPM in force at position: the latest BPM directive at or before it, else Base BPM.
    double BpmAt(const IEditorDocument &document, const MusicalPosition position)
    {
        double bpm = document.Timeline().BaseBpm();
        std::optional<MusicalPosition> latest;
        for (const auto &directive : document.Timing())
        {
            const bool before = directive.type == TimingDirectiveType::Bpm && directive.position <= position;
            if (before && (!latest || *latest <= directive.position))
            {
                latest = directive.position;
                bpm = directive.value;
            }
        }
        return bpm;
    }
} // namespace

std::wstring TimingChannel::HeadValue(MusicalPosition cursor, std::size_t) const
{
    const auto &timeline = state_->Document().Timeline();
    const double bpm = BpmAt(state_->Document(), cursor);
    // Lengths read in quarter notes, as in the Timing panel (4/4, 3/4 ...).
    return std::format(L"{:g} · {}", bpm, utf8::ToWideLossy(MeasureLengthText(timeline.MeasureLength(cursor.measure))));
}

void TimingChannel::DrawGraph(const ComposeGraph &graph)
{
    // BPM and length chips, delay chips (red cuts the section before it, dark gold pushes).
    // A chip reaches this far past the graph's edges.
    constexpr float ChipReach = 120;
    const auto &timing = state_->Document().Timing();
    const float top = graph.area.y, h = graph.area.height;
    // Only the directives in the graph's time span (Entries are sorted by compiled time).
    const auto &entries = Entries();
    const auto first =
        std::ranges::lower_bound(entries, graph.axis.TimeAt(graph.Left() - ChipReach), {}, &ListEntry::time);
    for (auto entry = first; entry != entries.end(); ++entry)
    {
        const std::size_t i = entry->row;
        const auto &directive = timing[i];
        const float x = graph.axis.X(entry->time);
        if (x > graph.Right() + ChipReach)
            break;
        if (!graph.Visible(x, ChipReach))
            continue;
        const bool delay = directive.type == TimingDirectiveType::DelayMilliseconds;
        const bool cut = delay && directive.value < 0;
        const auto color = !delay ? theme::Brand : cut ? ui_colors::Rgb(0xC8323A) : ui_colors::theme::DelayChip;
        Box({x - 1, top + 4, 2, h - 8}, color);
        const auto bpm = texts_->Get(display_text::BpmSuffixKey);
        const auto delayText = std::format(L"{} {}{:g}{}", texts_->Get("Editor.delayType"),
                                       directive.value > 0 ? display_text::Plus : display_text::Minus,
                                       std::abs(directive.value), texts_->Get(display_text::MillisecondsSuffixKey));
        const auto text = directive.type == TimingDirectiveType::Bpm ? Decimal(directive.value) + std::wstring(bpm)
                          : directive.type == TimingDirectiveType::MeasureLength
                              ? utf8::ToWideLossy(MeasureLengthText(directive.ratio))
                              : delayText;
        Chip(x, top + h * .5F, text, color, SelectedRow(i), 18, i);
    }
}

std::size_t TimingChannel::ListSize() const
{
    return state_->Document().Timing().size();
}

std::vector<ComposeChannel::ListEntry> TimingChannel::BuildEntries() const
{
    const auto &document = state_->Document();
    const auto &looks = view_->Theme().Compose();
    std::vector<ListEntry> entries;
    for (std::size_t row = 0; row < document.Timing().size(); ++row)
    {
        const auto &directive = document.Timing()[row];
        entries.push_back({row, directive.position, static_cast<std::size_t>(directive.type),
                           TimingColor(directive, looks)});
    }
    const auto &timeline = document.Timeline();
    for (auto &entry : entries)
        entry.time = timeline.Compile(entry.at);
    SortByTime(entries);
    return entries;
}

void TimingChannel::DrawList(const Rect list)
{
    const auto &timing = state_->Document().Timing();
    const auto read = [&](const ListEntry &entry) -> ListCells {
        const auto &text = Texts();
        const auto &directive = timing[entry.row];
        const auto position = PositionCell(directive.position);
        if (directive.type == TimingDirectiveType::Bpm)
            return {position, std::wstring(texts_->Get("Editor.bpm")), Decimal(directive.value)};
        if (directive.type == TimingDirectiveType::MeasureLength)
            return {position, std::wstring(text.measureType), utf8::ToWideLossy(MeasureLengthText(directive.ratio))};
        const bool cut = directive.value < 0;
        return {position, std::wstring(text.delayType),
                std::format(L"{}{:g}{}", cut ? display_text::Minus : display_text::Plus, std::abs(directive.value),
                            texts_->Get(display_text::MillisecondsSuffixKey)),
                cut ? theme::Danger : theme::Ink};
    };
    DrawRows(list, Entries(), read);
}

void TimingChannel::LoadRow(EditorWorkspace &state, const std::size_t row) const
{
    const auto &timing = state.Document().Timing();
    if (row >= timing.size())
        return;
    const auto directive = timing[row];
    state.EditTimingForm([&directive](auto &edited) {
        edited.measure = std::to_string(directive.position.measure + 1);
        edited.fraction = Fraction(directive.position.fraction);
        edited.kind = TimingKindOf(directive.type);
        TimingKind(edited.kind).Load(edited, directive);
    });
}

void TimingChannel::AddAtCursor(const EditorActionContext &context)
{
    auto &state = context.state;
    const auto kind = state.TimingForm().kind;
    MusicalPosition position;
    if (state.ReportRefusal(Assign(position, state.CursorGridPosition())))
        return;
    // A measure length starts its measure; the value is what plays there now (a delay starts at none).
    if (!TimingKind(kind).HasBeat())
        position.fraction = {};
    const auto &timeline = state.Document().Timeline();
    state.EditTimingForm([&](auto &edited) {
        edited.measure = std::to_string(position.measure + 1);
        edited.fraction = Fraction(position.fraction);
        edited.bpm = utf8::ToUtf8Lossy(editor_nodes::NumberText(BpmAt(state.Document(), position)));
        edited.measureLength = MeasureLengthText(timeline.MeasureLength(position.measure));
        edited.delay = "0";
    });
    if (!state.ReportRefusal(state.AddTiming()))
        SelectWritten(state);
}

void TimingChannel::SelectWritten(EditorWorkspace &state) const
{
    // The directive the draft wrote: of its kind at its position (a measure length at its measure's start).
    const auto &draft = state.TimingForm();
    const bool beat = TimingKind(draft.kind).HasBeat();
    const auto typed = ParsePosition(draft.measure, beat ? draft.fraction : "0/1");
    const auto *const position = std::get_if<MusicalPosition>(&typed);
    if (position == nullptr)
        return;
    const auto &timing = state.Document().Timing();
    const auto written = std::ranges::find_if(timing, [&](const TimingDirective &directive) {
        return directive.position == *position && TimingKindOf(directive.type) == draft.kind;
    });
    if (written == timing.end())
        return;
    const auto row = static_cast<std::size_t>(written - timing.begin());
    state.OpenPanel(channel_);
    if (!state.ReportRefusal(state.SelectListRow(row, false, false)))
        LoadRow(state, row);
}

void TimingChannel::ShowPanel(EditorForm &form, const Rect body)
{
    const auto &draft = state_->TimingForm();
    const auto &kind = TimingKind(draft.kind);
    const PanelShape shape{texts_->Revision(), draft.kind, kind.Cuts(draft)};
    const bool declared = panel_.has_value() && form.Node(panel_->actions.apply) != nullptr;
    if (!declared || panel_->shape != shape)
    {
        form.Reset();
        panel_ = Declare(form, body, shape);
    }
    form.SetChosen(panel_->kinds, static_cast<std::size_t>(draft.kind));
    form.SetText(panel_->position.measure, utf8::ToWideLossy(draft.measure));
    if (kind.HasBeat())
        form.SetText(panel_->position.beat, utf8::ToWideLossy(draft.fraction));
    form.SetText(panel_->value, utf8::ToWideLossy(draft.*kind.ValueField()));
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
    const auto field = [](std::string EditorTimingForm::*const member) -> EditorFieldCommit
    {
        return [member](const EditorActionContext &context, const std::string &typed) -> std::optional<EditorMessage>
        {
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
        auto look = view_->Theme().Compose().panelCaption;
        look.size = WarningSize;
        look.color = theme::Danger;
        panel.warning = form.Label({body.x, y, body.width, WarningHeight}, L"", look);
    }
    panel.actions = DeclareActions(form, body, [this](const EditorActionContext &context) {
        if (!context.state.ReportRefusal(context.state.ApplyTimingRow()))
            SelectWritten(context.state);
    });
    return panel;
}
