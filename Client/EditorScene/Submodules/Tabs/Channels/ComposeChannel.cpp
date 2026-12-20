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

Rect DrawComposeChip(EditorView &view, float x, float middle, std::wstring text, Color background, bool selected,
                     float h)
{
    const float size = h < 18 ? 11.0F : 12.0F;
    const float w = EstimateTextWidth(text, size) * .92F + 12;
    if (selected)
        view.Box({x + 2, middle - h * .5F - 1, w + 2, h + 2}, theme::Sun);
    view.Box({x + 3, middle - h * .5F, w, h}, background);
    view.Label({x + 9, middle - h * .5F, w, h}, std::move(text), {size, White, TextAlignment::Leading, 800, true});
    return {x + 3, middle - h * .5F, w, h};
}

namespace
{
    // A head: the mark at its left, the caption after it and the value at its right end.
    constexpr float MarkWidth = 4, RuleHeight = 1, CaptionInset = 16, CaptionWidth = 84, ValueInset = 8;
    // The grip's dots: two columns of three, a step apart, from the grip's left.
    constexpr float GripDot = 2, GripStep = 4, GripLeft = 5;
    constexpr int GripColumns = 2, GripRows = 3;
    // A list: the title with + and Delete over the rows, then each row's colour mark and columns.
    constexpr float TitleInset = 12, TitleSize = 12, CellInset = 8, CellSize = 13, KindMark = 4;
    constexpr float AddWidth = 24, AddSize = 16, RemoveWidth = 56, HeadButtonHeight = 18, HeadButtonInset = 4;
    constexpr float PositionWidth = 76, KindWidth = 92, AbsentAlpha = .4F;
    // The cursor's change of each kind, a selected change and the primary one (the Inspector's) behind their cells.
    constexpr Color NowFill = ui_colors::Faded(ui_colors::theme::Brand, .1F);
    constexpr Color SelectedFill = ui_colors::Rgb(0xF2B23A, .2F), PrimaryFill = ui_colors::Rgb(0xF2B23A, .5F);
    // The Inspector's last row.
    constexpr float ActionHeight = 24, ActionWidth = 80, ActionGap = 8;
} // namespace

void ComposeChannel::DeclareHead(EditorForm &heads, const Rect row)
{
    const auto &looks = view_.Theme().Compose();
    shownChosen_.reset();
    // The grip is not part of the buttons: a press on it moves the row (EditorComposeTab).
    for (std::size_t line = 0; line < HeadLineCount(); ++line)
    {
        const Rect at = HeadLine(row, line);
        head_.lines[line] = heads.Button({at.x + layout::HeadGripWidth, at.y, at.width - layout::HeadGripWidth, at.height},
                                         L"", looks.headRow, [this, line](const EditorActionContext &context)
                                         { PressHeadLine(context, line); });
    }
    const float gripTop = row.y + (row.height - GripStep * (GripRows - 1) - GripDot) * .5F;
    for (int column = 0; column < GripColumns; ++column)
        for (int dot = 0; dot < GripRows; ++dot)
            static_cast<void>(heads.Box({row.x + GripLeft + GripStep * static_cast<float>(column),
                                         gripTop + GripStep * static_cast<float>(dot), GripDot, GripDot},
                                        looks.headGrip));
    head_.mark = heads.Box({row.x, row.y, MarkWidth, row.height}, looks.headMark);
    const Rect first = HeadLine(row, 0);
    head_.caption = heads.Label({row.x + CaptionInset, first.y, HeadCaptionWidth(), first.height}, L"", looks.headCaption);
    const float valueX = HeadValueLeft(row);
    for (std::size_t line = 0; line < HeadLineCount(); ++line)
    {
        const Rect at = HeadLine(row, line);
        head_.values[line] = heads.Label({valueX, at.y, row.x + row.width - ValueInset - valueX, at.height}, L"",
                                         looks.headValue, TextAlignment::Trailing);
    }
    head_.rule = heads.Box({row.x, row.y + row.height - RuleHeight, row.width, RuleHeight}, looks.headRule);
}

void ComposeChannel::ShowHead(EditorForm &heads, const MusicalPosition cursor)
{
    const bool chosen = state_->Row() == channel_;
    if (shownChosen_ != chosen)
    {
        const auto &looks = view_.Theme().Compose();
        shownChosen_ = chosen;
        for (std::size_t line = 0; line < HeadLineCount(); ++line)
            heads.SetLook(head_.lines[line], chosen ? looks.headRowChosen : looks.headRow);
        heads.SetVisible(head_.mark, chosen);
    }
    heads.SetText(head_.caption, std::wstring(texts_->Get(captionKey_)));
    for (std::size_t line = 0; line < HeadLineCount(); ++line)
        heads.SetText(head_.values[line], HeadValue(cursor, line));
}

