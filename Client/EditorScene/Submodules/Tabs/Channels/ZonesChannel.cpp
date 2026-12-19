#include "ZonesChannel.h"
#include <algorithm>
#include <array>
#include <string_view>
using namespace PhantomCore;

using namespace editor_ui;

namespace
{
    // The lines and the head's squares, in UiTheme's zoneColors order.
    constexpr std::array ZoneLines{BundleChannel::Line{EffectCommandType::SyncopationZone, "Editor.zoneSyncopation"},
                                   BundleChannel::Line{EffectCommandType::Highlight, "Editor.zoneHighlight"},
                                   BundleChannel::Line{EffectCommandType::MeasureLineVisible, "Editor.zoneBarLines"}};
    constexpr float SquareSize = 8, SquareGap = 4, SquareInset = 8;
} // namespace

ZonesChannel::ZonesChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
    : BundleChannel(view, state, texts, editor_layout::Channel::Zones, "Editor.channelZones", ZoneLines)
{
}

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
    for (std::size_t i = 0; i < ZoneLines.size(); ++i)
    {
        const auto type = *ZoneLines[i].type;
        const bool bars = type == EffectCommandType::MeasureLineVisible;
        heads.SetVisible(squares_[i], AutomationValueAt(type, {}, bars ? 1 : 0) >= .5);
    }
}

void ZonesChannel::DrawLine(const ComposeGraph &band, const std::size_t index)
{
    // Syncopation and Highlight wash where they are on; bar lines off are dotted. A chip at each change.
    constexpr float Step = 3, ChipHeight = 18;
    const float left = band.Left(), right = band.Right();
    const float top = band.area.y, height = band.area.height, middle = top + height * .5F;
    const auto type = *ZoneLines[index].type;
    const Color color = view_.Theme().Compose().zoneColors[index];
    const bool bars = type == EffectCommandType::MeasureLineVisible;
    const auto track = BuildAutomationTrack(state_->Document(), type, {}, true);
    for (float x = left; x < right; x += Step)
    {
        const bool on = TrackValueAt(track, state_->DisplayValues(), band.axis.TimeAt(x), bars ? 1 : 0) >= .5;
        if (bars)
        {
            Box({x, middle - (on ? 1.0F : 0.0F), Step, on ? 2.0F : 1.0F},
                ui_colors::Faded(ui_colors::theme::Brand, on ? .45F : .16F));
            if (!on && static_cast<int>(x) % 9 < 3)
                Box({x, middle - 4, 1, 8}, ui_colors::Faded(ui_colors::theme::Brand, .16F));
        }
        else if (on)
            Box({x, top + 3, Step, height - 6}, {color.red, color.green, color.blue, .38F});
    }
    for (std::size_t i = 0; i < track.commands.size(); ++i)
    {
        const float x = band.axis.X(track.spans[i].first);
        if (!band.Visible(x, 80))
            continue;
        const auto &command = *track.commands[i];
        const bool on = command.beginValue >= .5;
        std::wstring text = on ? L"On" : L"Off";
        if (on && type == EffectCommandType::SyncopationZone && !ExcludedDivisions(command).empty())
        {
            text += L" −";
            for (const auto division : ExcludedDivisions(command))
                text += L" 1/" + std::to_wstring(division * 4);
        }
        Chip(x, middle, text, on ? color : ui_colors::Faded(ui_colors::theme::BrandDeep, .7F),
             SelectedRow(RowOf(command)), std::min(ChipHeight, height - 3), RowOf(command));
    }
}
