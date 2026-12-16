#include "Timing/MusicalTimeline.h"
#include "Automation/InterpolationExpression.h"
#include "Contract/ContractFailure.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>

namespace
{
    constexpr long double MicrosecondsPerWholeNoteAtBpmOne = 240'000'000.0L;
    constexpr std::string_view OutsideClock = "Compiled chart time exceeds the microsecond clock range.";
    constexpr std::string_view TooFine = "This N/D is too fine to compute exactly with the chart's other fractions.";
    constexpr std::string_view LengthsTooFine = "The measure lengths are too fine or too long to compute exactly.";
    constexpr std::string_view TicksUncomputable =
        "The ticks of this span cannot be computed exactly within the clock.";

    [[nodiscard]] bool IsClockTime(long double microseconds)
    {
        using Time = RhythmTime;
        const bool aboveLowest = microseconds > static_cast<long double>(std::numeric_limits<Time::rep>::lowest());
        return std::isfinite(microseconds) && aboveLowest &&
               microseconds < static_cast<long double>(std::numeric_limits<Time::rep>::max());
    }

    RhythmTime CheckedTime(long double microseconds)
    {
        using Time = RhythmTime;
        if (!IsClockTime(microseconds))
            // style-allow(throw): editor input reaches it until its callers use the Try form.
            throw std::overflow_error(std::string(OutsideClock));
        return Time{static_cast<Time::rep>(std::llround(microseconds))};
    }

    [[nodiscard]] bool IsMeasureInRange(std::int64_t measure)
    {
        return measure >= 0 && measure < MaximumMeasureCount;
    }
} // namespace

std::variant<MusicalTimeline, TimelineRejection> MusicalTimeline::TryCreate(const PatternDocument &pattern,
                                                                            RhythmDuration runtimeOffset)
{
    MusicalTimeline timeline(pattern, runtimeOffset);
    if (auto rejection = timeline.Build(pattern))
        return std::move(*rejection);
    return timeline;
}

MusicalTimeline::MusicalTimeline(const PatternDocument &pattern, RhythmDuration runtimeOffset)
    : runtimeOffset_(runtimeOffset), baseBpm_(pattern.baseBpm),
      offsetMilliseconds_(pattern.patternOffsetMilliseconds)
{
}

// Each step relies on the rules the steps before it checked: prefix sums need entries in range, time points need the
// prefix sums, and the clock and note checks need the time points. Every 64-bit fraction sum the build and the
// compiled entries need is computed as a value first, so the throwing arithmetic after it never overflows.
std::optional<TimelineRejection> MusicalTimeline::Build(const PatternDocument &pattern)
{
    if (!std::isfinite(baseBpm_) || baseBpm_ <= 0.0)
        return TimelineRejection{{"Base BPM must be finite and greater than zero."}, std::nullopt};
    if (!std::isfinite(offsetMilliseconds_))
        return TimelineRejection{{"Pattern offset must be finite."}, std::nullopt};
    if (auto rejection = CheckEntries(pattern))
        return rejection;
    directives_ = pattern.timing;
    if (auto rejection = BuildMeasurePrefixSums(pattern))
        return rejection;
    std::ranges::stable_sort(directives_, [](const TimingDirective &left, const TimingDirective &right)
                             {
                                 return left.position < right.position;
                             });
    if (auto rejection = BuildTimePoints())
        return rejection;
    if (auto rejection = CheckClock())
        return rejection;
    if (auto rejection = CheckNotes(pattern))
        return rejection;
    measureSpans_.reserve(measureLengths_.size());
    for (std::size_t i = 0; i < measureLengths_.size(); ++i)
    {
        measureSpans_.push_back(BuildMeasureSpan(static_cast<std::int64_t>(i)));
    }
    return std::nullopt;
}

// The rules each entry keeps on its own. A delay's place inside its measure needs the measure lengths, so
// BuildTimePoints checks it.
std::optional<TimelineRejection> MusicalTimeline::CheckEntries(const PatternDocument &pattern) const
{
    for (const TimingDirective &directive : pattern.timing)
    {
        if (!IsMeasureInRange(directive.position.measure))
            return TimelineRejection{{"A timing directive must use a measure in 0..99,999."}, directive.source};
        const bool length = directive.type == TimingDirectiveType::MeasureLength;
        if (length && directive.ratio <= Rational{0, 1})
            return TimelineRejection{{"A measure length must be greater than zero."}, directive.source};
        const bool usableValue = std::isfinite(directive.value);
        if (directive.type == TimingDirectiveType::Bpm && !(usableValue && directive.value > 0))
            return TimelineRejection{{"A BPM directive must be finite and greater than zero."}, directive.source};
        if (directive.type == TimingDirectiveType::DelayMilliseconds && !usableValue)
            return TimelineRejection{{"A delay must be finite and inside its measure's closed end."}, directive.source};
    }
    for (const PatternNote &note : pattern.notes)
    {
        if (!IsMeasureInRange(note.position.measure))
            return TimelineRejection{{"A note must use a measure in 0..99,999."}, note.source};
    }
    return std::nullopt;
}

