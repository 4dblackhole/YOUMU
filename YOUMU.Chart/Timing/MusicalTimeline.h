#pragma once

#include "Automation/AutomationFallback.h"
#include "Model/Submodules/CompiledChart.h"

#include <cstddef>
#include <utility>
#include <vector>

class MusicalTimeline final
{
  public:
    struct MeasureTimeSpan
    {
        RhythmTime begin{}, end{};
        long double wholeNotes{};
        MusicalPosition sourceBegin{};
    };
    explicit MusicalTimeline(const PatternDocument &pattern, RhythmDuration runtimeOffset = {});

    [[nodiscard]] RhythmTime Compile(MusicalPosition position) const;
    [[nodiscard]] std::vector<CompiledPatternNote> CompileNotes(
        const PatternDocument &pattern) const;
    [[nodiscard]] std::vector<CompiledEffectCommand> CompileEffects(
        const EffectDocument &effects) const;
    // Scheduled ticks include an active end position only when it lies on the begin-anchored grid.
    [[nodiscard]] std::vector<RhythmTime> CompileSubdivisions(MusicalPosition begin, MusicalPosition end,
                                                                      std::size_t divisionsPerWholeNote) const;
    // Automatic hit-count targets use [begin, end), independently of scheduled ticks.
    [[nodiscard]] std::size_t CountSubdivisions(MusicalPosition begin, MusicalPosition end,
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
    [[nodiscard]] Rational WholeNotesBetween(MusicalPosition begin, MusicalPosition end) const;
    [[nodiscard]] long double WholeNotesAtTime(RhythmTime time) const noexcept;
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
    // Throws std::invalid_argument where the curve has no value (EffectValueAt of the command below).
    [[nodiscard]] double EffectValueAt(const EffectDocument &effects, EffectCommandType type,
                                       MusicalPosition position, double defaultValue = 1) const;
    // The display form: where the curve has no value, `fallback`'s last good value of it, else its From value
    // (AutomationFallback), which also keeps the failure. It does not throw for one.
    [[nodiscard]] double EffectValueAt(const EffectDocument &effects, EffectCommandType type,
                                       MusicalPosition position, AutomationFallback &fallback,
                                       double defaultValue = 1) const;
    // Throws std::invalid_argument with InterpolationFaultMessage, as a compiled note speed does in an edit;
    // TryEffectValueAt is the same evaluation as a value.
    [[nodiscard]] double EffectValueAt(const EffectCommand &, MusicalPosition) const;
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
    };

    void BuildMeasurePrefixSums(const PatternDocument &pattern);
    void BuildTimePoints();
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
    [[nodiscard]] std::vector<std::pair<std::size_t, std::size_t>> SubdivisionRanges(MusicalPosition begin,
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
    std::vector<RemovedSpan> removedSpans_;
    std::vector<MeasureTimeSpan> measureSpans_;
};
