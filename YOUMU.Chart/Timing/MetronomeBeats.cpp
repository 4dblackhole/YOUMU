#include "Timing/MetronomeBeats.h"
#include "Contract/ContractFailure.h"
#include <algorithm>

std::vector<MetronomeBeat> CompileQuarterBeats(const MusicalTimeline &timeline, std::int64_t lastMeasure,
                                               RhythmTime end)
{
    if (lastMeasure < 0 || lastMeasure > MaximumMeasureCount)
        FailContract("Metronome measure range is invalid.");
    std::vector<MetronomeBeat> beats;
    for (std::int64_t measure = 0; measure <= lastMeasure; ++measure)
    {
        const auto length = timeline.MeasureLength(measure);
        // A beat that cannot be computed exactly or lies past the clock is not in the chart's time.
        const auto origin = timeline.TryWholeNotes({measure, {}});
        if (!origin)
            continue;
        for (Rational offset{}; offset < length; offset = offset + Rational{1, 4})
        {
            const auto beat = origin->TryAdd(offset);
            if (!beat)
                break;
            const auto found = timeline.TryPositionAtWholeNotes(*beat);
            const auto *position = std::get_if<MusicalPosition>(&found);
            if (!position || timeline.CheckPosition(*position) || !timeline.IsPositionActive(*position))
                continue;
            const auto time = timeline.Compile(*position);
            if (time <= end)
                beats.push_back({time, offset == Rational{}});
        }
    }
    std::ranges::stable_sort(beats, [](RhythmTime left, RhythmTime right)
    {
        return left < right;
    }, &MetronomeBeat::time);
    return beats;
}