std::optional<Rational> MusicalTimeline::TryWholeNotes(const MusicalPosition position) const noexcept
{
    if (position.measure < 0 || position.measure > MaximumMeasureCount)
        return std::nullopt;
    const auto measure = static_cast<std::size_t>(position.measure);
    if (measure < measureLengths_.size())
        return measurePrefixSums_[measure].TryAdd(position.fraction);
    // A measure after the last entry repeats the last length.
    const auto additional = static_cast<Rational::Representation>(measure - measureLengths_.size());
    const auto extra = measureLengths_.back().TryMultiply(additional);
    const auto start = extra ? measurePrefixSums_.back().TryAdd(*extra) : std::nullopt;
    return start ? start->TryAdd(position.fraction) : std::nullopt;
}

std::optional<long double> MusicalTimeline::TryMicroseconds(const Rational &position) const noexcept
{
    const auto next = std::ranges::upper_bound(timePoints_, position, {}, &TimePoint::position);
    const TimePoint &point = next == timePoints_.begin() ? timePoints_.front() : *std::prev(next);
    const auto elapsed = position.TrySubtract(point.position);
    if (!elapsed)
        return std::nullopt;
    return point.timeAfterMicroseconds +
           elapsed->Value() * MicrosecondsPerWholeNoteAtBpmOne / static_cast<long double>(point.bpm);
}

std::optional<EditError> MusicalTimeline::CheckPosition(const MusicalPosition position) const
{
    const auto wholeNotes = TryWholeNotes(position);
    const auto microseconds = wholeNotes ? TryMicroseconds(*wholeNotes) : std::nullopt;
    if (!microseconds)
        return EditError{std::string(TooFine)};
    if (!IsClockTime(*microseconds))
        return EditError{std::string(OutsideClock)};
    return std::nullopt;
}

// Each note compiles on its own (CompileNotes), so each is checked as an outside position would be.
std::optional<TimelineRejection> MusicalTimeline::CheckNotes(const PatternDocument &pattern) const
{
    for (const PatternNote &note : pattern.notes)
        if (auto error = CheckPosition(note.position))
            return TimelineRejection{std::move(*error), note.source};
    return std::nullopt;
}

TimelineRejection MusicalTimeline::RejectDirective(const std::size_t directive, std::string message) const
{
    return TimelineRejection{EditError{std::move(message)}, directives_[directive].source};
}

// Every compiled time lies on one time point's segment: from its position to the next point's, the last one up to the
// end of the last measure. A segment is linear, so its two ends bound it. The measure starts compile too (the measure
// spans), each against the point before it.
std::optional<TimelineRejection> MusicalTimeline::CheckClock() const
{
    const auto reject = [this](const TimePoint &point, std::string_view message) {
        return point.directive ? RejectDirective(*point.directive, std::string(message))
                               : TimelineRejection{{std::string(message)}, std::nullopt};
    };
    for (std::size_t i = 0; i < timePoints_.size(); ++i)
    {
        const TimePoint &point = timePoints_[i];
        const bool lastPoint = i + 1 == timePoints_.size();
        const Rational &segmentEnd = lastPoint ? measurePrefixSums_.back() : timePoints_[i + 1].position;
        const auto length = segmentEnd.TrySubtract(point.position);
        if (!length)
            return reject(point, TooFine);
        const long double last =
            point.timeAfterMicroseconds + length->Value() * MicrosecondsPerWholeNoteAtBpmOne / point.bpm;
        if (!IsClockTime(point.timeAfterMicroseconds) || !IsClockTime(last))
            return reject(point, OutsideClock);
    }
    for (const Rational &start : measurePrefixSums_)
    {
        if (TryMicroseconds(start))
            continue;
        const auto next = std::ranges::upper_bound(timePoints_, start, {}, &TimePoint::position);
        return reject(next == timePoints_.begin() ? timePoints_.front() : *std::prev(next), TooFine);
    }
    return std::nullopt;
}

std::pair<double, double> MusicalTimeline::BpmRange() const noexcept
{
    double minimum = activeTimePoints_.back().bpm, maximum = minimum;
    for (std::size_t i = 0; i + 1 < activeTimePoints_.size(); ++i)
    {
        const auto &point = activeTimePoints_[i];
        if (activeTimePoints_[i + 1].timeBeforeMicroseconds <= point.timeAfterMicroseconds) continue;
        minimum = std::min(minimum, point.bpm);
        maximum = std::max(maximum, point.bpm);
    }
    return {minimum, maximum};
}

RhythmTime MusicalTimeline::Compile(const MusicalPosition position) const
{
    return CompileAbsolute(PositionToWholeNotes(position));
}

