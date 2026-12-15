#include "ComposeChannel.h"
#include "Presentation/DisplayText.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

void DrawComposeChip(EditorView &view, float x, float middle, std::wstring text, Color background, bool selected,
                     float h)
{
    const float size = h < 18 ? 11.0F : 12.0F;
    const float w = EstimateTextWidth(text, size) * .92F + 12;
    if (selected)
        view.Box({x + 2, middle - h * .5F - 1, w + 2, h + 2}, theme::Sun);
    view.Box({x + 3, middle - h * .5F, w, h}, background);
    view.Label({x + 9, middle - h * .5F, w, h}, std::move(text), {size, White, TextAlignment::Leading, 800, true});
}

namespace
{
    // A head: the mark at its left, the caption after it and the value at its right end.
    constexpr float MarkWidth = 4, RuleHeight = 1, CaptionInset = 16, CaptionWidth = 84, ValueInset = 8;
    // A list: the title over the rows, then each row's columns.
    constexpr float TitleInset = 12, TitleSize = 12, CellInset = 8, CellSize = 13, SelectedMark = 4;
    constexpr float PositionWidth = 84, KindWidth = 92;
    // The Inspector's last row.
    constexpr float ActionHeight = 24, ActionWidth = 72, RemoveWidth = 88;
} // namespace

void ComposeChannel::DeclareHead(EditorForm &heads, const Rect row)
{
    const auto &looks = view_.Theme().Compose();
    shownChosen_.reset();
    head_.row = heads.Button(row, L"", looks.headRow, [channel = channel_](const EditorActionContext &context)
                             { context.state.OpenPanel(channel); });
    head_.mark = heads.Box({row.x, row.y, MarkWidth, row.height}, looks.headMark);
    head_.caption = heads.Label({row.x + CaptionInset, row.y, CaptionWidth, row.height}, L"", looks.headCaption);
    const float valueX = row.x + CaptionInset + CaptionWidth;
    head_.value = heads.Label({valueX, row.y, row.x + row.width - ValueInset - valueX, row.height}, L"",
                              looks.headValue, TextAlignment::Trailing);
    head_.rule = heads.Box({row.x, row.y + row.height - RuleHeight, row.width, RuleHeight}, looks.headRule);
}

void ComposeChannel::ShowHead(EditorForm &heads, const MusicalPosition cursor)
{
    const bool chosen = state_->Row() == channel_;
    if (shownChosen_ != chosen)
    {
        const auto &looks = view_.Theme().Compose();
        shownChosen_ = chosen;
        heads.SetLook(head_.row, chosen ? looks.headRowChosen : looks.headRow);
        heads.SetVisible(head_.mark, chosen);
    }
    heads.SetText(head_.caption, std::wstring(texts_->Get(captionKey_)));
    heads.SetText(head_.value, HeadValue(cursor));
}

double ComposeChannel::AutomationValueAt(EffectCommandType type, std::string_view target, double fallback) const
{
    const auto track = BuildAutomationTrack(state_->Document(), type, target, target.empty());
    return TrackValueAt(track, Microseconds(state_->TimeMilliseconds()), fallback);
}

bool ComposeChannel::SelectedRow(const std::size_t row) const
{
    return state_->Panel() == channel_ && state_->IsListRowSelected(row);
}

std::size_t ComposeChannel::RowOf(const EffectCommand &command) const
{
    return static_cast<std::size_t>(&command - state_->Document().Effects().commands.data());
}

float ComposeChannel::CurveScale::Y(double value) const
{
    const double t = logarithmic ? std::log(std::clamp(value, 20.0, 20000.0) / 20.0) / std::log(1000.0)
                                 : (value - bottomValue) / (topValue - bottomValue);
    return bottom - static_cast<float>(std::clamp(t, 0.0, 1.0)) * (bottom - top);
}

ComposeChannel::CurveScale ComposeChannel::Scale(const ComposeGraph &graph, const float bottomValue,
                                                 const float topValue, const bool logarithmic) noexcept
{
    // Room for the dots at the values' ends.
    constexpr float Inset = 8;
    const Rect &area = graph.area;
    return {area.y + Inset, area.y + area.height - Inset, bottomValue, topValue, logarithmic};
}

void ComposeChannel::PlotCurve(const ComposeGraph &graph, const ComposeAutomationTrack &track, double fallback,
                               Color color, const CurveScale &scale)
{
    constexpr float Step = 3;
    const auto &axis = graph.axis;
    float previous = scale.Y(TrackValueAt(track, axis.TimeAt(graph.Left()), fallback));
    for (float x = graph.Left(); x < graph.Right(); x += Step)
    {
        const float y = scale.Y(TrackValueAt(track, axis.TimeAt(x + Step), fallback));
        Box({x, std::min(previous, y) - 1, Step, std::abs(y - previous) + 2}, color);
        previous = y;
    }
    for (std::size_t i = 0; i < track.commands.size(); ++i)
    {
        const float x = axis.X(track.spans[i].first);
        if (!graph.Visible(x, 8))
            continue;
        const auto &command = *track.commands[i];
        const bool selected = SelectedRow(RowOf(command));
        const float y = scale.Y(command.beginValue), r = selected ? 6.0F : 4.0F;
        if (selected)
            Box({x - r - 2, y - r - 2, (r + 2) * 2, (r + 2) * 2}, theme::Sun, r + 2);
        Box({x - r, y - r, r * 2, r * 2}, color, r);
    }
}

