#include "ZonesChannel.h"
#include <array>
#include <string_view>
#include <tuple>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;

namespace
{
    // The three rows of the head and the lane, in UiTheme's zoneColors order: each with its name and its command.
    struct ZoneKind
    {
        std::string_view key;
        EffectCommandType type;
    };
    constexpr std::array<ZoneKind, 3> ZoneKinds{
        ZoneKind{"Editor.zoneSyncopation", EffectCommandType::SyncopationZone},
        ZoneKind{"Editor.zoneHighlight", EffectCommandType::Highlight},
        ZoneKind{"Editor.zoneBarLines", EffectCommandType::MeasureLineVisible}};
    constexpr float ZoneRowHeight = 18, MarkInset = 8, MarkTop = 3.5F, MarkWidth = 3, MarkHeight = 11;
    constexpr float NameInset = 17, NameWidth = 90, StateWidth = 40, StateInset = 10;
} // namespace

void ZonesChannel::DeclareHead(EditorForm &heads)
{
    ComposeChannel::DeclareHead(heads);
    // The rows lie over the caption, which still takes the presses that open the panel.
    constexpr float top = layout::ChannelTop(layout::Channel::Zones), h = layout::ChannelHeight(layout::Channel::Zones);
    const auto &looks = view_.Theme().Editor();
    static_cast<void>(heads.Box({layout::HeadButtonWidth + 1, top, layout::HeadWidth - layout::HeadButtonWidth - 2, h - 1},
                                looks.zoneFill));
    const float first = top + (h - ZoneRowHeight * 3) * .5F;
    for (std::size_t i = 0; i < ZoneKinds.size(); ++i)
    {
        const float y = first + ZoneRowHeight * static_cast<float>(i);
        static_cast<void>(heads.Box({layout::HeadButtonWidth + MarkInset, y + MarkTop, MarkWidth, MarkHeight},
                                    looks.zoneColors[i]));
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
        heads.SetText(rows_[i].name, std::wstring(texts_->Get(ZoneKinds[i].key)));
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
    const auto &colors = view_.Theme().Editor().zoneColors;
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
            const bool on = TrackValueAt(track, lane.axis.TimeAt(x), bars ? 1 : 0) >= .5;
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
        for (std::size_t i = 0; i < track.commands.size(); ++i)
        {
            const float x = lane.axis.X(track.spans[i].first);
            if (!lane.Visible(x, 80))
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
                 SelectedRow(RowOf(command)),
                 rowHeight - 3);
        }
    }
}