std::vector<CompiledPatternNote> MusicalTimeline::CompileNotes(const PatternDocument &pattern) const
{
    std::vector<CompiledPatternNote> result;
    result.reserve(pattern.notes.size());
    for (const PatternNote &note : pattern.notes)
    {
        result.push_back({note, Compile(note.position), 1, IsPositionActive(note.position)});
    }
    std::ranges::stable_sort(result,
                             [](const CompiledPatternNote &left, const CompiledPatternNote &right)
                             {
                                 if (left.timing != right.timing)
                                 {
                                     return left.timing < right.timing;
                                 }
                                 return left.note.sourceOrder < right.note.sourceOrder;
                             });
    return result;
}

std::vector<CompiledEffectCommand> MusicalTimeline::CompileEffects(const EffectDocument &effects) const
{
    std::vector<CompiledEffectCommand> result;
    result.reserve(effects.commands.size());
    for (const EffectCommand &command : effects.commands)
    {
        if (!IsMeasureInRange(command.position.measure) ||
            (command.endPosition && !IsMeasureInRange(command.endPosition->measure)))
            FailContract("An effect must use a measure in 0..99,999.");
        if (!IsEffectActive(command))
            continue;
        result.push_back(CompiledEffectCommand{
            command, Compile(command.position),
            command.endPosition ? CheckedTime(static_cast<long double>(Compile(*command.endPosition).count()) -
                                              Compile(command.position).count())
                                : RhythmDuration{static_cast<RhythmDuration::rep>(
                                      std::llround(command.durationMilliseconds * 1000.0))}});
    }
    std::ranges::stable_sort(result,
                             [](const CompiledEffectCommand &left, const CompiledEffectCommand &right)
                             {
                                 return std::pair{left.timing, left.command.position} <
                                        std::pair{right.timing, right.command.position};
                             });
    return result;
}

std::variant<MusicalTimeline::SubdivisionRangeList, EditError> MusicalTimeline::TrySubdivisionRanges(
    MusicalPosition begin, MusicalPosition end, std::size_t divisions) const
{
    const EditError refused{std::string(TicksUncomputable)};
    if (divisions == 0)
        return SubdivisionRangeList{};
    if (divisions > static_cast<std::size_t>(std::numeric_limits<Rational::Representation>::max()))
        FailContract("The musical subdivision denominator is too large.");
    const auto first = TryWholeNotes(begin), last = TryWholeNotes(end);
    if (!first || !last)
        return refused;
    if (*last <= *first)
        return SubdivisionRangeList{};
    const auto denominator = static_cast<Rational::Representation>(divisions);
    // The grid steps from `first` to `position`, rounded up; none where they cannot be counted exactly.
    const auto ceilCount = [&](const Rational &position) -> std::optional<std::size_t>
    {
        if (position <= *first)
            return std::size_t{0};
        const auto elapsed = position.TrySubtract(*first);
        const auto scaled = elapsed ? elapsed->TryMultiply(denominator) : std::nullopt;
        if (!scaled)
            return std::nullopt;
        const auto rounding = scaled->Numerator() % scaled->Denominator() != 0 ? 1 : 0;
        const auto count = scaled->Numerator() / scaled->Denominator() + rounding;
        if (static_cast<std::uint64_t>(count) > std::numeric_limits<std::size_t>::max())
            FailContract("The musical subdivision count is too large.");
        return static_cast<std::size_t>(count);
    };
    const auto count = ceilCount(*last);
    if (!count)
        return refused;
    SubdivisionRangeList result;
    std::size_t cursor = 0;
    // Find removed grid-index intervals without allocating or iterating their ticks.
    auto span = std::ranges::upper_bound(removedSpans_, *first, {}, &RemovedSpan::end);
    for (; span != removedSpans_.end() && span->anchor < *last && cursor < *count; ++span)
    {
        const auto spanEnd = ceilCount(span->end);
        if (!spanEnd)
            return refused;
        const auto removedEnd = std::min(*count, *spanEnd);
        auto low = cursor, high = removedEnd;
        while (low < high)
        {
            const auto middle = low + (high - low) / 2;
            const auto tick = first->TryAdd(Rational{static_cast<Rational::Representation>(middle), denominator});
            const auto removed = tick ? TryContains(*span, *tick) : std::nullopt;
            if (!removed)
                return refused;
            if (*removed)
                high = middle;
            else
                low = middle + 1;
        }
        if (cursor < low)
            result.emplace_back(cursor, low);
        cursor = removedEnd;
    }
    if (cursor < *count)
        result.emplace_back(cursor, *count);
    return result;
}