void ComposeChannel::PressHeadLine(const EditorActionContext &context, std::size_t)
{
    context.state.ChooseRow(channel_);
}

float ComposeChannel::HeadCaptionWidth() const noexcept
{
    return CaptionWidth;
}

float ComposeChannel::HeadValueLeft(const Rect row) const noexcept
{
    return row.x + CaptionInset + HeadCaptionWidth();
}

Rect ComposeChannel::HeadLine(const Rect row, const std::size_t line) const noexcept
{
    const float height = row.height / static_cast<float>(HeadLineCount());
    return {row.x, row.y + height * static_cast<float>(line), row.width, height};
}

double ComposeChannel::AutomationValueAt(EffectCommandType type, std::string_view target, double fallback) const
{
    return AutomationValueAt(type, target, fallback, Microseconds(state_->TimeMilliseconds()));
}

double ComposeChannel::AutomationValueAt(const EffectCommandType type, const std::string_view target,
                                         const double fallback, const RhythmTime at) const
{
    const auto track = BuildAutomationTrack(state_->Document(), type, target, target.empty());
    return TrackValueAt(track, state_->DisplayValues(), at, fallback);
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
    float previous = scale.Y(TrackValueAt(track, state_->DisplayValues(), axis.TimeAt(graph.Left()), fallback));
    for (float x = graph.Left(); x < graph.Right(); x += Step)
    {
        const float y = scale.Y(TrackValueAt(track, state_->DisplayValues(), axis.TimeAt(x + Step), fallback));
        Box({x, std::min(previous, y) - 1, Step, std::abs(y - previous) + 2}, color);
        previous = y;
    }
    for (std::size_t i = 0; i < track.commands.size(); ++i)
    {
        const float x = axis.X(track.spans[i].first);
        if (!graph.Visible(x, 8))
            continue;
        const auto &command = *track.commands[i];
        const std::size_t row = RowOf(command);
        const bool selected = SelectedRow(row);
        const float y = scale.Y(command.beginValue), r = selected ? 6.0F : 4.0F;
        if (selected)
            Box({x - r - 2, y - r - 2, (r + 2) * 2, (r + 2) * 2}, theme::Sun, r + 2);
        Box({x - r, y - r, r * 2, r * 2}, color, r);
        // A press near the point selects its change.
        constexpr float PointReach = 14;
        Control({x - PointReach, y - PointReach, PointReach * 2, PointReach * 2},
                [this, row](const EditorActionContext &context) { SelectChange(context, row, false); });
    }
}

void ComposeChannel::DrawRows(const Rect list, const std::span<const ListEntry> entries,
                              const std::function<ListCells(const ListEntry &)> &cells)
{
    Box(list, ui_colors::Rgb(0xF4F8FD));
    Box({list.x, list.y, 1, list.height}, theme::RuleStrong);
    const float head = layout::ListHeaderHeight, right = list.x + list.width;
    Label({list.x + TitleInset, list.y, list.width - TitleInset, head}, std::wstring(texts_->Get(captionKey_)),
          {TitleSize, theme::Ink, TextAlignment::Leading, 800});
    // + adds at the cursor; Delete removes the selected changes and is pale while none is.
    const float buttonY = list.y + (head - HeadButtonHeight) * .5F;
    const Rect remove{right - HeadButtonInset - RemoveWidth, buttonY, RemoveWidth, HeadButtonHeight};
    const Rect add{remove.x - AddWidth, buttonY, AddWidth, HeadButtonHeight};
    Label(add, std::wstring(display_text::Plus), {AddSize, theme::Brand, TextAlignment::Center, 800, true});
    Control(add, [this](const EditorActionContext &context) { AddAtCursor(context); });
    const bool anySelected =
        std::ranges::any_of(entries, [this](const ListEntry &entry) { return SelectedRow(entry.row); });
    Color removeColor = theme::Danger;
    removeColor.alpha *= anySelected ? 1.0F : AbsentAlpha;
    Label(remove, std::wstring(Texts().remove), {TitleSize, removeColor, TextAlignment::Center, 700});
    if (anySelected)
        Control(remove, [](const EditorActionContext &context) {
            context.state.ReportRefusal(context.state.DeleteSelection());
        });
    Box({list.x, list.y + head - 1, list.width, 1}, theme::RuleStrong);
    Rect row{list.x + 1, list.y + head, list.width - 1, layout::ListRowHeight};
    if (entries.empty())
    {
        Label({row.x + CellInset, row.y, row.width, row.height}, std::wstring(display_text::NoValue),
              {CellSize, theme::Caption, TextAlignment::Leading, 700, true});
        return;
    }
    // The cursor's change of each kind: the latest at or before it.
    const auto &timeline = state_->Document().Timeline();
    const auto now = Microseconds(state_->TimeMilliseconds());
    std::vector<std::pair<std::size_t, std::size_t>> current; // kind, entry
    for (std::size_t index = 0; index < entries.size() && timeline.Compile(entries[index].at) <= now; ++index)
    {
        const auto kind = std::ranges::find(current, entries[index].kind, &std::pair<std::size_t, std::size_t>::first);
        if (kind == current.end())
            current.emplace_back(entries[index].kind, index);
        else
            kind->second = index;
    }
    const std::size_t visible = layout::VisibleListRows(list.height);
    const std::size_t first = std::min(state_->ListOffset(), entries.size() - std::min(entries.size(), visible));
    const std::size_t end = std::min(entries.size(), first + visible);
    for (std::size_t index = first; index < end; ++index)
    {
        const ListEntry &entry = entries[index];
        const ListCells item = cells(entry);
        const Rect fill{row.x + KindMark, row.y, row.width - KindMark, row.height};
        const bool nowRow =
            std::ranges::find(current, index, &std::pair<std::size_t, std::size_t>::second) != current.end();
        if (nowRow)
            Box(fill, NowFill);
        if (SelectedRow(entry.row))
            Box(fill, state_->ListAnchor() == entry.row ? PrimaryFill : SelectedFill);
        Box({row.x, row.y, KindMark, row.height}, entry.mark);
        Box({row.x, row.y + row.height - 1, row.width, 1}, theme::Rule);
        const std::array<std::pair<const std::wstring *, float>, 3> columns{
            std::pair{&item.position, PositionWidth}, std::pair{&item.kind, KindWidth},
            std::pair{&item.value, row.width - KindMark - PositionWidth - KindWidth}};
        float x = row.x + KindMark;
        for (const auto &[text, width] : columns)
        {
            Label({x + CellInset, row.y, width - CellInset, row.height}, *text,
                  {CellSize, item.color, TextAlignment::Leading, 700, true});
            x += width;
        }
        Control(row, [this, at = entry.row](const EditorActionContext &context) { SelectChange(context, at, true); });
        row.y += row.height;
    }
}

