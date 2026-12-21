#include "EditorChangeMarks.h"
#include "ComposeAutomationTrack.h"
#include "Presentation/UiColors.h"
#include <algorithm>
#include <array>
#include <string_view>

using namespace PhantomCore;

Color TimingColor(const TimingDirective &directive, const UiTheme::ComposeLooks &looks)
{
    const std::array colors{std::pair{TimingDirectiveType::Bpm, looks.kinds.bpm},
                            std::pair{TimingDirectiveType::MeasureLength, looks.kinds.length}};
    const auto found = std::ranges::find(colors, directive.type, &std::pair<TimingDirectiveType, Color>::first);
    return found == colors.end() ? looks.kinds.delay : found->second;
}

Color EffectColor(const EffectCommand &command, const UiTheme::ComposeLooks &looks)
{
    // The buses in the Volume row's order, the effects in the Audio FX row's, the zones in zoneColors'.
    constexpr std::array<std::string_view, 3> Buses{"HitSound", "TickSound", "UserInputFeedback"};
    constexpr std::array AudioEffects{EffectCommandType::ReverbSend, EffectCommandType::LowPassCutoff,
                                      EffectCommandType::HighPassCutoff};
    constexpr std::array Zones{EffectCommandType::SyncopationZone, EffectCommandType::Highlight,
                               EffectCommandType::MeasureLineVisible};
    const auto type = command.Type();
    if (type == EffectCommandType::ScrollSpeed)
        return looks.kinds.scroll;
    if (type == EffectCommandType::NoteSpeed)
        return looks.kinds.note;
    if (type == EffectCommandType::OverallSpeed)
        return looks.kinds.overall;
    if (type == EffectCommandType::BusVolume)
    {
        const auto bus = std::ranges::find(Buses, EffectTarget(command));
        return bus == Buses.end() ? looks.kinds.buses.front()
                                  : looks.kinds.buses[static_cast<std::size_t>(bus - Buses.begin())];
    }
    if (const auto effect = std::ranges::find(AudioEffects, type); effect != AudioEffects.end())
        return looks.kinds.audioEffects[static_cast<std::size_t>(effect - AudioEffects.begin())];
    if (const auto zone = std::ranges::find(Zones, type); zone != Zones.end())
        return looks.zoneColors[static_cast<std::size_t>(zone - Zones.begin())];
    return ui_colors::theme::Caption;
}

Color HitSoundColor(const int keyType, const std::span<const EditorSoundChoice> choices,
                    const UiTheme::ComposeLooks &looks)
{
    const bool first = !choices.empty() && choices.front().keyType == keyType;
    return first ? looks.kinds.don : looks.kinds.kat;
}

std::vector<EditorChangeMark> ChangeMarks(const IEditorDocument &document, const UiTheme::ComposeLooks &looks,
                                          const std::span<const EditorSoundChoice> choices)
{
    std::vector<EditorChangeMark> marks;
    const auto &timing = document.Timing();
    const auto &effects = document.Effects();
    marks.reserve(timing.size() + effects.commands.size() + effects.hitSoundChanges.size());
    for (std::size_t i = 0; i < timing.size(); ++i)
        marks.push_back({EditorPanel::Timing, i, timing[i].position, TimingColor(timing[i], looks)});
    for (std::size_t i = 0; i < effects.commands.size(); ++i)
    {
        const auto &command = effects.commands[i];
        if (const auto row = ChannelOf(command.Type()))
            marks.push_back({*row, i, command.position, EffectColor(command, looks)});
    }
    for (std::size_t i = 0; i < effects.hitSoundChanges.size(); ++i)
    {
        const auto &change = effects.hitSoundChanges[i];
        marks.push_back({EditorPanel::HitSounds, effects.commands.size() + i, change.position,
                         HitSoundColor(change.keyType, choices, looks)});
    }
    return marks;
}

std::vector<std::pair<RhythmTime, RhythmTime>> HighlightSpans(const IEditorDocument &document, const RhythmTime end)
{
    const auto track = BuildAutomationTrack(document, EffectCommandType::Highlight, {}, true);
    std::vector<std::pair<RhythmTime, RhythmTime>> spans;
    std::optional<RhythmTime> on;
    for (std::size_t i = 0; i < track.commands.size(); ++i)
    {
        const bool lit = track.commands[i]->endValue >= .5;
        const RhythmTime at = track.spans[i].first;
        if (lit && !on)
            on = at;
        if (!lit && on)
        {
            spans.emplace_back(*on, at);
            on.reset();
        }
    }
    if (on && *on < end)
        spans.emplace_back(*on, end);
    return spans;
}
