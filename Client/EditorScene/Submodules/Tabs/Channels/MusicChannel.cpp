#include "MusicChannel.h"
#include <algorithm>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

std::wstring MusicChannel::HeadValue(MusicalPosition) const
{
    return std::format(L"{:g} ms", state_.Document().Header().PatternOffsetMilliseconds());
}

void MusicChannel::DrawLane(const ComposeLane &lane)
{
    // The waveform of the music around the cursor.
    constexpr float Step = 3;
    const float left = lane.left, right = lane.right;
    constexpr float top = layout::ChannelTop(layout::Channel::Music), h = layout::ChannelHeight(layout::Channel::Music) - 1;
    Box({left, top, right - left, h}, ui_colors::Rgb(0x0E1424, .92F));
    const auto &sounds = state_.Analysis().Data().sounds;
    const auto music = sounds.find("Music");
    if (music == sounds.end() || !music->second.pcm)
        return;
    const double begin = lane.axis.TimeAt(left).count() / 1'000'000.0;
    const double window = (lane.axis.TimeAt(right).count() - lane.axis.TimeAt(left).count()) / 1'000'000.0;
    const auto columns = static_cast<std::size_t>(std::max(1.0F, (right - left) / Step));
    const auto peaks = BuildAudioWaveform(*music->second.pcm, begin, window, columns);
    const float middle = top + h * .5F;
    for (std::size_t column = 0; column < peaks.size(); ++column)
    {
        const float upper = std::clamp(peaks[column].maximum, -1.0F, 1.0F) * h * .45F;
        const float lower = std::clamp(peaks[column].minimum, -1.0F, 1.0F) * h * .45F;
        if (upper > lower)
            Box({left + Step * static_cast<float>(column), middle - upper, Step - 1, upper - lower},
                ui_colors::Rgb(0x35C47A));
    }
}

void MusicChannel::DrawPanel(Rect body)
{
    const auto offset = state_.Document().Header().PatternOffsetMilliseconds();
    Label({body.x, body.y, 60, 32}, std::wstring(texts_.Get("Editor.offset")), {13, theme::InkSoft, TextAlignment::Leading, 700});
    const Rect minus{body.x + 64, body.y, 40, 32}, value{body.x + 108, body.y, 92, 32}, plus{body.x + 204, body.y, 40, 32};
    Button(minus, std::wstring(texts_.Get("Editor.offsetDecrease")), [](const EditorActionContext &context) {
        context.state.ReportRefusal(context.state.SetPatternOffset(context.state.Document().Header().PatternOffsetMilliseconds() - 1));
    });
    InputField(value, std::wstring(Texts().offsetMilliseconds), std::format(L"{:g}", offset),
               [](const EditorActionContext &context, const std::string &typed) -> std::optional<std::string> {
                   const auto milliseconds = ParseNumber(typed);
                   if (const auto *rejected = std::get_if<std::string>(&milliseconds))
                       return *rejected;
                   if (auto refused = context.state.SetPatternOffset(std::get<double>(milliseconds)))
                       return std::move(refused->message);
                   return std::nullopt;
               },
               true, false);
    Button(plus, std::wstring(texts_.Get("Editor.offsetIncrease")), [](const EditorActionContext &context) {
        context.state.ReportRefusal(context.state.SetPatternOffset(context.state.Document().Header().PatternOffsetMilliseconds() + 1));
    });
    DrawSwitch({body.x, body.y + 48, body.width, 32}, std::wstring(texts_.Get("Editor.metronome")),
               state_.Metronome().Enabled(), [](const EditorActionContext &context) { context.state.ToggleMetronome(); });
    Button({body.x, body.y + 96, 96, 32}, std::wstring(texts_.Get("Editor.tabs.1")),
           [](const EditorActionContext &context) { context.state.SelectTab(EditorTab::Audio); });
}
