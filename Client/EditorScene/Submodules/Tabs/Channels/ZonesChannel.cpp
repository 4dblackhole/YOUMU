#include "ZonesChannel.h"
#include <tuple>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

void ZonesChannel::DrawHead(MusicalPosition cursor)
{
    EffectChannel::DrawHead(cursor);
    // Zones carries three rows in its head: Syncopation, Highlight and bar lines with their current state.
    constexpr float top = layout::ChannelTop(layout::Channel::Zones), h = layout::ChannelHeight(layout::Channel::Zones);
    Box({layout::HeadButtonWidth + 1, top, layout::HeadWidth - layout::HeadButtonWidth - 2, h - 1}, ui_colors::Rgb(0xF5F9FE));
    const std::array<std::tuple<std::string_view, EffectCommandType, Color>, 3> rows{
        std::tuple{std::string_view{"Editor.zoneSyncopation"}, EffectCommandType::SyncopationZone, ui_colors::Rgb(0xA640E6)},
        std::tuple{std::string_view{"Editor.zoneHighlight"}, EffectCommandType::Highlight, ui_colors::Rgb(0xF29A1E)},
        std::tuple{std::string_view{"Editor.zoneBarLines"}, EffectCommandType::MeasureLineVisible, theme::Brand}};
    const float rowHeight = 18, first = top + (h - rowHeight * 3) * .5F;
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const auto &[key, type, color] = rows[i];
        const float y = first + rowHeight * static_cast<float>(i);
        const bool bars = type == EffectCommandType::MeasureLineVisible;
        const bool on = AutomationValueAt(type, {}, bars ? 1 : 0) >= .5;
        Box({layout::HeadButtonWidth + 8, y + 3.5F, 3, 11}, color);
        Label({layout::HeadButtonWidth + 17, y, 90, rowHeight}, std::wstring(texts_.Get(key)),
              {12, theme::Ink, TextAlignment::Leading, 700});
        Label({layout::HeadWidth - 50, y, 40, rowHeight}, on ? L"On" : L"Off",
              {13, theme::Brand, TextAlignment::Trailing, 800, true});
    }
}

void ZonesChannel::DrawLane(const ComposeLane &lane)
{
    // Three rows; bar lines off are dotted.
    constexpr float Step = 3;
    const float left = lane.left, right = lane.right;
    constexpr float top = layout::ChannelTop(layout::Channel::Zones), h = layout::ChannelHeight(layout::Channel::Zones);
    const float rowHeight = (h - 3) / 3;
    struct ZoneRow
    {
        EffectCommandType type;
        Color color;
    };
    const std::array rows{ZoneRow{EffectCommandType::SyncopationZone, ui_colors::Rgb(0xA640E6)},
                          ZoneRow{EffectCommandType::Highlight, ui_colors::Rgb(0xF29A1E)},
                          ZoneRow{EffectCommandType::MeasureLineVisible, theme::Brand}};
    for (std::size_t r = 0; r < rows.size(); ++r)
    {
        const float rowTop = top + 1.5F + rowHeight * static_cast<float>(r), middle = rowTop + rowHeight * .5F;
        const bool bars = rows[r].type == EffectCommandType::MeasureLineVisible;
        if (r != 0)
            Box({left, rowTop, right - left, 1}, ui_colors::Rgb(0x1F4C99, .08F));
        const auto track = BuildAutomationTrack(state_.Document(), rows[r].type, {}, true);
        for (float x = left; x < right; x += Step)
        {
            const bool on = TrackValueAt(track, lane.axis.TimeAt(x), bars ? 1 : 0) >= .5;
            if (bars)
            {
                Box({x, middle - (on ? 1.0F : 0.0F), Step, on ? 2.0F : 1.0F}, ui_colors::Rgb(0x1F4C99, on ? .45F : .16F));
                if (!on && static_cast<int>(x) % 9 < 3)
                    Box({x, middle - 4, 1, 8}, ui_colors::Rgb(0x1F4C99, .16F));
            }
            else if (on)
                Box({x, rowTop + 3, Step, rowHeight - 6}, {rows[r].color.red, rows[r].color.green, rows[r].color.blue, .38F});
        }
        for (std::size_t i = 0; i < track.commands.size(); ++i)
        {
            const float x = lane.axis.X(track.spans[i].first);
            if (!lane.Visible(x, 80))
                continue;
            const auto &command = *track.commands[i];
            const bool on = command.beginValue >= .5;
            std::wstring text = on ? L"On" : L"Off";
            if (on && rows[r].type == EffectCommandType::SyncopationZone && !ExcludedDivisions(command).empty())
            {
                text += L" −";
                for (const auto division : ExcludedDivisions(command))
                    text += L" 1/" + std::to_wstring(division * 4);
            }
            Chip(x, middle, text, on ? rows[r].color : ui_colors::Rgb(0x142F5E, .7F), SelectedRow(RowOf(command)),
                 rowHeight - 3);
        }
    }
}