std::variant<std::vector<RhythmTime>, EditError> MusicalTimeline::TryCompileSubdivisions(MusicalPosition begin,
                                                                                         MusicalPosition end,
                                                                                         std::size_t divisions) const
{
    const EditError refused{std::string(TicksUncomputable)};
    auto found = TrySubdivisionRanges(begin, end, divisions);
    if (auto *error = std::get_if<EditError>(&found))
        return std::move(*error);
    const auto &ranges = std::get<SubdivisionRangeList>(found);
    std::size_t count = 0;
    for (const auto &[first, last] : ranges)
        count += last - first;
    const auto origin = TryWholeNotes(begin), target = TryWholeNotes(end);
    const auto length = origin && target ? target->TrySubtract(*origin) : std::nullopt;
    if (!length)
        return refused;
    // Decide alignment before conversion to microseconds: rounding must not create a tail tick.
    const auto steps = static_cast<Rational::Representation>(divisions);
    bool includeTail = false;
    if (divisions != 0 && *length >= Rational{})
    {
        const auto scaled = length->TryMultiply(steps);
        if (!scaled)
            return refused;
        const auto tailActive = scaled->Denominator() == 1 ? TryIsActive(*target) : std::optional<bool>{false};
        if (!tailActive)
            return refused;
        includeTail = *tailActive;
    }
    std::vector<RhythmTime> result;
    result.reserve(count + (includeTail ? 1 : 0));
    for (const auto &[first, last] : ranges)
        for (std::size_t i = first; i < last; ++i)
        {
            const auto tick = origin->TryAdd(Rational{static_cast<Rational::Representation>(i), steps});
            const auto time = tick ? TryTime(*tick) : std::nullopt;
            if (!time)
                return refused;
            result.push_back(*time);
        }
    if (!includeTail)
        return result;
    const auto tailTime = TryTime(*target);
    if (!tailTime)
        return refused;
    result.push_back(*tailTime);
    return result;
}

std::vector<RhythmTime> MusicalTimeline::CompileSubdivisions(MusicalPosition begin, MusicalPosition end,
                                                             std::size_t divisions) const
{
    auto ticks = TryCompileSubdivisions(begin, end, divisions);
    if (const auto *refused = std::get_if<EditError>(&ticks))
        // style-allow(throw): editor input reaches it until its callers use the Try form.
        throw std::invalid_argument(refused->message);
    return std::move(std::get<std::vector<RhythmTime>>(ticks));
}

std::variant<std::size_t, EditError> MusicalTimeline::TryCountSubdivisions(MusicalPosition begin, MusicalPosition end,
                                                                          std::size_t divisions) const
{
    auto found = TrySubdivisionRanges(begin, end, divisions);
    if (auto *error = std::get_if<EditError>(&found))
        return std::move(*error);
    std::size_t count = 0;
    for (const auto &[first, last] : std::get<SubdivisionRangeList>(found))
        count += last - first;
    return count;
}

std::size_t MusicalTimeline::CountSubdivisions(MusicalPosition begin, MusicalPosition end,
                                               std::size_t divisions) const
{
    auto count = TryCountSubdivisions(begin, end, divisions);
    if (const auto *refused = std::get_if<EditError>(&count))
        // style-allow(throw): editor input reaches it until its callers use the Try form.
        throw std::invalid_argument(refused->message);
    return std::get<std::size_t>(count);
}

std::vector<RhythmTime> MusicalTimeline::CompileMeasureStarts() const
{
    std::vector<RhythmTime> result;
    result.reserve(measureSpans_.size());
    for (const auto &span : measureSpans_)
    {
        if (span.end > span.begin)
            result.push_back(span.begin);
    }
    return result;
}

bool MusicalTimeline::Contains(const RemovedSpan &span, const Rational &position) const
{
    if (position < span.anchor || position >= span.end)
        return false;
    return position >= span.firstRemovedAnchor || CompileAbsolute(position) >= span.target;
}

std::optional<bool> MusicalTimeline::TryContains(const RemovedSpan &span, const Rational &position) const noexcept
{
    if (position < span.anchor || position >= span.end)
        return false;
    if (position >= span.firstRemovedAnchor)
        return true;
    const auto time = TryTime(position);
    if (!time)
        return std::nullopt;
    return *time >= span.target;
}

std::optional<bool> MusicalTimeline::TryIsActive(const Rational &position) const noexcept
{
    const auto next = std::ranges::upper_bound(removedSpans_, position, {}, &RemovedSpan::end);
    if (next == removedSpans_.end())
        return true;
    const auto removed = TryContains(*next, position);
    if (!removed)
        return std::nullopt;
    return !*removed;
}

const MusicalTimeline::RemovedSpan *MusicalTimeline::RemovedAt(const Rational &position) const
{
    const auto next = std::ranges::upper_bound(removedSpans_, position, {}, &RemovedSpan::end);
    return next != removedSpans_.end() && Contains(*next, position) ? &*next : nullptr;
}

bool MusicalTimeline::IsPositionActive(MusicalPosition position) const
{
    return !RemovedAt(PositionToWholeNotes(position));
}