void ComposeChannel::DrawRows(const Rect list, const std::size_t count,
                              const std::function<ListRow(std::size_t index)> &cells,
                              void (*const select)(const EditorActionContext &, std::size_t row))
{
    Box(list, ui_colors::Rgb(0xF4F8FD));
    Box({list.x, list.y, 1, list.height}, theme::RuleStrong);
    Label({list.x + TitleInset, list.y, list.width - TitleInset, layout::ListHeaderHeight},
          std::wstring(texts_->Get(captionKey_)), {TitleSize, theme::Ink, TextAlignment::Leading, 800});
    Box({list.x, list.y + layout::ListHeaderHeight - 1, list.width, 1}, theme::RuleStrong);
    Rect row{list.x + 1, list.y + layout::ListHeaderHeight, list.width - 1, layout::ListRowHeight};
    if (count == 0)
    {
        Label({row.x + CellInset, row.y, row.width, row.height}, std::wstring(display_text::NoValue),
              {CellSize, theme::Caption, TextAlignment::Leading, 700, true});
        return;
    }
    const std::size_t visible = layout::VisibleListRows(list.height);
    const std::size_t first = std::min(state_->ListOffset(), count - std::min(count, visible));
    for (std::size_t index = first; index < std::min(count, first + visible); ++index)
    {
        const ListRow item = cells(index);
        if (SelectedRow(item.row))
        {
            const bool primary = state_->ListAnchor() == item.row;
            Box(row, primary ? White : Color{1, 1, 1, .78F});
            Box({row.x, row.y, SelectedMark, row.height}, primary ? theme::Sun : ui_colors::Rgb(0xF2B23A, .45F));
        }
        Box({row.x, row.y + row.height - 1, row.width, 1}, theme::Rule);
        const std::array<std::pair<const std::wstring *, float>, 3> columns{
            std::pair{&item.position, PositionWidth}, std::pair{&item.kind, KindWidth},
            std::pair{&item.value, row.width - PositionWidth - KindWidth}};
        float x = row.x;
        for (const auto &[text, width] : columns)
        {
            Label({x + CellInset, row.y, width - CellInset, row.height}, *text,
                  {CellSize, item.color, TextAlignment::Leading, 700, true});
            x += width;
        }
        // The press goes to this row's list first: the Inspector may have been on the notes.
        Control(row, [select, channel = channel_, at = item.row](const EditorActionContext &context) {
            context.state.OpenPanel(channel);
            select(context, at);
        });
        row.y += row.height;
    }
}

void ComposeChannel::PanelCaptionAt(EditorForm &form, const Rect body, const float y, std::wstring text) const
{
    const auto &look = view_.Theme().Compose().panelCaption;
    static_cast<void>(form.Label({body.x, y, PanelCaption - PanelGap, PanelRow}, std::move(text), look));
}

EditorForm::Id ComposeChannel::PanelChoice(EditorForm &form, const Rect row, std::vector<std::wstring> options,
                                           EditorForm::Choose choose) const
{
    return form.Choice(row, std::move(options), view_.Theme().Compose().segments, std::move(choose));
}

EditorForm::Id ComposeChannel::PanelButton(EditorForm &form, const Rect rect, std::wstring text, EditorAction action,
                                           const bool primary) const
{
    const auto &looks = view_.Theme().Compose();
    return form.Button(rect, std::move(text), primary ? looks.toggleOn : looks.toggle, std::move(action));
}

ComposeChannel::PositionFields ComposeChannel::PanelPosition(
    EditorForm &form, const Rect cell, EditorFieldCommit measure, std::optional<EditorFieldCommit> beat,
    void (*const write)(EditorWorkspace &, const std::string &measure, const std::string &fraction)) const
{
    PositionFields fields;
    const float clock = cell.height, room = cell.width - clock - PanelGap;
    const float width = beat ? (room - PanelGap) * .5F : room;
    fields.measure = form.Field({cell.x, cell.y, width, cell.height}, L"", true, std::move(measure));
    if (beat)
        fields.beat = form.Field({cell.x + width + PanelGap, cell.y, width, cell.height}, L"", true, std::move(*beat));
    ButtonStyle look = view_.Theme().Compose().toggle;
    look.icon = view_.IconImage(L"clock");
    look.iconTint = theme::Brand;
    look.iconSize = 14;
    look.padding = (clock - look.iconSize) * .5F;
    static_cast<void>(form.Button({cell.x + cell.width - clock, cell.y, clock, clock}, L"", look,
                                  [write](const EditorActionContext &context) {
                                      const auto position = context.state.CursorGridPosition();
                                      write(context.state, std::to_string(position.measure + 1),
                                            Fraction(position.fraction));
                                  }));
    return fields;
}

ComposeChannel::PanelActions ComposeChannel::DeclareActions(EditorForm &form, const Rect body, EditorAction add,
                                                            EditorAction apply) const
{
    const float y = body.y + body.height - ActionHeight, right = body.x + body.width;
    PanelActions actions;
    actions.remove = form.Button({body.x, y, RemoveWidth, ActionHeight}, L"", view_.Theme().Compose().remove,
                                 [](const EditorActionContext &context) {
                                     context.state.ReportRefusal(context.state.DeleteSelection());
                                 });
    actions.add = PanelButton(form, {right - ActionWidth * 2 - PanelGap * 2, y, ActionWidth, ActionHeight},
                              std::wstring(texts_->Get("Editor.add")), std::move(add));
    actions.apply = PanelButton(form, {right - ActionWidth, y, ActionWidth, ActionHeight},
                                std::wstring(texts_->Get("Editor.applyRow")), std::move(apply), true);
    return actions;
}

void ComposeChannel::ShowActions(EditorForm &form, const PanelActions &actions, const std::size_t selected) const
{
    form.SetEnabled(actions.remove, selected > 0);
    form.SetText(actions.remove,
                 selected > 1 ? std::format(L"{} {}", Texts().remove, selected) : std::wstring(Texts().remove));
}
