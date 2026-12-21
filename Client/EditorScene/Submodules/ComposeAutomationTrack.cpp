#include "ComposeAutomationTrack.h"
#include <algorithm>

ComposeAutomationTrack BuildAutomationTrack(const IEditorDocument &document, EffectCommandType type,
                                            std::string_view target, bool anyTarget)
{
    ComposeAutomationTrack track{document, {}, {}};
    const auto &timeline = document.Timeline();
    for (const auto &command : document.Effects().commands)
    {
        if (command.Type() != type || !timeline.IsPositionActive(command.position))
            continue;
        if (!anyTarget && EffectTarget(command) != target)
            continue;
        track.commands.push_back(&command);
    }
    std::ranges::stable_sort(track.commands, {}, [&](const EffectCommand *c) { return c->position; });
    for (const auto *command : track.commands)
    {
        const auto begin = timeline.Compile(command->position);
        track.spans.emplace_back(begin, command->endPosition ? timeline.Compile(*command->endPosition) : begin);
    }
    return track;
}

double TrackValueAt(const ComposeAutomationTrack &track, EditorDisplayValues &values, RhythmTime time, double fallback)
{
    // The spans begin in order: the value is the last command's that began by `time`, found by binary search (a graph
    // reads the track at every few pixels).
    const auto next = std::ranges::upper_bound(track.spans, time, {}, &std::pair<RhythmTime, RhythmTime>::first);
    if (next == track.spans.begin())
        return fallback;
    const std::size_t i = static_cast<std::size_t>(next - track.spans.begin()) - 1;
    const auto [begin, end] = track.spans[i];
    const auto &command = *track.commands[i];
    if (command.endPosition && time < end && end > begin)
    {
        const double progress = static_cast<double>((time - begin).count()) / static_cast<double>((end - begin).count());
        return values.CurveValueAt(track.document, command, std::clamp(progress, 0.0, 1.0));
    }
    return command.endPosition ? command.endValue : command.beginValue;
}