bool MusicalTimeline::IsEffectActive(const EffectCommand &command) const
{
    // Areas keep historical endpoint times exactly like long notes. Only
    // point commands disappear when their authored position is overwritten.
    return command.endPosition ? Compile(*command.endPosition) >= Compile(command.position)
                               : IsPositionActive(command.position);
}

MusicalTimeline::MeasureTimeSpan MusicalTimeline::BuildMeasureSpan(std::int64_t measure) const
{
    const auto first = PositionToWholeNotes({measure, {}});
    const auto last = first + MeasureLength(measure);
    const auto *cutBegin = RemovedAt(first), *cutEnd = RemovedAt(last);
    const auto removedLengthBefore = [&](const Rational &p)
    {
        const auto next = std::ranges::upper_bound(removedSpans_, p, {}, &RemovedSpan::end);
        long double length = next == removedSpans_.begin() ? 0 : std::prev(next)->removedWholePrefix;
        if (next != removedSpans_.end())
            length += std::max(0.0L, p.Value() - next->sourceBegin);
        return length;
    };
    const auto gapLengthBefore = [&](const Rational &p)
    {
        // The closed measure end owns a gap exactly on its boundary.
        const auto next = std::ranges::upper_bound(activeTimePoints_, p, {}, &TimePoint::gapPosition);
        return next == activeTimePoints_.begin() ? 0.0L : std::prev(next)->gapWholePrefix;
    };
    return {cutBegin ? cutBegin->target : CompileAbsolute(first), cutEnd ? cutEnd->target : CompileAbsolute(last),
            std::max(0.0L, MeasureLength(measure).Value() - removedLengthBefore(last) + removedLengthBefore(first) +
                               gapLengthBefore(last) - gapLengthBefore(first)),
            cutBegin ? PositionAtWholeNotes(cutBegin->end) : MusicalPosition{measure, {}}};
}

std::variant<MusicalTimeline::MeasureTimeSpan, EditError> MusicalTimeline::TryMeasureSpan(std::int64_t measure) const
{
    if (measure < 0 || measure > MaximumMeasureCount)
        return EditError{"A measure exceeds the supported range."};
    if (static_cast<std::uint64_t>(measure) < measureSpans_.size())
        return measureSpans_[static_cast<std::size_t>(measure)];
    // A measure after the chart repeats the last length; at a slow tempo its lines may lie past the clock.
    const auto first = TryWholeNotes({measure, {}});
    const auto last = first ? first->TryAdd(MeasureLength(measure)) : std::nullopt;
    for (const auto &line : {first, last})
    {
        const auto microseconds = line ? TryMicroseconds(*line) : std::nullopt;
        if (!microseconds)
            return EditError{std::string(LengthsTooFine)};
        if (!IsClockTime(*microseconds))
            return EditError{std::string(OutsideClock)};
    }
    return BuildMeasureSpan(measure);
}

MusicalTimeline::MeasureTimeSpan MusicalTimeline::MeasureSpan(std::int64_t measure) const
{
    auto span = TryMeasureSpan(measure);
    if (const auto *refused = std::get_if<EditError>(&span))
        // style-allow(throw): editor input reaches it until its callers use the Try form.
        throw std::invalid_argument(refused->message);
    return std::get<MeasureTimeSpan>(span);
}

Rational MusicalTimeline::MeasureLength(const std::int64_t measure) const
{
    if (measure < 0) // Callers count measures from 0.
        FailContract("A measure cannot be negative.");
    return static_cast<std::uint64_t>(measure) < measureLengths_.size()
               ? measureLengths_[static_cast<std::size_t>(measure)]
               : measureLengths_.back();
}

// CheckEntries has kept every measure in range and every length positive. A sum that overflows names the length
// directive in force there.
std::optional<TimelineRejection> MusicalTimeline::BuildMeasurePrefixSums(const PatternDocument &pattern)
{
    std::int64_t maximumMeasure = 0;
    // The last length directive of each measure wins.
    std::map<std::int64_t, std::size_t> measureChanges;
    for (std::size_t i = 0; i < directives_.size(); ++i)
    {
        const TimingDirective &directive = directives_[i];
        maximumMeasure = std::max(maximumMeasure, directive.position.measure);
        if (directive.type == TimingDirectiveType::MeasureLength)
            measureChanges[directive.position.measure] = i;
    }
    for (const PatternNote &note : pattern.notes)
        maximumMeasure = std::max(maximumMeasure, note.position.measure);

    measureLengths_.reserve(static_cast<std::size_t>(maximumMeasure + 1));
    measurePrefixSums_.reserve(static_cast<std::size_t>(maximumMeasure + 2));
    measurePrefixSums_.push_back(Rational{0, 1});

    Rational currentLength{1, 1};
    std::optional<std::size_t> currentDirective;
    for (std::int64_t measure = 0; measure <= maximumMeasure; ++measure)
    {
        if (const auto change = measureChanges.find(measure); change != measureChanges.end())
        {
            currentDirective = change->second;
            currentLength = directives_[change->second].ratio;
        }
        const auto next = measurePrefixSums_.back().TryAdd(currentLength);
        if (!next)
        {
            // Whole measures of the default length never overflow, so a length directive is in force.
            return RejectDirective(currentDirective.value_or(0), std::string(LengthsTooFine));
        }
        measureLengths_.push_back(currentLength);
        measurePrefixSums_.push_back(*next);
    }
    return std::nullopt;
}

