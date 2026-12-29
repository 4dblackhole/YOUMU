#pragma once

#include "Automation/AutomationFallback.h"
#include "Model/Submodules/CompiledChart.h"
#include "Model/Submodules/EditError.h"
#include "Timing/ChartTiming.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

// Why a pattern cannot be timed: the rule it breaks, and the timing directive or note that breaks it. A header value
// (Base BPM, Pattern Offset) has no entry.
struct TimelineRejection
{
    EditError error;
    std::optional<SourceLocation> entry;
};

class MusicalTimeline final
{
  public:
    struct MeasureTimeSpan
    {
        RhythmTime begin{}, end{};
        long double wholeNotes{};
        MusicalPosition sourceBegin{};
    };
    // The timeline of a pattern, or the first entry it cannot time. A hand-edited file or an edit may break a rule,
    // so this is a value. Every position the pattern holds, and every position up to the last measure, is computed
    // exactly and lands inside the microsecond clock; the queries below rely on that.
    [[nodiscard]] static std::variant<MusicalTimeline, TimelineRejection> TryCreate(
        const PatternDocument &pattern, RhythmDuration runtimeOffset = {});
    // Whether a note or effect position compiles: its fraction sums with its measure start in 64 bits, and its time
    // lies inside the clock (TryCreate checks the pattern's own notes this way). The caller has kept it inside its
    // measure range.
    [[nodiscard]] std::optional<EditError> CheckPosition(MusicalPosition position) const;
    // The checked forms of the position queries below, for positions an editor makes from input (a paste, the cursor,
    // a far measure). Each gives why the answer cannot be computed exactly or lies outside the measures or the clock.
    // Compile's checked form is CheckPosition. The queries below take positions and long notes the chart holds
    // (TryCreate and the mode's long-note rule checked them) or ones the caller checked with these forms; any other
    // is a programming error (FailContract).
    [[nodiscard]] std::optional<Rational> TryWholeNotes(MusicalPosition position) const noexcept;
    [[nodiscard]] std::variant<MusicalPosition, EditError> TryPositionAtWholeNotes(const Rational &beat) const;
    [[nodiscard]] std::variant<MusicalPosition, EditError> TryAddWholeNotes(MusicalPosition,
                                                                           const Rational &delta) const;
    [[nodiscard]] std::variant<MeasureTimeSpan, EditError> TryMeasureSpan(std::int64_t measure) const;

    [[nodiscard]] RhythmTime Compile(MusicalPosition position) const;
    [[nodiscard]] std::vector<CompiledPatternNote> CompileNotes(
        const PatternDocument &pattern) const;
    [[nodiscard]] std::vector<CompiledEffectCommand> CompileEffects(
        const EffectDocument &effects) const;
    // The same, from begins the caller compiled already: begins[i] is effects.commands[i].position compiled on this
    // timeline for an active command (an inactive one's entry is not read).
    [[nodiscard]] std::vector<CompiledEffectCommand> CompileEffects(
        const EffectDocument &effects, std::span<const RhythmTime> begins) const;
    // Scheduled ticks include an active end position only when it lies on the begin-anchored grid.
    [[nodiscard]] std::vector<RhythmTime> CompileSubdivisions(MusicalPosition begin, MusicalPosition end,
                                                                      std::size_t divisionsPerWholeNote) const;
    // Automatic hit-count targets use [begin, end), independently of scheduled ticks.
    [[nodiscard]] std::size_t CountSubdivisions(MusicalPosition begin, MusicalPosition end,
                                                std::size_t divisionsPerWholeNote) const;
    // The checked forms of the two above, for a span the chart has not checked (a long note being loaded or edited):
    // why its ticks cannot be computed exactly inside the clock.
    [[nodiscard]] std::variant<std::vector<RhythmTime>, EditError> TryCompileSubdivisions(
        MusicalPosition begin, MusicalPosition end, std::size_t divisionsPerWholeNote) const;
    [[nodiscard]] std::variant<std::size_t, EditError> TryCountSubdivisions(MusicalPosition begin, MusicalPosition end,
                                                                           std::size_t divisionsPerWholeNote) const;
    [[nodiscard]] std::vector<RhythmTime> CompileMeasureStarts() const;
    [[nodiscard]] const std::vector<MeasureTimeSpan> &MeasureSpans() const noexcept
    {
        return measureSpans_;
    }
    [[nodiscard]] Rational MeasureLength(std::int64_t measure) const;
    [[nodiscard]] Rational PositionToWholeNotes(MusicalPosition position) const;
    [[nodiscard]] MusicalPosition PositionAtWholeNotes(const Rational &beat) const;
    // Exact musical displacement, independent of BPM/delay. Compile the
    // resulting position through the tempo prefix index only for playback.
    [[nodiscard]] MusicalPosition AddWholeNotes(MusicalPosition, const Rational &delta) const;
    [[nodiscard]] long double WholeNotesAtTime(const RhythmTime time) const noexcept
    {
        return beats_.WholeNotesAt(time);
    }
    // What play needs of this timeline once every position has its time.
    [[nodiscard]] ChartTiming Timing() const;
    [[nodiscard]] RhythmTime TimeAtWholeNotes(long double beat) const;
    [[nodiscard]] double BaseBpm() const noexcept
    {
        return baseBpm_;
    }
    [[nodiscard]] std::pair<double, double> BpmRange() const noexcept;
    [[nodiscard]] bool IsPositionActive(MusicalPosition position) const;
    [[nodiscard]] bool IsEffectActive(const EffectCommand &command) const;
    [[nodiscard]] MeasureTimeSpan MeasureSpan(std::int64_t measure) const;
    [[nodiscard]] const EffectCommand *FindEffectAt(const EffectDocument &, EffectCommandType,
                                                    MusicalPosition) const;
    // The value of the command of `type` in effect at `position` (`defaultValue` without one), or the fault where its
    // curve has none.
    [[nodiscard]] InterpolationResult TryEffectValueAt(const EffectDocument &effects, EffectCommandType type,
                                                       MusicalPosition position, double defaultValue = 1) const;
    // The display form: where the curve has no value, `fallback`'s last good value of it, else its From value
    // (AutomationFallback), which also keeps the failure. It does not throw for one.
    [[nodiscard]] double EffectValueAt(const EffectDocument &effects, EffectCommandType type,
                                       MusicalPosition position, AutomationFallback &fallback,
                                       double defaultValue = 1) const;
    [[nodiscard]] InterpolationResult TryEffectValueAt(const EffectCommand &, MusicalPosition) const;

