#include "AudioEffectsChannel.h"
#include "Presentation/DisplayText.h"
#include <algorithm>
#include <cmath>
#include <array>
#include <format>
#include <string_view>
using namespace PhantomCore;

using namespace editor_ui;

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

void AudioEffectsChannel::DrawGraph(const ComposeGraph &graph)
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
    const float top = graph.area.y;
    for (const auto &effect : effects)
    {
        const auto track = BuildAutomationTrack(state_->Document(), effect.type, {}, true);
        if (track.commands.empty())
            continue;
        const bool filter = effect.type != EffectCommandType::ReverbSend;
        const double fallback = effect.type == EffectCommandType::LowPassCutoff ? 20000 : effect.type == EffectCommandType::HighPassCutoff ? 20 : 0;
        PlotCurve(graph, track, fallback, effect.color, Scale(graph, 0, 1, filter));
        for (std::size_t i = 0; i < track.commands.size(); ++i)
        {
            const float x = graph.axis.X(track.spans[i].first);
            if (!graph.Visible(x, 90))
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

std::optional<EditorForm::Id> AudioEffectsChannel::DeclareBus(EditorForm &form, const Rect body, const float y) const
{
    PanelCaptionAt(form, body, y, std::wstring(texts_->Get("Editor.audioBus")));
    return PanelButton(form, PanelCell(body, y), L"", [](const EditorActionContext &context) {
        constexpr std::array<std::string_view, 4> buses{"Music", "HitSound", "TickSound", "UserInputFeedback"};
        auto next = std::ranges::find(buses, context.state.EffectForm().audioBus);
        next = next == buses.end() || next + 1 == buses.end() ? buses.begin() : next + 1;
        context.state.EditEffectForm([next](auto &form) { form.audioBus = std::string(*next); });
    });
}

void AudioEffectsChannel::ShowBus(EditorForm &form, const EditorForm::Id bus) const
{
    form.SetText(bus, Wide(state_->EffectForm().audioBus));
}