// CheckEntries has kept every BPM positive and finite and every delay finite; a delay must also lie inside its
// measure's closed end, and every time point inside the clock.
std::optional<TimelineRejection> MusicalTimeline::BuildTimePoints()
{
    struct Change
    {
        std::optional<double> bpm;
        long double delayMicroseconds{};
        std::size_t directive{};
    };
    std::map<Rational, Change> changes;
    for (std::size_t i = 0; i < directives_.size(); ++i)
    {
        const TimingDirective &directive = directives_[i];
        if (directive.type == TimingDirectiveType::MeasureLength)
            continue;
        const auto position = TryWholeNotes(directive.position);
        if (!position)
            return RejectDirective(i, std::string(TooFine));
        auto &change = changes[*position];
        change.directive = i;
        if (directive.type == TimingDirectiveType::Bpm)
        {
            change.bpm = directive.value;
            continue;
        }
        const bool afterStart = directive.position.fraction >= Rational{};
        if (!afterStart || directive.position.fraction > MeasureLength(directive.position.measure))
            return RejectDirective(i, "A delay must be finite and inside its measure's closed end.");
        change.delayMicroseconds += static_cast<long double>(directive.value) * 1'000;
    }
    const long double offset = static_cast<long double>(offsetMilliseconds_) * 1'000 + runtimeOffset_.count();
    if (!IsClockTime(offset))
        return TimelineRejection{{std::string(OutsideClock)}, std::nullopt};
    timePoints_.push_back({{}, offset, offset, baseBpm_});
    activeTimePoints_ = timePoints_;
    timePoints_.reserve(changes.size() + 1);
    activeTimePoints_.reserve(changes.size() + 1);
    for (const auto &[position, change] : changes)
    {
        const auto &previous = activeTimePoints_.back();
        const auto elapsed = position.TrySubtract(previous.position);
        if (!elapsed)
            return RejectDirective(change.directive, std::string(TooFine));
        const long double before =
            previous.timeAfterMicroseconds + elapsed->Value() * MicrosecondsPerWholeNoteAtBpmOne / previous.bpm;
        const long double after = before + change.delayMicroseconds;
        if (!IsClockTime(after))
            return RejectDirective(change.directive, std::string(OutsideClock));
        const auto target = CheckedTime(after);
        long double retainedGap =
            std::max(0.0L, change.delayMicroseconds) * previous.bpm / MicrosecondsPerWholeNoteAtBpmOne;
        auto gapPosition = position;
        if (change.delayMicroseconds < 0)
            std::tie(gapPosition, retainedGap) = RemoveElapsedInterval(position, target, after);
        const auto &anchor = activeTimePoints_.back();
        const TimePoint point{
            position,   before, after, change.bpm.value_or(anchor.bpm), anchor.gapWholePrefix + retainedGap,
            gapPosition, change.directive};
        timePoints_.push_back(point);
        activeTimePoints_.push_back(point);
    }
    return std::nullopt;
}

std::pair<Rational, long double> MusicalTimeline::RemoveElapsedInterval(const Rational &position,
                                                                        RhythmTime target,
                                                                        long double after)
{
    Rational firstRemoved = position;
    // Restore the tempo before all overwritten BPM/delay anchors. The
    // synthetic Base BPM origin also supports a jump before chart zero.
    while (activeTimePoints_.size() > 1 && CheckedTime(activeTimePoints_.back().timeAfterMicroseconds) >= target)
    {
        firstRemoved = activeTimePoints_.back().position;
        activeTimePoints_.pop_back();
    }
    const auto &anchor = activeTimePoints_.back();
    while (!removedSpans_.empty() && removedSpans_.back().end > anchor.position)
    {
        removedSpans_.pop_back();
    }
    const long double elapsedBeats =
        (after - anchor.timeAfterMicroseconds) * anchor.bpm / MicrosecondsPerWholeNoteAtBpmOne;
    const long double sourceBegin = std::clamp(anchor.position.Value() + elapsedBeats, 0.0L, firstRemoved.Value());
    const long double prefix = removedSpans_.empty() ? 0 : removedSpans_.back().removedWholePrefix;
    removedSpans_.push_back(
        {anchor.position, firstRemoved, position, target, sourceBegin, prefix + position.Value() - sourceBegin});
    // A cut inside a former positive gap retains its elapsed remainder
    // without retaining the overwritten delay/BPM command itself.
    return {firstRemoved, std::max(0.0L, elapsedBeats - (sourceBegin - anchor.position.Value()))};
}

