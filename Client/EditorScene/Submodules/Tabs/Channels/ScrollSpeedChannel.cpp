#include "ScrollSpeedChannel.h"
#include "Presentation/DisplayText.h"
#include <array>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace theme = ui_colors::theme;

namespace
{
    // The lines' names are the kinds' labels (Editor.effectTypes: 3 Whole, 2 Separate).
    constexpr std::array SpeedLines{BundleChannel::Line{EffectCommandType::ScrollSpeed, "Editor.effectTypes.3"},
                                    BundleChannel::Line{EffectCommandType::NoteSpeed, "Editor.effectTypes.2"},
                                    BundleChannel::Line{std::nullopt, "Editor.speedOverall"}};
    static_assert(SpeedLines.size() == editor_layout::HeadLines(editor_layout::Channel::ScrollSpeed));
    // The curves' range: the band's bottom is .4x and its top 2x.
    constexpr float SlowestShown = .4F, FastestShown = 2;
    constexpr float DashStep = 6, DashWidth = 3;
} // namespace

ScrollSpeedChannel::ScrollSpeedChannel(EditorView &view, EditorWorkspace &state, TextCatalog &texts) noexcept
    : BundleChannel(view, state, texts, editor_layout::Channel::ScrollSpeed, "Editor.channelScrollSpeed", SpeedLines)
{
}

std::wstring ScrollSpeedChannel::HeadValue(MusicalPosition, const std::size_t line) const
{
    const auto type = SpeedLines[line].type;
    if (!type)
        return std::wstring(display_text::NoValue);
    return std::format(L"{:.2f}", AutomationValueAt(*type, {}, 1));
}

void ScrollSpeedChannel::DrawLine(const ComposeGraph &band, const std::size_t index)
{
    const auto type = Lines()[index].type;
    if (!type)
        return;
    const auto &kinds = view_.Theme().Compose().kinds;
    const auto scale = Scale(band, SlowestShown, FastestShown, false);
    // 1x dashed under the curve.
    const float one = scale.Y(1);
    for (float x = band.Left(); x < band.Right(); x += DashStep)
        Box({x, one, DashWidth, 1}, ui_colors::Faded(theme::Brand, .35F));
    const auto track = BuildAutomationTrack(state_->Document(), *type, {}, true);
    PlotCurve(band, track, 1, *type == EffectCommandType::ScrollSpeed ? kinds.scroll : kinds.note, scale);
}