  private:
    struct TimePoint
    {
        Rational position{};
        long double timeBeforeMicroseconds{};
        long double timeAfterMicroseconds{};
        double bpm{120.0};
        long double gapWholePrefix{};
        Rational gapPosition{};
        // The last directive (index into directives_) that set this point; none for the Base BPM origin.
        std::optional<std::size_t> directive;
    };

    // Takes the header values only; TryCreate builds the rest.
    MusicalTimeline(const PatternDocument &pattern, RhythmDuration runtimeOffset);
    [[nodiscard]] std::optional<TimelineRejection> Build(const PatternDocument &pattern);
    [[nodiscard]] std::optional<TimelineRejection> CheckEntries(const PatternDocument &pattern) const;
    [[nodiscard]] std::optional<TimelineRejection> CheckClock() const;
    [[nodiscard]] std::optional<TimelineRejection> CheckNotes(const PatternDocument &pattern) const;
    // The checked form of MicrosecondsAt: nothing where a fraction difference would overflow.
    [[nodiscard]] std::optional<long double> TryMicroseconds(const Rational &position) const noexcept;
    // The checked form of CompileAbsolute: nothing where the time cannot be computed or lies outside the clock.
    [[nodiscard]] std::optional<RhythmTime> TryTime(const Rational &position) const noexcept;
    [[nodiscard]] TimelineRejection RejectDirective(std::size_t directive, std::string message) const;
    [[nodiscard]] std::optional<TimelineRejection> BuildMeasurePrefixSums(const PatternDocument &pattern);
    [[nodiscard]] std::optional<TimelineRejection> BuildTimePoints();
    [[nodiscard]] ChartBeats BuildBeats() const;
    std::pair<Rational, long double> RemoveElapsedInterval(const Rational &, RhythmTime target,
                                                           long double after);
    struct RemovedSpan
    {
        Rational anchor{}, firstRemovedAnchor{}, end{};
        RhythmTime target{};
        long double sourceBegin{}, removedWholePrefix{};
    };
    [[nodiscard]] const RemovedSpan *RemovedAt(const Rational &position) const;
    [[nodiscard]] bool Contains(const RemovedSpan &, const Rational &position) const;
    // Where the span ends; the line after the last measure when the span reaches the chart's end.
    [[nodiscard]] MusicalPosition RemovedEnd(const RemovedSpan &) const;
    // The checked forms of Contains and !RemovedAt: nothing where the position's time cannot be computed.
    [[nodiscard]] std::optional<bool> TryContains(const RemovedSpan &, const Rational &position) const noexcept;
    [[nodiscard]] std::optional<bool> TryIsActive(const Rational &position) const noexcept;
    // The grid-index intervals of a span's ticks that a negative delay did not remove.
    using SubdivisionRangeList = std::vector<std::pair<std::size_t, std::size_t>>;
    [[nodiscard]] std::variant<SubdivisionRangeList, EditError> TrySubdivisionRanges(MusicalPosition begin,
                                                                                    MusicalPosition end,
                                                                                    std::size_t divisions) const;
    [[nodiscard]] MeasureTimeSpan BuildMeasureSpan(std::int64_t measure) const;
    [[nodiscard]] long double MicrosecondsAt(const Rational &position) const;
    [[nodiscard]] RhythmTime CompileAbsolute(const Rational &position) const;

    RhythmDuration runtimeOffset_{};
    double baseBpm_{120.0};
    double offsetMilliseconds_{};
    std::vector<TimingDirective> directives_;
    std::vector<Rational> measureLengths_;
    std::vector<Rational> measurePrefixSums_;
    std::vector<TimePoint> timePoints_;
    // Historical anchors preserve old endpoint times. Surviving anchors own
    // forward tempo state and inverse seeking after a negative time jump.
    std::vector<TimePoint> activeTimePoints_;
    ChartBeats beats_;
    std::vector<RemovedSpan> removedSpans_;
    std::vector<MeasureTimeSpan> measureSpans_;
};