Rational MusicalTimeline::PositionToWholeNotes(const MusicalPosition position) const
{
    // The end sentinel is needed for measure-boundary queries, but not file entries.
    if (position.measure < 0 || position.measure > MaximumMeasureCount)
        // style-allow(throw): editor input reaches it until its callers use the Try form.
        throw std::invalid_argument("A musical position exceeds the supported measure range.");
    const auto wholeNotes = TryWholeNotes(position);
    if (!wholeNotes)
        // style-allow(throw): editor input reaches it until its callers use the Try form.
        throw std::overflow_error(std::string(TooFine));
    return *wholeNotes;
}

std::variant<MusicalPosition, EditError> MusicalTimeline::TryPositionAtWholeNotes(const Rational &beat) const
{
    if (beat < Rational{})
        return EditError{"Beat cannot be negative."};
    const EditError tooFine{std::string(TooFine)};
    // The position in `measure` that starts at `start` (none when the start could not be computed).
    const auto in = [&](const std::int64_t measure,
                        const std::optional<Rational> &start) -> std::variant<MusicalPosition, EditError>
    {
        const auto fraction = start ? beat.TrySubtract(*start) : std::nullopt;
        if (!fraction)
            return tooFine;
        return MusicalPosition{measure, *fraction};
    };
    const auto next = std::ranges::upper_bound(measurePrefixSums_, beat);
    if (next != measurePrefixSums_.end())
    {
        const auto measure = std::distance(measurePrefixSums_.begin(), next) - 1;
        return in(measure, measurePrefixSums_[static_cast<std::size_t>(measure)]);
    }
    // Extrapolated measures use the last known signature. Binary search
    // keeps seeking sparse/long charts exact without a per-measure loop.
    const EditError beyond{"Beat is beyond 100,000 measures."};
    std::int64_t low = static_cast<std::int64_t>(measureLengths_.size());
    if (low >= MaximumMeasureCount)
        return beyond;
    std::int64_t high = low + 1;
    auto highStart = TryWholeNotes({high, {}});
    while (highStart && *highStart <= beat)
    {
        if (high == MaximumMeasureCount)
            return beyond;
        low = high;
        high = std::min(high * 2, MaximumMeasureCount);
        highStart = TryWholeNotes({high, {}});
    }
    if (!highStart)
        return tooFine;
    while (low + 1 < high)
    {
        const auto middle = low + (high - low) / 2;
        // A smaller sum may still overflow where a larger one did not (their denominators differ).
        const auto middleStart = TryWholeNotes({middle, {}});
        if (!middleStart)
            return tooFine;
        if (*middleStart <= beat)
            low = middle;
        else
            high = middle;
    }
    return in(low, TryWholeNotes({low, {}}));
}

MusicalPosition MusicalTimeline::PositionAtWholeNotes(const Rational &beat) const
{
    auto position = TryPositionAtWholeNotes(beat);
    if (const auto *refused = std::get_if<EditError>(&position))
        // style-allow(throw): editor input reaches it until its callers use the Try form.
        throw std::invalid_argument(refused->message);
    return std::get<MusicalPosition>(position);
}

std::variant<MusicalPosition, EditError> MusicalTimeline::TryAddWholeNotes(MusicalPosition position,
                                                                          const Rational &delta) const
{
    if (position.measure < 0 || position.measure > MaximumMeasureCount)
        return EditError{"A musical position exceeds the supported measure range."};
    const auto start = TryWholeNotes(position);
    const auto sum = start ? start->TryAdd(delta) : std::nullopt;
    if (!sum)
        return EditError{std::string(TooFine)};
    auto result = TryPositionAtWholeNotes(*sum);
    const auto *moved = std::get_if<MusicalPosition>(&result);
    if (moved && moved->measure >= MaximumMeasureCount)
        return EditError{"Musical displacement is beyond 100,000 measures."};
    return result;
}

MusicalPosition MusicalTimeline::AddWholeNotes(MusicalPosition position, const Rational &delta) const
{
    auto result = TryAddWholeNotes(position, delta);
    if (const auto *refused = std::get_if<EditError>(&result))
        // style-allow(throw): editor input reaches it until its callers use the Try form.
        throw std::invalid_argument(refused->message);
    return std::get<MusicalPosition>(result);
}

Rational MusicalTimeline::WholeNotesBetween(MusicalPosition begin, MusicalPosition end) const
{
    return PositionToWholeNotes(end) - PositionToWholeNotes(begin);
}

