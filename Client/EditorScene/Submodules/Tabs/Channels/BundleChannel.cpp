#include "BundleChannel.h"
#include "../../EditorTime.h"
#include <algorithm>
using namespace PhantomCore;

using namespace editor_ui;
namespace theme = ui_colors::theme;

namespace
{
    // A line's name at the graph's right end, the target's bar at its left end and the rule between lines.
    constexpr float NameWidth = 100, NameInset = 14, NameSize = 12, NameHeight = 16, TargetBar = 4, Rule = 1;
    constexpr float PaleName = .5F;
    // The head: the caption's width before the lines' names.
    constexpr float HeadCaption = 48;
} // namespace

BundleChannel::BundleChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts,
                             const editor_layout::Channel channel, const std::string_view captionKey,
                             const std::span<const Line> lines) noexcept
    : EffectChannel(view, state, texts, channel, captionKey), lines_(lines), target_(*lines.front().type)
{
}

void BundleChannel::DeclareHead(EditorForm &heads, const Rect row)
{
    ComposeChannel::DeclareHead(heads, row);
    const auto &looks = view_.Theme().Compose();
    const float nameX = HeadValueLeft(row);
    for (std::size_t index = 0; index < lines_.size(); ++index)
    {
        const Rect line = HeadLine(row, index);
        names_[index] = heads.Label({nameX, line.y, row.x + row.width - nameX, line.height}, L"",
                                    lines_[index].type ? looks.headLine : looks.headLineOff);
    }
}

void BundleChannel::ShowHead(EditorForm &heads, const MusicalPosition cursor)
{
    ComposeChannel::ShowHead(heads, cursor);
    for (std::size_t index = 0; index < lines_.size(); ++index)
        heads.SetText(names_[index], std::wstring(texts_->Get(lines_[index].nameKey)));
}

float BundleChannel::HeadCaptionWidth() const noexcept
{
    return HeadCaption;
}

void BundleChannel::PressHeadLine(const EditorActionContext &context, const std::size_t line)
{
    ComposeChannel::PressHeadLine(context, line);
    MakeTarget(context, line);
}

void BundleChannel::MakeTarget(const EditorActionContext &context, const std::size_t index)
{
    const auto type = lines_[index].type;
    if (!type || *type == target_)
        return;
    target_ = *type;
    context.state.RequestRebuild();
}

void BundleChannel::DrawGraph(const ComposeGraph &graph)
{
    const auto &looks = view_.Theme().Compose();
    const Rect &area = graph.area;
    const float height = area.height / static_cast<float>(lines_.size());
    for (std::size_t index = 0; index < lines_.size(); ++index)
    {
        const Line &line = lines_[index];
        const Rect band{area.x, area.y + height * static_cast<float>(index), area.width, height};
        const bool target = line.type == target_;
        if (!line.type)
            Box(band, looks.bundleOff);
        if (target)
            Box(band, looks.bundleTarget);
        if (index != 0)
            Box({band.x, band.y, band.width, Rule}, ui_colors::Faded(theme::Brand, .16F));
        // The name first, under the line's curve and chips; the value is in the head.
        Color name = theme::Ink;
        name.alpha *= line.type ? 1.0F : PaleName;
        Label({band.x + band.width - NameInset - NameWidth, band.y + 1, NameWidth, std::min(NameHeight, height - 2)},
              std::wstring(texts_->Get(line.nameKey)), {NameSize, name, TextAlignment::Trailing, 800});
        // Under the line's points and chips, which select their changes.
        if (line.type)
            Control(band, [this, graph, index](const EditorActionContext &context) { PressLine(context, graph, index); });
        DrawLine({graph.axis, band}, index);
        if (target)
            Box({band.x, band.y, TargetBar, band.height}, theme::Sun);
    }
}

void BundleChannel::PressLine(const EditorActionContext &context, const ComposeGraph &graph, const std::size_t index)
{
    if (*lines_[index].type != target_)
        return MakeTarget(context, index);
    const auto &pointer = context.view.LastPointer();
    if (!pointer)
        return;
    const double milliseconds = graph.axis.TimeAt(pointer->x).count() / 1000.0;
    MusicalPosition position;
    const auto nearest =
        NearestGridPosition(context.state.Document().Timeline(), milliseconds, context.state.Score().division);
    if (!context.state.ReportRefusal(Assign(position, nearest)))
        AddAt(context, position);
}

void BundleChannel::SelectChange(const EditorActionContext &context, const std::size_t row, const bool seek)
{
    EffectChannel::SelectChange(context, row, seek);
    const auto &commands = context.state.Document().Effects().commands;
    if (row >= commands.size())
        return;
    const auto type = commands[row].Type();
    if (std::ranges::any_of(lines_, [type](const Line &line) { return line.type == type; }))
        target_ = type;
}
