#pragma once
#include "Common/RhythmTypes.h"
#include <vector>

// A stretch of the chart with one tempo: `wholeNotes` at `begin`, moving on at `bpm`; bpm 0 stands still (a delay).
struct BeatSpan
{
    long double beginMicroseconds{};
    long double wholeNotes{};
    double bpm{};
};

// Which beat the chart is at, by time alone. It needs no musical position, so every kind of chart file can make one.
class ChartBeats final
{
  public:
    ChartBeats() = default;
    // `lead` holds before the first of `spans`, at any time; `spans` are in time order.
    ChartBeats(const BeatSpan &lead, std::vector<BeatSpan> spans);
    [[nodiscard]] long double WholeNotesAt(RhythmTime time) const noexcept;

  private:
    BeatSpan lead_;
    std::vector<BeatSpan> spans_;
};

struct MetronomeBeat
{
    RhythmTime time;
    bool accent{};
};

// What play still needs of a chart's tempo once its notes have their times.
struct ChartTiming
{
    // The tempo that scroll speed 1 is measured against.
    double baseBpm{120.0};
    // Every measure in order, also one a negative delay left without length.
    std::vector<RhythmTime> measureStarts;
    ChartBeats beats;
};
