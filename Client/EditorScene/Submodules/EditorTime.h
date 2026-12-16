#pragma once
#include "Timing/MusicalTimeline.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <variant>

// Ends the process for an editor time the workspace should never hold (FailContract, defined in EditorTime.cpp so this
// header stays free of the contract header).
[[noreturn]] void FailEditorTimeContract(std::string_view what,
                                         std::source_location where = std::source_location::current()) noexcept;

// Why a typed or computed editor time has no place on the rhythm clock or the measure grid.
inline constexpr std::string_view EditorTimeOutOfClock = "Editor time must fit the rhythm clock's microsecond range.";
inline constexpr std::string_view EditorTimeBeyondMeasures = "Editor time is beyond 100,000 measures.";

// The time on the rhythm clock, or nothing when it does not fit (EditorTimeOutOfClock).
[[nodiscard]] inline std::optional<RhythmTime> TryMicroseconds(double milliseconds) noexcept
{
    using Time = RhythmTime;
    const long double value = static_cast<long double>(milliseconds) * 1000;
    if (!std::isfinite(value) || value <= std::numeric_limits<Time::rep>::lowest() + 1.0L ||
        value >= std::numeric_limits<Time::rep>::max() - 1.0L)
        return std::nullopt;
    return Time{static_cast<Time::rep>(std::llround(value))};
}
inline RhythmTime Microseconds(double milliseconds)
{
    // For times the workspace holds, which Seek keeps on the clock.
    if (const auto time = TryMicroseconds(milliseconds))
        return *time;
    FailEditorTimeContract(EditorTimeOutOfClock);
}

// The measure that holds the time, or why there is none (EditorTimeOutOfClock, EditorTimeBeyondMeasures).
[[nodiscard]] inline std::variant<std::int64_t, std::string_view> FindMeasureNearTime(const MusicalTimeline &timeline,
                                                                                     double milliseconds)
{
    if (!TryMicroseconds(milliseconds))
        return EditorTimeOutOfClock;
    // Bound the exponential search without evaluating an unnecessarily distant
    // timestamp (very low BPM can overflow the clock at the final measure).
    std::int64_t low = 0, high = 1;
    const auto at = [&](std::int64_t measure) { return timeline.MeasureSpan(measure).begin.count() / 1000.0; };
    while (at(high) <= milliseconds)
    {
        if (high == MaximumMeasureCount)
            return EditorTimeBeyondMeasures;
        low = high;
        high = std::min(high * 2, MaximumMeasureCount);
    }
    while (low + 1 < high)
    {
        const auto middle = low + (high - low) / 2;
        if (at(middle) <= milliseconds)
            low = middle;
        else
            high = middle;
    }
    return low;
}
// FindMeasureNearTime for times the editor already holds (the cursor, a drawn edge), where none is a bug.
inline std::int64_t MeasureNearTime(const MusicalTimeline &timeline, double milliseconds)
{
    const auto found = FindMeasureNearTime(timeline, milliseconds);
    if (const auto *refused = std::get_if<std::string_view>(&found))
        FailEditorTimeContract(*refused);
    return std::get<std::int64_t>(found);
}

// The Beat grid. Beat division N is N steps to a whole note, the unit of YMP positions (1/16 = sixteenth notes,
// 1/4 = quarter notes). The grid starts again at every measure line: a measure is the YMP's own unit of time
// signature and timing changes (an osu! timing point becomes a measure), so a step is always the note value at the
// tempo in force, and a measure whose length is not whole steps ends with one shorter step. Drawing, snapping,
// stepping and the position caption all use this grid.

inline void CheckGridDivision(const int divisionsPerWholeNote)
{
    if (divisionsPerWholeNote <= 0) // The workspace keeps its division among the Beat divider's positive steps.
        FailEditorTimeContract("editor beat division must be positive");
}

// Grid steps in a measure: the last one may be shorter than a division.
[[nodiscard]] inline std::int64_t GridStepsInMeasure(const MusicalTimeline &timeline, const std::int64_t measure,
                                                     const int divisionsPerWholeNote)
{
    CheckGridDivision(divisionsPerWholeNote);
    const Rational length = timeline.MeasureLength(measure);
    const auto whole = length.Numerator() * divisionsPerWholeNote;
    return std::max<std::int64_t>(1, (whole + length.Denominator() - 1) / length.Denominator());
}

