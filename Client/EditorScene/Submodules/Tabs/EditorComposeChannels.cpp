#include "../EditorTimeAxis.h"
#include "EditorComposeTab.h"
#include <algorithm>
#include <cmath>
#include <format>
using namespace PhantomCore;

using namespace editor_ui;
namespace layout = editor_layout;
namespace theme = ui_colors::theme;

void EditorComposeTab::DrawChannels()
{
    const auto axis = EditorTimeAxis::Realtime(state_->Document().Timeline(), state_->Score().realtimeZoom, Areas().judgeX,
                                               state_->TimeMilliseconds());
    const ComposeLane lane{axis, layout::HeadWidth, ContentRight()};
    for (auto *channel : channels_)
        channel->DrawLane(lane);
}

void EditorComposeTab::DrawWaveform()
{
    constexpr float Step = 3, Top = layout::LaneWaveTop, Height = layout::LaneWaveHeight, Middle = Top + Height * .5F;
    // A full-scale sample reaches this share of the strip on each side of its middle.
    constexpr float Reach = .45F;
    const float left = layout::HeadWidth, right = ContentRight();
    Box({left, Top, right - left, Height}, ui_colors::Rgb(0x0E1424));
    Box({left, Top, right - left, 1}, ui_colors::Rgb(0xFFFFFF, .12F));
    const auto &sounds = state_->Analysis().Data().sounds;
    const auto music = sounds.find("Music");
    if (music == sounds.end() || !music->second.pcm)
        return;
    const auto axis = EditorTimeAxis::Realtime(state_->Document().Timeline(), state_->Score().realtimeZoom,
                                               Areas().judgeX, state_->TimeMilliseconds());
    const double begin = axis.TimeAt(left).count() / 1'000'000.0;
    const double window = axis.TimeAt(right).count() / 1'000'000.0 - begin;
    const auto columns = static_cast<std::size_t>(std::max(1.0F, (right - left) / Step));
    const auto peaks = BuildAudioWaveform(*music->second.pcm, begin, window, columns);
    for (std::size_t column = 0; column < peaks.size(); ++column)
    {
        const float upper = std::clamp(peaks[column].maximum, -1.0F, 1.0F) * Height * Reach;
        const float lower = std::clamp(peaks[column].minimum, -1.0F, 1.0F) * Height * Reach;
        if (upper > lower)
            Box({left + Step * static_cast<float>(column), Middle - upper, Step - 1, upper - lower},
                ui_colors::Rgb(0x35C47A));
    }
}

void EditorComposeTab::DrawCutsAndRange()
{
    const auto &document = state_->Document();
    const auto &timeline = document.Timeline();
    const float left = layout::HeadWidth, right = ContentRight();
    const auto axis = EditorTimeAxis::Realtime(timeline, state_->Score().realtimeZoom, Areas().judgeX,
                                               state_->TimeMilliseconds());
    // A negative delay removes the section from its new time up to the directive's former time.
    const float top = layout::LaneTop, bottom = layout::ChannelsBottom;
    for (const auto &directive : document.Timing())
    {
        const bool cut = directive.type == TimingDirectiveType::DelayMilliseconds && directive.value < 0;
        if (!cut || !timeline.IsPositionActive(directive.position))
            continue;
        const auto begin = timeline.Compile(directive.position);
        const auto end = begin + Microseconds(-directive.value);
        const float x0 = std::max(left, axis.X(begin)), x1 = std::min(right, axis.X(end));
        if (x1 <= x0)
            continue;
        Box({x0, top, x1 - x0, bottom - top}, ui_colors::Rgb(0xE5484D, .16F));
        // Diagonal hatching over the lane down to the waveform, drawn as short steps.
        constexpr float Hatched = layout::LaneWaveTop - layout::LaneTop;
        for (float start = x0 - Hatched; start < x1; start += 10)
            for (float d = 0; d < Hatched; d += 3)
            {
                const float x = start + d;
                if (x >= x0 && x < x1)
                    Box({x, top + Hatched - d - 3, 1.5F, 3}, ui_colors::Rgb(0xE5484D, .45F));
            }
        Box({axis.X(begin) - 1, top, 2, bottom - top}, ui_colors::Rgb(0xE5484D));
        Box({axis.X(end) - 1, top, 2, bottom - top}, ui_colors::Rgb(0xE5484D));
    }

    // The dragged beat range: a wash on the ruler, gold edges and its extent with the note count.
    const auto &range = state_->NoteSelectionRange();
    if (!range)
        return;
    const float a = axis.X(timeline.Compile(range->first)), b = axis.X(timeline.Compile(range->second));
    const float x0 = std::clamp(std::min(a, b), left, right), x1 = std::clamp(std::max(a, b), left, right);
    Box({x0, layout::TrackTop, std::max(0.0F, x1 - x0), layout::RulerHeight},
        ui_colors::Faded(ui_colors::theme::Brand, .16F));
    for (const float x : {a, b})
        if (x >= left && x <= right)
            Box({x - 1, layout::TrackTop, 2, layout::RulerHeight + layout::LaneHeight}, theme::Sun);
    std::size_t notes = 0;
    for (const auto id : state_->SelectedNoteIds())
        if (const auto note = document.FindNote(id); note && note->head.note.sourceOrder == id)
            ++notes;
    const auto label = [](MusicalPosition p) {
        return std::format(L"{} · {}", p.measure + 1, Wide(Fraction(p.fraction)));
    };
    DrawComposeChip(view_, std::max(x0, left + 4) - 3, layout::TrackTop + layout::RulerHeight * .5F,
                    std::format(L"{} → {} · {} {}", label(range->first), label(range->second), notes,
                                texts_->Get("Editor.notesSuffix")),
                    theme::BrandDeep, false);
}
