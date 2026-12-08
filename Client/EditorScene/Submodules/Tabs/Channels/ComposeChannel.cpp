#include "ComposeChannel.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <tuple>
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
    // A head's caption and value from the row's left and right ends (the icon column is HeadButtonWidth wide).
    constexpr float MarkWidth = 4, RuleHeight = 1, ValueWidth = 60, ValueInset = 10;
} // namespace

EditorAction ComposeChannel::PanelToggle(const layout::Channel channel)
{
    return [channel](const EditorActionContext &context) {
        if (context.state.Panel() == channel)
            context.state.ClosePanel();
        else
            context.state.OpenPanel(channel);
    };
}

std::pair<ButtonStyle, ButtonStyle> ComposeChannel::ColumnLooks(const ButtonStyle &closed, const ButtonStyle &open)
{
    std::pair<ButtonStyle, ButtonStyle> looks{closed, open};
    looks.first.icon = looks.second.icon = view_.IconImage(icon_);
    return looks;
}

void ComposeChannel::DeclareHead(EditorForm &heads)
{
    const auto &looks = view_.Theme().Editor();
    std::tie(columnLook_, columnOpenLook_) = ColumnLooks(looks.headColumn, looks.headColumnOpen);
    shownOpen_.reset();
    const float top = layout::ChannelTop(channel_), h = layout::ChannelHeight(channel_);
    head_.column = heads.Button({0, top, layout::HeadButtonWidth, h}, L"", columnLook_, PanelToggle(channel_));
    head_.mark = heads.Box({0, top, MarkWidth, h}, looks.headMark);
    head_.caption = heads.Button({layout::HeadButtonWidth, top, layout::HeadWidth - layout::HeadButtonWidth, h}, L"",
                                 looks.headCaption, PanelToggle(channel_));
    head_.value = heads.Label({layout::HeadWidth - ValueWidth - ValueInset, top, ValueWidth, h}, L"", looks.headValue,
                              TextAlignment::Trailing);
    head_.rule = heads.Box({0, top + h - RuleHeight, layout::HeadWidth, RuleHeight}, looks.headRule);
}

void ComposeChannel::ShowOpen(EditorForm &heads, const EditorForm::Id column, const EditorForm::Id mark)
{
    const bool open = state_->Panel() == channel_;
    if (shownOpen_ == open)
        return;
    shownOpen_ = open;
    heads.SetLook(column, open ? columnOpenLook_ : columnLook_);
    heads.SetVisible(mark, open);
}

void ComposeChannel::ShowHead(EditorForm &heads, const MusicalPosition cursor)
{
    ShowOpen(heads, head_.column, head_.mark);
    heads.SetText(head_.caption, std::wstring(texts_->Get(captionKey_)));
    heads.SetText(head_.value, HeadValue(cursor));
}

double ComposeChannel::AutomationValueAt(EffectCommandType type, std::string_view target, double fallback) const
{
    const auto track = BuildAutomationTrack(state_->Document(), type, target, target.empty());
    return TrackValueAt(track, Microseconds(state_->TimeMilliseconds()), fallback);
}