void ComposeChannel::SelectChange(const EditorActionContext &context, const std::size_t row, const bool seek)
{
    auto &state = context.state;
    // The press goes to this row's list first: the Inspector may have been on the notes or another row.
    state.OpenPanel(channel_);
    const bool single = !context.view.ToggleSelection() && !context.view.RangeSelection();
    if (state.ReportRefusal(state.SelectListRow(row, context.view.ToggleSelection(), context.view.RangeSelection())))
        return;
    if (const auto anchor = state.ListAnchor())
        LoadRow(state, *anchor);
    const auto &entries = Entries();
    const auto entry = std::ranges::find(entries, row, &ListEntry::row);
    if (entry == entries.end())
        return;
    state.ShowListRow(static_cast<std::size_t>(entry - entries.begin()),
                      layout::VisibleListRows(view_.Places().list.height));
    if (seek && single)
        state.ReportRefusal(
            state.Seek(static_cast<double>(state.Document().Timeline().Compile(entry->at).count()) / 1000.0));
}

const std::vector<ComposeChange> &ComposeChannel::Entries()
{
    if (entriesKey_ != state_->DocumentKey())
    {
        entries_ = BuildEntries();
        entriesKey_ = state_->DocumentKey();
    }
    return entries_;
}

void ComposeChannel::SortByTime(std::vector<ListEntry> &entries)
{
    std::ranges::stable_sort(entries, {}, &ListEntry::time);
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
    static_cast<void>(
        form.Button({cell.x + cell.width - clock, cell.y, clock, clock}, L"", look,
                    [write](const EditorActionContext &context)
                    {
                        MusicalPosition position;
                        if (context.state.ReportRefusal(Assign(position, context.state.CursorGridPosition())))
                            return;
                        write(context.state, std::to_string(position.measure + 1), Fraction(position.fraction));
                    }));
    return fields;
}

ComposeChannel::PanelActions ComposeChannel::DeclareActions(EditorForm &form, const Rect body, EditorAction apply) const
{
    const float y = body.y + body.height - ActionHeight, applyX = body.x + body.width - ActionWidth;
    PanelActions actions;
    actions.revert = PanelButton(form, {applyX - ActionGap - ActionWidth, y, ActionWidth, ActionHeight},
                                 std::wstring(texts_->Get("Editor.revert")),
                                 [this](const EditorActionContext &context) {
                                     if (const auto anchor = context.state.ListAnchor())
                                         LoadRow(context.state, *anchor);
                                 });
    actions.apply = PanelButton(form, {applyX, y, ActionWidth, ActionHeight},
                                std::wstring(texts_->Get("Editor.applyRow")), std::move(apply), true);
    return actions;
}
