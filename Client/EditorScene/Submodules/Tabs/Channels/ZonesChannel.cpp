#include "ZonesChannel.h"
#include <algorithm>
#include <array>
#include <string_view>
using namespace PhantomCore;

using namespace editor_ui;

namespace
{
    // The three rows of the graph and the head's squares, in UiTheme's zoneColors order.
    struct ZoneKind
    {
        std::string_view key;
        EffectCommandType type;
    };
    constexpr std::array<ZoneKind, 3> ZoneKinds{
        ZoneKind{"Editor.zoneSyncopation", EffectCommandType::SyncopationZone},
        ZoneKind{"Editor.zoneHighlight", EffectCommandType::Highlight},
        ZoneKind{"Editor.zoneBarLines", EffectCommandType::MeasureLineVisible}};
    constexpr float SquareSize = 8, SquareGap = 4, SquareInset = 8;
    // A graph row's name at its left end.
    constexpr float NameInset = 8, NameWidth = 100, NameSize = 12;
} // namespace

void ZonesChannel::DeclareHead(EditorForm &heads, const Rect row)
{
    ComposeChannel::DeclareHead(heads, row);
    // A square per zone at the row's right end, lit in the zone's colour while it is on.
    float x = row.x + row.width - SquareInset - SquareSize;
    for (auto square = squares_.rbegin(); square != squares_.rend(); ++square)
    {
        const Rect at{x, row.y + (row.height - SquareSize) * .5F, SquareSize, SquareSize};
        const auto index = static_cast<std::size_t>(squares_.rend() - square - 1);
        static_cast<void>(heads.Box(at, view_.Theme().Compose().zoneOff));
        *square = heads.Box(at, view_.Theme().Compose().zoneColors[index]);
        x -= SquareSize + SquareGap;
    }
}

void ZonesChannel::ShowHead(EditorForm &heads, const MusicalPosition cursor)
{
    ComposeChannel::ShowHead(heads, cursor);
    for (std::size_t i = 0; i < ZoneKinds.size(); ++i)
    {
        const bool bars = ZoneKinds[i].type == EffectCommandType::MeasureLineVisible;
        heads.SetVisible(squares_[i], AutomationValueAt(ZoneKinds[i].type, {}, bars ? 1 : 0) >= .5);
    }
}

void ZonesChannel::DrawGraph(const ComposeGraph &graph)
{
    // Three rows; bar lines off are dotted.
    constexpr float Step = 3, ChipHeight = 18;
    const float left = graph.Left(), right = graph.Right();
    const float top = graph.area.y, rowHeight = (graph.area.height - 3) / 3;
    const auto &colors = view_.Theme().Compose().zoneColors;
    for (std::size_t r = 0; r < ZoneKinds.size(); ++r)
    {
        const struct
        {
            EffectCommandType type;
            Color color;
        } row{ZoneKinds[r].type, colors[r]};
        const float rowTop = top + 1.5F + rowHeight * static_cast<float>(r), middle = rowTop + rowHeight * .5F;
        const bool bars = row.type == EffectCommandType::MeasureLineVisible;
        if (r != 0)
            Box({left, rowTop, right - left, 1}, ui_colors::Faded(ui_colors::theme::Brand, .08F));
        const auto track = BuildAutomationTrack(state_->Document(), row.type, {}, true);
        for (float x = left; x < right; x += Step)
        {
            const bool on = TrackValueAt(track, graph.axis.TimeAt(x), bars ? 1 : 0) >= .5;
            if (bars)
            {
                Box({x, middle - (on ? 1.0F : 0.0F), Step, on ? 2.0F : 1.0F},
                    ui_colors::Faded(ui_colors::theme::Brand, on ? .45F : .16F));
                if (!on && static_cast<int>(x) % 9 < 3)
                    Box({x, middle - 4, 1, 8}, ui_colors::Faded(ui_colors::theme::Brand, .16F));
            }
            else if (on)
                Box({x, rowTop + 3, Step, rowHeight - 6}, {row.color.red, row.color.green, row.color.blue, .38F});
        }
        Label({left + NameInset, rowTop, NameWidth, rowHeight}, std::wstring(texts_->Get(ZoneKinds[r].key)),
              {NameSize, ui_colors::theme::InkSoft, TextAlignment::Leading, 700});
        for (std::size_t i = 0; i < track.commands.size(); ++i)
        {
            const float x = graph.axis.X(track.spans[i].first);
            if (!graph.Visible(x, 80))
                continue;
            const auto &command = *track.commands[i];
            const bool on = command.beginValue >= .5;
            std::wstring text = on ? L"On" : L"Off";
            if (on && row.type == EffectCommandType::SyncopationZone && !ExcludedDivisions(command).empty())
            {
                text += L" −";
                for (const auto division : ExcludedDivisions(command))
                    text += L" 1/" + std::to_wstring(division * 4);
            }
            Chip(x, middle, text, on ? row.color : ui_colors::Faded(ui_colors::theme::BrandDeep, .7F),
                 SelectedRow(RowOf(command)), std::min(ChipHeight, rowHeight - 3), RowOf(command));
        }
    }
}
