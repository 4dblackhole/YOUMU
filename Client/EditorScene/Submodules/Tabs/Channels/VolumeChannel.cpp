#include "VolumeChannel.h"
#include <algorithm>
#include <cmath>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;

std::wstring VolumeChannel::HeadValue(MusicalPosition) const
{
    return std::format(L"{}%", std::lround(AutomationValueAt(EffectCommandType::BusVolume, "HitSound", 1) * 100));
}

void VolumeChannel::DrawLane(const ComposeLane &lane)
{
    struct BusCurve
    {
        std::string_view target;
        Color color;
    };
    const std::array targets{BusCurve{"HitSound", ui_colors::Rgb(0x2A93E8)}, BusCurve{"TickSound", ui_colors::Rgb(0xE39A1E)},
                             BusCurve{"UserInputFeedback", ui_colors::Rgb(0x7C8DA6)}};
    const auto scale = Scale(0, 1, false);
    for (std::size_t k = 0; k < targets.size(); ++k)
    {
        const auto track = BuildAutomationTrack(state_->Document(), EffectCommandType::BusVolume, targets[k].target, false);
        if (k != 0 && track.commands.empty())
            continue;
        PlotCurve(lane, track, 1, targets[k].color, scale);
    }
}

std::wstring VolumeChannel::KindCell(const EffectCommand &command) const
{
    return Wide(std::string(EffectTarget(command)));
}

void VolumeChannel::DrawBusRow(Rect row)
{
    const std::array<std::wstring, 3> names{L"HitSound", L"TickSound", L"UserInputFeedback"};
    const auto found = std::ranges::find(names, Wide(state_->EffectForm().audioBus));
    Segmented(row, names, static_cast<std::size_t>(found - names.begin()), [names](const EditorActionContext &context, std::size_t i) {
        context.state.EditEffectForm([&](auto &form) { form.audioBus = Utf8(names[i]); });
        context.state.RequestRebuild();
    });
}