// Whether grid step `step` of a measure falls on a quarter note (a beat line).
[[nodiscard]] constexpr bool IsQuarterNoteStep(const std::int64_t step, const int divisionsPerWholeNote) noexcept
{
    return divisionsPerWholeNote > 0 && step * 4 % divisionsPerWholeNote == 0;
}

// The grid position nearest the time: a step of its measure or the next measure's line.
[[nodiscard]] inline MusicalPosition NearestGridPosition(const MusicalTimeline &timeline, const double milliseconds,
                                                         const int divisionsPerWholeNote)
{
    CheckGridDivision(divisionsPerWholeNote);
    const auto measure = MeasureNearTime(timeline, milliseconds);
    const long double start = timeline.PositionToWholeNotes({measure, {}}).Value();
    const long double into = std::max(0.0L, timeline.WholeNotesAtTime(Microseconds(milliseconds)) - start);
    const long double length = timeline.MeasureLength(measure).Value();
    // A time at the measure's end (rounding of the measure search) is the next measure's line.
    if (into >= length && measure + 1 < MaximumMeasureCount)
        return {measure + 1, {}};
    // A time past the int32 grid range of one measure (a measure years long) snaps to the last step that fits.
    constexpr auto LastStep = static_cast<long double>(std::numeric_limits<std::int32_t>::max() - 1);
    const long double steps = std::min(std::floor(std::min(into, length) * divisionsPerWholeNote), LastStep);
    const auto before = static_cast<std::int64_t>(steps);
    const Rational earlier{before, divisionsPerWholeNote};
    // The next grid position: the next step, or the measure line when the measure ends first.
    const long double next = std::min(length, static_cast<long double>(before + 1) / divisionsPerWholeNote);
    const bool later = next - into < into - earlier.Value();
    const bool nextMeasure = later && next >= length;
    if (nextMeasure && measure + 1 < MaximumMeasureCount)
        return {measure + 1, {}};
    if (later && !nextMeasure)
        return {measure, Rational{before + 1, divisionsPerWholeNote}};
    return {measure, earlier};
}

// One grid step from a grid position: forward to the next step or measure line, back to the previous step or to the
// last step of the measure before. It stays at the chart's start and at the last measure.
[[nodiscard]] inline MusicalPosition StepGridPosition(const MusicalTimeline &timeline, const MusicalPosition at,
                                                      const int divisionsPerWholeNote, const int direction)
{
    CheckGridDivision(divisionsPerWholeNote);
    MusicalPosition position = at;
    for (int moved = 0; moved < std::abs(direction); ++moved)
    {
        if (direction > 0)
        {
            // The step above the position, also from a position off the grid.
            const auto steps = position.fraction.Numerator() * divisionsPerWholeNote;
            const Rational next{steps / position.fraction.Denominator() + 1, divisionsPerWholeNote};
            if (next < timeline.MeasureLength(position.measure))
                position.fraction = next;
            else if (position.measure + 1 < MaximumMeasureCount)
                position = {position.measure + 1, {}};
            continue;
        }
        if (position.fraction > Rational{})
        {
            // A position off the grid (a note placed at another division) goes back to the step below it.
            const auto steps = position.fraction.Numerator() * divisionsPerWholeNote;
            const auto below = (steps - 1) / position.fraction.Denominator();
            position.fraction = Rational{below, divisionsPerWholeNote};
        }
        else if (position.measure > 0)
        {
            --position.measure;
            position.fraction = Rational{GridStepsInMeasure(timeline, position.measure, divisionsPerWholeNote) - 1,
                                         divisionsPerWholeNote};
        }
    }
    return position;
}

// The time one grid step (direction steps) from the grid position nearest milliseconds.
inline RhythmTime StepEditorTimeline(const MusicalTimeline &timeline, const double milliseconds,
                                     const int divisionsPerWholeNote, const int direction)
{
    const auto origin = NearestGridPosition(timeline, milliseconds, divisionsPerWholeNote);
    return timeline.Compile(StepGridPosition(timeline, origin, divisionsPerWholeNote, direction));
}