long double MusicalTimeline::WholeNotesAtTime(const RhythmTime time) const noexcept
{
    const long double microseconds = static_cast<long double>(time.count());
    const auto secondsToBeats = [](const long double delta, const double bpm)
    { return delta * static_cast<long double>(bpm) / 240'000'000.0L; };
    auto firstPoint = activeTimePoints_.begin();
    if (activeTimePoints_.size() > 1 &&
        activeTimePoints_[1].timeAfterMicroseconds < firstPoint->timeAfterMicroseconds)
        ++firstPoint;
    const auto next = std::upper_bound(firstPoint, activeTimePoints_.end(), microseconds,
                                       [](long double value, const TimePoint &point)
                                       { return value < point.timeAfterMicroseconds; });
    if (next == firstPoint)
        return secondsToBeats(microseconds - timePoints_.front().timeBeforeMicroseconds, baseBpm_);
    const TimePoint &current = *std::prev(next);
    if (next != activeTimePoints_.end() && microseconds >= next->timeBeforeMicroseconds)
        return next->position.Value();
    return current.position.Value() + secondsToBeats(microseconds - current.timeAfterMicroseconds, current.bpm);
}

RhythmTime MusicalTimeline::TimeAtWholeNotes(const long double beat) const
{
    if (!std::isfinite(beat)) // Callers pass the beats of positions they hold.
        FailContract("Scroll beat must be finite.");
    const TimePoint &first = timePoints_.front();
    const TimePoint *point = &first;
    if (beat > first.position.Value())
    {
        const auto next = std::ranges::upper_bound(timePoints_, beat, {},
                                                   [](const TimePoint &value) { return value.position.Value(); });
        point = &*std::prev(next);
    }
    const long double origin =
        beat < first.position.Value() ? first.timeBeforeMicroseconds : point->timeAfterMicroseconds;
    return CheckedTime(origin + (beat - point->position.Value()) * MicrosecondsPerWholeNoteAtBpmOne /
                                    static_cast<long double>(point->bpm));
}

const EffectCommand *MusicalTimeline::FindEffectAt(const EffectDocument &effects, EffectCommandType type,
                                                   MusicalPosition position) const
{
    const auto time = Compile(position);
    const EffectCommand *selected = nullptr;
    RhythmTime selectedTime{};
    for (const auto &c : effects.commands)
        if (c.Type() == type && IsEffectActive(c))
        {
            const auto begin = Compile(c.position);
            if (begin > time)
                continue;
            const bool startsLater = !selected || begin > selectedTime;
            if (startsLater || (begin == selectedTime && selected->position <= c.position))
            {
                selected = &c;
                selectedTime = begin;
            }
        }
    return selected;
}

InterpolationResult MusicalTimeline::TryEffectValueAt(const EffectDocument &effects, EffectCommandType type,
                                                      MusicalPosition position, double defaultValue) const
{
    const auto *selected = FindEffectAt(effects, type, position);
    return selected ? TryEffectValueAt(*selected, position) : InterpolationResult{defaultValue};
}

double MusicalTimeline::EffectValueAt(const EffectDocument &effects, EffectCommandType type,
                                      MusicalPosition position, AutomationFallback &fallback,
                                      double defaultValue) const
{
    const auto *selected = FindEffectAt(effects, type, position);
    return selected ? fallback.Resolve(*selected, TryEffectValueAt(*selected, position)) : defaultValue;
}

InterpolationResult MusicalTimeline::TryEffectValueAt(const EffectCommand &c, MusicalPosition position) const
{
    const auto duration =
        c.endPosition
            ? CheckedTime(static_cast<long double>(Compile(*c.endPosition).count()) - Compile(c.position).count())
            : RhythmDuration{
                  static_cast<RhythmDuration::rep>(std::llround(c.durationMilliseconds * 1000))};
    if (duration <= RhythmDuration::zero())
        return c.endValue;
    return TryEvaluateInterpolation(
        c, static_cast<double>(static_cast<long double>(Compile(position).count()) - Compile(c.position).count()) /
               static_cast<double>(duration.count()));
}

long double MusicalTimeline::MicrosecondsAt(const Rational &position) const
{
    const auto next = std::ranges::upper_bound(timePoints_, position, {}, &TimePoint::position);
    const TimePoint &point = next == timePoints_.begin() ? timePoints_.front() : *std::prev(next);
    return point.timeAfterMicroseconds + (position - point.position).Value() * MicrosecondsPerWholeNoteAtBpmOne /
                                             static_cast<long double>(point.bpm);
}

RhythmTime MusicalTimeline::CompileAbsolute(const Rational &position) const
{
    return CheckedTime(MicrosecondsAt(position));
}

std::optional<RhythmTime> MusicalTimeline::TryTime(const Rational &position) const noexcept
{
    const auto microseconds = TryMicroseconds(position);
    if (!microseconds || !IsClockTime(*microseconds))
        return std::nullopt;
    return RhythmTime{static_cast<RhythmTime::rep>(std::llround(*microseconds))};
}
