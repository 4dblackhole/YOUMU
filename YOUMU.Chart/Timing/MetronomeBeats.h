#pragma once
#include "Timing/MusicalTimeline.h"
#include <cstdint>
#include <vector>
struct MetronomeBeat
{
    RhythmTime time;
    bool accent{};
};
// The quarter notes of measures 0..lastMeasure (at most 100,000) at or before `end`, an accent on each measure start.
std::vector<MetronomeBeat> CompileQuarterBeats(const MusicalTimeline &timeline, std::int64_t lastMeasure,
                                               RhythmTime end);
