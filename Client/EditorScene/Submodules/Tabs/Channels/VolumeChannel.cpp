#include "VolumeChannel.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string_view>
#include <utility>
#include <vector>
using namespace PhantomCore;

using namespace editor_ui;

namespace
{
    // The targets in the form's order, each with its curve's colour.
    struct BusCurve
    {
        std::string_view target;
        Color color;
    };
    constexpr std::array Targets{BusCurve{"HitSound", ui_colors::Rgb(0x2A93E8)},
                                 BusCurve{"TickSound", ui_colors::Rgb(0xE39A1E)},
                                 BusCurve{"UserInputFeedback", ui_colors::Rgb(0x7C8DA6)}};
} // namespace

std::wstring VolumeChannel::HeadValue(MusicalPosition) const
{
    return std::format(L"{}%", std::lround(AutomationValueAt(EffectCommandType::BusVolume, "HitSound", 1) * 100));
}

void VolumeChannel::DrawGraph(const ComposeGraph &graph)
{
    const auto scale = Scale(graph, 0, 1, false);
    for (std::size_t k = 0; k < Targets.size(); ++k)
    {
        const auto track =
            BuildAutomationTrack(state_->Document(), EffectCommandType::BusVolume, Targets[k].target, false);
        if (k != 0 && track.commands.empty())
            continue;
        PlotCurve(graph, track, 1, Targets[k].color, scale);
    }
}

std::wstring VolumeChannel::TargetName(const std::string_view target) const
{
    return target == "UserInputFeedback" ? std::wstring(texts_->Get("Editor.feedbackBus")) : Wide(std::string(target));
}

std::wstring VolumeChannel::KindCell(const EffectCommand &command) const
{
    return TargetName(EffectTarget(command));
}

std::optional<EditorForm::Id> VolumeChannel::DeclareBus(EditorForm &form, const Rect body, const float y) const
{
    std::vector<std::wstring> names;
    for (const auto &target : Targets)
        names.push_back(TargetName(target.target));
    return PanelChoice(form, {body.x, y, body.width, PanelRow}, std::move(names),
                       [](const EditorActionContext &context, const std::size_t index) {
                           context.state.EditEffectForm(
                               [index](auto &form) { form.audioBus = std::string(Targets[index].target); });
                       });
}

void VolumeChannel::ShowBus(EditorForm &form, const EditorForm::Id bus) const
{
    const auto found = std::ranges::find(Targets, state_->EffectForm().audioBus, &BusCurve::target);
    if (found != Targets.end())
        form.SetChosen(bus, static_cast<std::size_t>(found - Targets.begin()));
}
