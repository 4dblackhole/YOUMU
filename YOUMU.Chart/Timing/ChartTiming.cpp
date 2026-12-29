#include "Timing/ChartTiming.h"
#include <algorithm>
#include <iterator>
#include <utility>

namespace
{
    // One whole note at BPM 1.
    constexpr long double MicrosecondsPerWholeNote = 240'000'000.0L;
} // namespace

ChartBeats::ChartBeats(const BeatSpan &lead, std::vector<BeatSpan> spans) : lead_(lead), spans_(std::move(spans)) {}

long double ChartBeats::WholeNotesAt(const RhythmTime time) const noexcept
{
    const auto microseconds = static_cast<long double>(time.count());
    const auto next = std::ranges::upper_bound(spans_, microseconds, {}, &BeatSpan::beginMicroseconds);
    const BeatSpan &span = next == spans_.begin() ? lead_ : *std::prev(next);
    return span.wholeNotes +
           (microseconds - span.beginMicroseconds) * static_cast<long double>(span.bpm) / MicrosecondsPerWholeNote;
}
