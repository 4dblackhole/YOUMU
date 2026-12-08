#include "AudioEffectsChannel.h"
#include "Presentation/DisplayText.h"
#include <algorithm>
#include <cmath>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;

namespace
{
    std::wstring Hertz(double value)
    {
        if (value >= 1000)
            return std::format(L"{:g}k", std::round(value / (value >= 10000 ? 1000 : 100)) / (value >= 10000 ? 1 : 10));
        return std::format(L"{}", std::lround(value));
    }
} // namespace

std::wstring AudioEffectsChannel::HeadValue(MusicalPosition) const
{
    std::wstring text;
    const auto append = [&text](std::wstring part) { text += (text.empty() ? L"" : L" · ") + part; };
    const double reverb = AutomationValueAt(EffectCommandType::ReverbSend, {}, 0);
    const double lowPass = AutomationValueAt(EffectCommandType::LowPassCutoff, {}, 20000);
    const double highPass = AutomationValueAt(EffectCommandType::HighPassCutoff, {}, 20);
    if (reverb != 0)
        append(std::format(L"Rev {:.2f}", reverb));
    if (lowPass != 20000)
        append(std::format(L"LP {}", std::lround(lowPass)));
    if (highPass != 20)
        append(std::format(L"HP {}", std::lround(highPass)));
    return text.empty() ? std::wstring(display_text::NoValue) : text;
}

void AudioEffectsChannel::DrawLane(const ComposeLane &lane)
{
    // Only the effects in use, each on its own scale, with a short name on its points.
    struct EffectCurve
    {
        EffectCommandType type;
        std::string_view name;
        Color color;
    };
    const std::array effects{EffectCurve{EffectCommandType::ReverbSend, "Rev", ui_colors::Rgb(0x14A39A)},
                             EffectCurve{EffectCommandType::LowPassCutoff, "LP", ui_colors::Rgb(0xE0603A)},
                             EffectCurve{EffectCommandType::HighPassCutoff, "HP", ui_colors::Rgb(0x7A5AE0)}};
    constexpr float top = layout::ChannelTop(layout::Channel::AudioEffects);
    for (const auto &effect : effects)
    {
        const auto track = BuildAutomationTrack(state_->Document(), effect.type, {}, true);
        if (track.commands.empty())
            continue;
        const bool filter = effect.type != EffectCommandType::ReverbSend;
        const double fallback = effect.type == EffectCommandType::LowPassCutoff ? 20000 : effect.type == EffectCommandType::HighPassCutoff ? 20 : 0;
        PlotCurve(lane, track, fallback, effect.color, Scale(0, 1, filter));
        for (std::size_t i = 0; i < track.commands.size(); ++i)
        {
            const float x = lane.axis.X(track.spans[i].first);
            if (!lane.Visible(x, 90))
                continue;
            const auto &command = *track.commands[i];
            const auto value = [&](double v) { return filter ? Hertz(v) : std::format(L"{:.2f}", v); };
            auto text = std::wstring(effect.name.begin(), effect.name.end()) + L" " + value(command.beginValue);
            if (command.endPosition)
                text += L"→" + value(command.endValue);
            Chip(x + 4, top + 10, text + (filter ? L" Hz" : L""), effect.color, false, 15);
        }
    }
}

void AudioEffectsChannel::DrawBusRow(Rect row)
{
    Button(row, std::wstring(texts_->Get("Editor.audioBus")) + L"  " + Wide(state_->EffectForm().audioBus),
           [](const EditorActionContext &context) {
        constexpr std::array<std::string_view, 4> buses{"Music", "HitSound", "TickSound", "UserInputFeedback"};
        auto next = std::ranges::find(buses, context.state.EffectForm().audioBus);
        next = next == buses.end() || next + 1 == buses.end() ? buses.begin() : next + 1;
        context.state.EditEffectForm([next](auto &form) { form.audioBus = std::string(*next); });
        context.state.RequestRebuild();
    });
}
