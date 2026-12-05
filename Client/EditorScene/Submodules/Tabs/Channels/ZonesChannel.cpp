#include "ZonesChannel.h"
#include <array>
#include <string_view>
#include <tuple>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

namespace
{
    // The head's three rows, each with its colour mark, its name and its On/Off state.
    struct ZoneKind
    {
        std::string_view key;
        EffectCommandType type;
        Color color;
    };
    constexpr std::array<ZoneKind, 3> ZoneKinds{
        ZoneKind{"Editor.zoneSyncopation", EffectCommandType::SyncopationZone, ui_colors::Rgb(0xA640E6)},
        ZoneKind{"Editor.zoneHighlight", EffectCommandType::Highlight, ui_colors::Rgb(0xF29A1E)},
        ZoneKind{"Editor.zoneBarLines", EffectCommandType::MeasureLineVisible, theme::Brand}};
    constexpr Color ZoneFill = ui_colors::Rgb(0xF5F9FE);
    constexpr float ZoneRowHeight = 18, MarkInset = 8, MarkTop = 3.5F, MarkWidth = 3, MarkHeight = 11;
    constexpr float NameInset = 17, NameWidth = 90, StateWidth = 40, StateInset = 10;
} // namespace

void ZonesChannel::DeclareHead(EditorForm &heads)
{
    ComposeChannel::DeclareHead(heads);
    // The rows lie over the caption, which still takes the presses that open the panel.
    constexpr float top = layout::ChannelTop(layout::Channel::Zones), h = layout::ChannelHeight(layout::Channel::Zones);
    static_cast<void>(heads.Box({layout::HeadButtonWidth + 1, top, layout::HeadWidth - layout::HeadButtonWidth - 2, h - 1},
                                ZoneFill));
    const auto &looks = view_.Theme().Editor();
    const float first = top + (h - ZoneRowHeight * 3) * .5F;
    for (std::size_t i = 0; i < ZoneKinds.size(); ++i)
    {
        const float y = first + ZoneRowHeight * static_cast<float>(i);
        static_cast<void>(heads.Box({layout::HeadButtonWidth + MarkInset, y + MarkTop, MarkWidth, MarkHeight},
                                    ZoneKinds[i].color));
        rows_[i].name = heads.Label({layout::HeadButtonWidth + NameInset, y, NameWidth, ZoneRowHeight}, L"", looks.zoneName);
        rows_[i].state = heads.Label({layout::HeadWidth - StateWidth - StateInset, y, StateWidth, ZoneRowHeight}, L"",
                                     looks.zoneState, TextAlignment::Trailing);
    }
}

void ZonesChannel::ShowHead(EditorForm &heads, const MusicalPosition cursor)
{
    ComposeChannel::ShowHead(heads, cursor);
    for (std::size_t i = 0; i < ZoneKinds.size(); ++i)
    {
        const bool bars = ZoneKinds[i].type == EffectCommandType::MeasureLineVisible;
        const bool on = AutomationValueAt(ZoneKinds[i].type, {}, bars ? 1 : 0) >= .5;
        heads.SetText(rows_[i].name, std::wstring(texts_.Get(ZoneKinds[i].key)));
        heads.SetText(rows_[i].state, on ? L"On" : L"Off");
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
