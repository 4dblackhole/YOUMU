#include "ScrollSpeedChannel.h"
#include "Presentation/DisplayText.h"
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace theme = ui_colors::theme;

std::wstring ScrollSpeedChannel::HeadValue(MusicalPosition cursor) const
{
    return std::format(L"{:.2f}{}", state_->Document().EffectValueAt(EffectCommandType::ScrollSpeed, cursor),
                       texts_->Get(display_text::MultiplierSuffixKey));
}

void ScrollSpeedChannel::DrawGraph(const ComposeGraph &graph)
{
    const auto &document = state_->Document();
    const auto whole = BuildAutomationTrack(document, EffectCommandType::ScrollSpeed, {}, true);
    const auto scale = Scale(graph, .4F, 2, false);
    PlotCurve(graph, whole, 1, theme::Brand, scale);
    const float one = scale.Y(1);
    for (float x = graph.Left(); x < graph.Right(); x += 6)
        Box({x, one, 3, 1}, ui_colors::Faded(ui_colors::theme::Brand, .35F));
    const auto separate = BuildAutomationTrack(document, EffectCommandType::NoteSpeed, {}, true);
    for (std::size_t i = 0; i < separate.commands.size(); ++i)
    {
        const float x = graph.axis.X(separate.spans[i].first);
        if (!graph.Visible(x, 40))
            continue;
        const auto &command = *separate.commands[i];
        const float y = scale.Y(command.beginValue);
        const bool selected = SelectedRow(RowOf(command));
        Box({x - 5, y - 5, 10, 10}, selected ? theme::BrandDeep : theme::Sun, 2);
        Label({x + 9, y - 8, 60, 16},
              std::format(L"{:g}{}", command.beginValue, texts_->Get(display_text::MultiplierSuffixKey)),
              {12, theme::BrandDeep, TextAlignment::Leading, 800, true});
    }
}
