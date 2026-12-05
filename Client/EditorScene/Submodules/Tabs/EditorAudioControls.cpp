#include "EditorAudioTab.h"
#include "../EditorNodes.h"
#include <algorithm>
#include <format>

using namespace PhantomCore;
using namespace editor_ui;

namespace
{
    // The tool row: its place under the tab bar, the metronome switch at the left, the range steps after it, and the
    // offset steps and field at the right end.
    constexpr float ToolsTop = 10, ToolsHeight = 40, SideInset = 24, SwitchWidth = 150, ZoomGap = 28;
    constexpr float StepSize = 26, StepGap = 2, WindowWidth = 50, TextHeight = 20;
    constexpr float OffsetStepWidth = 40, OffsetGap = 6, OffsetWidth = 92, OffsetHeight = 32, OffsetCaptionWidth = 54;

    // A control's rect centred on the row's middle.
    [[nodiscard]] Rect Centred(const float x, const float width, const float height) noexcept
    {
        return {x, (ToolsHeight - height) * .5F, width, height};
    }

    [[nodiscard]] EditorAction OffsetStep(const double delta)
    {
        return [delta](const EditorActionContext &context) {
            const double now = context.state.Document().Header().PatternOffsetMilliseconds();
            context.state.ReportRefusal(context.state.SetPatternOffset(now + delta));
        };
    }
} // namespace

void EditorAudioTab::DeclareTools()
{
    EditorForm &form = FormOf();
    const auto &looks = view_.Theme().Editor();
    tools_.metronome = form.Switch({}, L"", [](const EditorActionContext &context, const bool on) {
        if (context.state.Metronome().Enabled() != on)
            context.state.ToggleMetronome();
    });
    tools_.zoomOut = form.Button({}, L"−", looks.audioStep,
                                 [](const EditorActionContext &context) { context.state.ZoomAudioOut(); });
    tools_.window = form.Label({}, L"", looks.audioWindow, TextAlignment::Center);
    tools_.zoomIn = form.Button({}, L"+", looks.audioStep,
                                [](const EditorActionContext &context) { context.state.ZoomAudioIn(); });
    tools_.offsetCaption = form.Label({}, L"", looks.audioCaption, TextAlignment::Trailing);
    tools_.offsetDecrease = form.Button({}, L"", looks.audioStep, OffsetStep(-1));
    tools_.offset = form.Field({}, L"", true, NumberCommit([](EditorWorkspace &state, const double milliseconds) {
        return state.SetPatternOffset(milliseconds);
    }));
    tools_.offsetIncrease = form.Button({}, L"", looks.audioStep, OffsetStep(1));
}

void EditorAudioTab::ShowTools()
{
    PlaceForm({0, editor_layout::BodyTop + ToolsTop, frame_.width, ToolsHeight});
    EditorForm &form = FormOf();
    // The metronome and the range from the left.
    form.Place(tools_.metronome, {SideInset, 0, SwitchWidth, ToolsHeight});
    const float zoomX = SideInset + SwitchWidth + ZoomGap;
    form.Place(tools_.zoomOut, Centred(zoomX, StepSize, StepSize));
    form.Place(tools_.window, Centred(zoomX + StepSize + StepGap, WindowWidth, TextHeight));
    form.Place(tools_.zoomIn, Centred(zoomX + StepSize + StepGap * 2 + WindowWidth, StepSize, StepSize));
    // The offset from the right end: Offset, −1, the field, +1.
    const float plusX = frame_.width - SideInset - OffsetStepWidth;
    const float valueX = plusX - OffsetGap - OffsetWidth, minusX = valueX - OffsetGap - OffsetStepWidth;
    form.Place(tools_.offsetCaption, Centred(minusX - OffsetGap - OffsetCaptionWidth, OffsetCaptionWidth, TextHeight));
    form.Place(tools_.offsetDecrease, Centred(minusX, OffsetStepWidth, StepSize));
    form.Place(tools_.offset, Centred(valueX, OffsetWidth, OffsetHeight));
    form.Place(tools_.offsetIncrease, Centred(plusX, OffsetStepWidth, StepSize));

    form.SetText(tools_.metronome, std::wstring(texts_.Get("Editor.metronome")));
    form.SetOn(tools_.metronome, state_.Metronome().Enabled());
    form.SetText(tools_.window, std::format(L"{:.1f} s", state_.AudioWindow()));
    form.SetText(tools_.offsetCaption, std::wstring(texts_.Get("Editor.offset")));
    form.SetText(tools_.offsetDecrease, std::wstring(texts_.Get("Editor.offsetDecrease")));
    form.SetText(tools_.offsetIncrease, std::wstring(texts_.Get("Editor.offsetIncrease")));
    form.SetText(tools_.offset, editor_nodes::NumberText(state_.Document().Header().PatternOffsetMilliseconds()));
}

void EditorAudioTab::DrawAudioAlignment(double begin)
{
    const auto waveform = audioTracks_[0];
    const auto hits = audioTracks_[2];
    const double end = begin + state_.AudioWindow();
    const auto xAt = [&](double seconds)
    { return waveform.x + static_cast<float>((seconds - begin) / state_.AudioWindow()) * waveform.width; };
    const auto &beats = state_.Metronome().Beats();
    for (auto beat = std::ranges::lower_bound(beats, begin, {}, &EditorMetronome::Beat::seconds);
         beat != beats.end() && beat->seconds < end; ++beat)
    {
        const float x = xAt(beat->seconds);
        Box({x, waveform.y, beat->accent ? 2.0F : 1.0F, 6}, Blue);
        Box({x, waveform.y + 6, 1, waveform.height - 6}, {Blue.red, Blue.green, Blue.blue, beat->accent ? .5F : .2F});
    }
    // Expected hits are marked on the spectrum's own overlay so its tiles cannot cover them.
    auto &overlay = *audioOverlays_[1];
    const auto &markers = state_.Analysis().Markers();
    for (auto marker = std::ranges::lower_bound(markers, begin, {}, &AudioMarker::seconds);
         marker != markers.end() && marker->seconds < end; ++marker)
        overlay.AddRectangle({xAt(marker->seconds) - waveform.x, hits.height - 8, 2, 8}, Blue, 0);
}