bool ComposeChannel::SelectedRow(std::size_t row) const
{
    return state_->Panel().has_value() && state_->IsListRowSelected(row);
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

ComposeChannel::CurveScale ComposeChannel::Scale(float bottomValue, float topValue, bool logarithmic) const noexcept
{
    const float top = layout::ChannelTop(channel_) + 6;
    const float bottom = layout::ChannelTop(channel_) + layout::ChannelHeight(channel_) - 6;
    return {top, bottom, bottomValue, topValue, logarithmic};
}

void ComposeChannel::PlotCurve(const ComposeLane &lane, const ComposeAutomationTrack &track, double fallback,
                               Color color, const CurveScale &scale)
{
    constexpr float Step = 3;
    const auto &axis = lane.axis;
    float previous = scale.Y(TrackValueAt(track, axis.TimeAt(lane.left), fallback));
    for (float x = lane.left; x < lane.right; x += Step)
    {
        const float y = scale.Y(TrackValueAt(track, axis.TimeAt(x + Step), fallback));
        Box({x, std::min(previous, y) - 1, Step, std::abs(y - previous) + 2}, color);
        previous = y;
    }
    for (std::size_t i = 0; i < track.commands.size(); ++i)
    {
        const float x = axis.X(track.spans[i].first);
        if (!lane.Visible(x, 8))
            continue;
        const auto &command = *track.commands[i];
        const bool selected = SelectedRow(RowOf(command));
        const float y = scale.Y(command.beginValue), r = selected ? 6.0F : 4.0F;
        if (selected)
            Box({x - r - 2, y - r - 2, (r + 2) * 2, (r + 2) * 2}, theme::Sun, r + 2);
        Box({x - r, y - r, r * 2, r * 2}, color, r);
    }
}

void ComposeChannel::DrawListHeader(Rect body, std::span<const std::pair<std::wstring_view, float>> columns)
{
    float x = body.x;
    for (const auto &[caption, columnWidth] : columns)
    {
        Label({x + 8, body.y, columnWidth - 8, 22}, std::wstring(caption), {13, theme::Caption, TextAlignment::Leading, 700});
        x += columnWidth;
    }
    Box({body.x, body.y + 25, body.width, 1}, theme::RuleStrong);
}

void ComposeChannel::DrawListRow(Rect row, std::span<const std::pair<std::wstring, float>> cells, bool selected,
                                 bool primary, EditorAction select, Color color)
{
    if (selected)
    {
        Box(row, primary ? White : Color{1, 1, 1, .78F});
        Box({row.x, row.y, 4, row.height}, primary ? theme::Sun : ui_colors::Rgb(0xF2B23A, .45F));
    }
    Box({row.x, row.y + row.height - 1, row.width, 1}, theme::Rule);
    float x = row.x;
    for (const auto &[text, columnWidth] : cells)
    {
        Label({x + 8, row.y, columnWidth - 8, row.height}, text, {15, color, TextAlignment::Leading, 700, true});
        x += columnWidth;
    }
    Control(row, std::move(select));
}

float ComposeChannel::DrawPanelActions(Rect body, std::size_t selected, EditorAction remove, EditorAction add,
                                       EditorAction apply)
{
    const float y = body.y + body.height - ActionHeight;
    Box({body.x - 20, y - 10, body.width + 40, 1}, theme::Rule);
    const std::wstring caption =
        selected > 1 ? std::format(L"{} {}", Texts().remove, selected) : std::wstring(Texts().remove);
    const Rect remover{body.x, y, std::max(72.0F, EstimateTextWidth(caption, 13) + 24), ActionHeight};
    Box(remover, White);
    Box({remover.x, remover.y, remover.width, 1}, ui_colors::Rgb(0xF1C5CF));
    Box({remover.x, remover.y + remover.height - 1, remover.width, 1}, ui_colors::Rgb(0xF1C5CF));
    Box({remover.x, remover.y, 1, remover.height}, ui_colors::Rgb(0xF1C5CF));
    Box({remover.x + remover.width - 1, remover.y, 1, remover.height}, ui_colors::Rgb(0xF1C5CF));
    Label(remover, caption, {13, selected ? theme::Danger : theme::Caption, TextAlignment::Center, 700});
    if (selected)
        Control(remover, std::move(remove));
    const Rect applier{body.x + body.width - 72, y, 72, ActionHeight};
    const Rect adder{applier.x - 8 - 64, y, 64, ActionHeight};
    if (selected > 1)
        Label({remover.x + remover.width + 6, y, adder.x - remover.x - remover.width - 12, ActionHeight},
              texts_->Format("Editor.selectedCountFormat", selected), {11, theme::Caption, TextAlignment::Center, 600});
    Button(adder, std::wstring(texts_->Get("Editor.add")), std::move(add));
    Button(applier, std::wstring(texts_->Get("Editor.applyRow")), std::move(apply), true);
    return y;
}

void ComposeChannel::Segmented(Rect row, std::span<const std::wstring> options, std::size_t selected,
                               std::function<void(const EditorActionContext &, std::size_t)> choose)
{
    const float gap = 4, w = (row.width - gap * static_cast<float>(options.size() - 1)) / static_cast<float>(options.size());
    for (std::size_t i = 0; i < options.size(); ++i)
        Button({row.x + (w + gap) * static_cast<float>(i), row.y, w, row.height}, options[i],
               [choose, i](const EditorActionContext &context) { choose(context, i); }, i == selected);
}

void ComposeChannel::CursorPositionButton(Rect r, void (*write)(EditorWorkspace &, const std::string &,
                                                                const std::string &))
{
    Box(r, White);
    Box({r.x, r.y, r.width, 1}, theme::RuleStrong);
    Box({r.x, r.y + r.height - 1, r.width, 1}, theme::RuleStrong);
    Box({r.x, r.y, 1, r.height}, theme::RuleStrong);
    Box({r.x + r.width - 1, r.y, 1, r.height}, theme::RuleStrong);
    Icon({r.x + (r.width - 16) * .5F, r.y + (r.height - 16) * .5F, 16, 16}, L"clock", theme::Brand);
    Control(r, [write](const EditorActionContext &context) {
        const auto position = context.state.CursorGridPosition();
        write(context.state, std::to_string(position.measure + 1), Fraction(position.fraction));
        context.state.RequestRebuild();
    });
}
