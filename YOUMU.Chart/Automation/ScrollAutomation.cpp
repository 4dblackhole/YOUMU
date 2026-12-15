#include "Automation/ScrollAutomation.h"
#include "Automation/InterpolationExpression.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace
{
// A piece is split while its quadratic integral differs from its halves' by more than this many microseconds,
// at most this many times, and a track holds at most this many pieces.
constexpr long double SubdivisionTolerance = .001L;
constexpr unsigned MaximumSubdivisionDepth = 20;
constexpr std::size_t MaximumPieces = 65536;

// The Whole scroll speed `c` plays at `time`, or why it has none there.
std::variant<double, EditError> WholeScrollValue(const CompiledEffectCommand &c, long double time)
{
const auto sample = TryEvaluateInterpolation(c.command, static_cast<double>(
    (time - static_cast<long double>(c.timing.count())) / static_cast<long double>(c.duration.count())));
if (const auto *fault = std::get_if<InterpolationFault>(&sample))
    return EditError{std::string(InterpolationFaultMessage(*fault))};
const double value = std::get<double>(sample);
if (!std::isfinite(value) || value <= 0)
    return EditError{"Whole scroll interpolation must remain positive and finite."};
return value;
}
} // namespace

long double ScrollAutomation::Integral(const Piece &p, long double x)
{
// Integrate the quadratic through start/mid/end velocity samples.
const long double a = 2 * (p.first - 2 * p.middle + p.last);
const long double b = 4 * p.middle - 3 * p.first - p.last;
return (p.end - p.begin) * x * (p.first + x * (b / 2 + x * a / 3));
}
std::variant<ScrollAutomation, EditError> ScrollAutomation::TryCreate(
    const std::vector<CompiledEffectCommand> &commands)
{
std::vector<CompiledEffectCommand> track;
for (const auto &c : commands)
    if (c.command.Type() == EffectCommandType::ScrollSpeed)
        track.push_back(c);
std::ranges::stable_sort(track, {}, &CompiledEffectCommand::timing);
ScrollAutomation automation;
if (!track.empty())
{
    if (auto error = automation.Compile(track))
        return std::move(*error);
}
return automation;
}
std::optional<EditError> ScrollAutomation::Compile(const std::vector<CompiledEffectCommand> &track)
{
firstTime_ = static_cast<long double>(track.front().timing.count());
cumulative_ = firstTime_;
for (std::size_t i = 0; i < track.size(); ++i)
{
    const auto &c = track[i];
    minimum_ = std::min({minimum_, c.command.beginValue, c.command.endValue});
    const long double start = static_cast<long double>(c.timing.count());
    const long double duration = static_cast<long double>(c.duration.count());
    const long double next = i + 1 < track.size()
        ? static_cast<long double>(track[i + 1].timing.count()) : start + duration;
    const long double rampEnd = std::min(start + duration, next);
    if (rampEnd > start)
    {
        if (auto error = Subdivide(c, start, rampEnd, 0))
            return error;
    }
    const long double holdBegin = std::max(start, rampEnd);
    if (next > holdBegin)
    {
        const double value = c.command.endValue;
        const Piece p{holdBegin, next, cumulative_, value, value, value};
        pieces_.push_back(p);
        cumulative_ += Integral(p, 1);
        minimum_ = std::min(minimum_, value);
    }
    lastTime_ = next;
    lastValue_ = c.command.endValue;
}
return std::nullopt;
}
std::optional<EditError> ScrollAutomation::Subdivide(const CompiledEffectCommand &c, long double begin, long double end,
                                                     unsigned depth)
{
const long double mid = (begin + end) / 2;
// The ends and middle of the piece, then the middles of its halves; the first sample without a value stops it.
const std::array<long double, 5> times{begin, mid, end, (begin + mid) / 2, (mid + end) / 2};
std::array<double, 5> values{};
for (std::size_t i = 0; i < times.size(); ++i)
{
    auto sample = WholeScrollValue(c, times[i]);
    if (auto *error = std::get_if<EditError>(&sample))
        return std::move(*error);
    values[i] = std::get<double>(sample);
}
const Piece p{begin, end, cumulative_, values[0], values[1], values[2]};
const Piece left{begin, mid, 0, p.first, values[3], p.middle};
const Piece right{mid, end, 0, p.middle, values[4], p.last};
const long double error = std::abs(Integral(p, 1) - Integral(left, 1) - Integral(right, 1));
if (error > SubdivisionTolerance && depth < MaximumSubdivisionDepth)
{
    if (auto failure = Subdivide(c, begin, mid, depth + 1))
        return failure;
    return Subdivide(c, mid, end, depth + 1);
}
if (pieces_.size() >= MaximumPieces)
    return EditError{"Whole scroll curve exceeds the compilation limit."};
pieces_.push_back(p);
cumulative_ += Integral(p, 1);
minimum_ = std::min({minimum_, p.first, p.middle, p.last, left.middle, right.middle});
return std::nullopt;
}
long double ScrollAutomation::At(RhythmTime time) const
{
const long double t = static_cast<long double>(time.count());
if (t <= firstTime_)
    return t;
if (t >= lastTime_)
    return cumulative_ + (t - lastTime_) * lastValue_;
const auto next = std::ranges::upper_bound(pieces_, t, {}, &Piece::begin);
if (next == pieces_.begin())
    return t;
const auto &p = *std::prev(next);
return p.cumulative + Integral(p, (t - p.begin) / (p.end - p.begin));
}
long double ScrollAutomation::Distance(RhythmTime target, RhythmTime current) const
{
return At(target) - At(current);
}
