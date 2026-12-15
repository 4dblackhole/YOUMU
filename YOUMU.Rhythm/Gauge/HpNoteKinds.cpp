#include "Gauge/HpNoteKinds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numeric>

namespace
{
// MAX to GREAT recover fully; GOOD recovers by where it lands, 100% at the GREAT edge down to 0% at BAD.
[[nodiscard]] double TimingRate(const HpNoteState &state, const JudgementResult &judgement,
                                const double level) noexcept
{
    constexpr std::array FullRecovery{JudgementGrade::Max, JudgementGrade::Perfect, JudgementGrade::Great};
    if (std::ranges::find(FullRecovery, judgement.grade) != FullRecovery.end())
        return 1;
    if (judgement.grade != JudgementGrade::Good)
        return -level;
    const auto great = static_cast<long double>(state.definition.greatWindow.count());
    const auto good = static_cast<long double>(state.definition.goodWindow.count());
    if (good <= great)
        return 0;
    const auto error = std::abs(static_cast<long double>(judgement.signedError.count()));
    return static_cast<double>(std::clamp((good - error) / (good - great), 0.0L, 1.0L));
}

// Settles a body tick once; an accepted one adds weight shared by the note's ticks.
[[nodiscard]] std::optional<double> SettleTick(HpNoteState &state, const NoteEvent &event, const double weight) noexcept
{
    if (event.tickIndex >= state.resolvedTicks.size() || state.resolvedTicks[event.tickIndex])
        return std::nullopt;
    state.resolvedTicks[event.tickIndex] = true;
    if (event.type != NoteEventType::TickAccepted)
        return std::nullopt;
    ++state.acceptedTicks;
    return weight / static_cast<double>(state.definition.target.ticks);
}

// Timing hits settle once at completion from their stored hit rates.
class TimingHitsHp final : public IHpNoteKind
{
  public:
    bool JudgesTiming(const HpNoteState &) const noexcept override { return true; }
    std::optional<double> HitAccepted(HpNoteState &state, const NoteEvent &event,
                                      const double level) const noexcept override
    {
        if (event.hitIndex < state.hits.size())
            state.hits[event.hitIndex] = TimingRate(state, event.judgement, level);
        return std::nullopt;
    }
    std::optional<double> Tick(HpNoteState &, const NoteEvent &) const noexcept override { return std::nullopt; }
    // A missed timing note decreases like a MISS, a big note hit on one side only too (user decision).
    std::optional<double> Settle(const HpNoteState &state, const bool decreases,
                                 const double level) const noexcept override
    {
        return decreases            ? -level
               : state.hits.empty() ? 0
                                    : std::accumulate(state.hits.begin(), state.hits.end(), 0.0) /
                                          static_cast<double>(state.hits.size());
    }
};

// A count roll settles once at completion by the share of its hits taken.
class HitCountHp final : public IHpNoteKind
{
  public:
    bool JudgesTiming(const HpNoteState &) const noexcept override { return false; }
    std::optional<double> HitAccepted(HpNoteState &state, const NoteEvent &, double) const noexcept override
    {
        ++state.accepted;
        return std::nullopt;
    }
    std::optional<double> Tick(HpNoteState &state, const NoteEvent &event) const noexcept override
    {
        if (event.type == NoteEventType::TickAccepted)
            ++state.accepted;
        return std::nullopt;
    }
    std::optional<double> Settle(const HpNoteState &state, bool, double) const noexcept override
    {
        const std::size_t hits = state.definition.target.hits;
        if (hits == 0)
            return std::nullopt;
        return std::min(1.0, static_cast<double>(state.accepted) / static_cast<double>(hits));
    }
};

// A tick roll fills by each tick as it settles, in tick order, and adds nothing at completion.
class TicksHp final : public IHpNoteKind
{
  public:
    bool JudgesTiming(const HpNoteState &) const noexcept override { return false; }
    std::optional<double> HitAccepted(HpNoteState &, const NoteEvent &, double) const noexcept override
    {
        return std::nullopt;
    }
    std::optional<double> Tick(HpNoteState &state, const NoteEvent &event) const noexcept override
    {
        return SettleTick(state, event, 1.0);
    }
    std::optional<double> Settle(const HpNoteState &, bool, double) const noexcept override { return std::nullopt; }
};

// A Buzz: the head settles at once with its weight, the body ticks share the rest.
class HoldHp final : public IHpNoteKind
{
  public:
    bool JudgesTiming(const HpNoteState &state) const noexcept override { return !state.headSettled; }
    std::optional<double> HitAccepted(HpNoteState &state, const NoteEvent &event,
                                      const double level) const noexcept override
    {
        if (state.headSettled)
            return std::nullopt;
        const double rate = HeadWeight(state) * (state.rejected ? -level : TimingRate(state, event.judgement, level));
        state.headSettled = true;
        return rate;
    }
    std::optional<double> Tick(HpNoteState &state, const NoteEvent &event) const noexcept override
    {
        return SettleTick(state, event, .5);
    }
    std::optional<double> Settle(const HpNoteState &state, bool, const double level) const noexcept override
    {
        if (!state.headSettled)
            return -level * HeadWeight(state);
        if (BodyMissed(state))
            return -level * (1.0 - HeadWeight(state)); // A Buzz body that took no tick decreases like a MISS.
        return std::nullopt;
    }

  private:
    [[nodiscard]] static double HeadWeight(const HpNoteState &state) noexcept
    {
        return state.definition.target.ticks == 0 ? 1.0 : .5;
    }
    // Every body tick passed and none was taken. Retire settles a note before its ticks pass and keeps HP as it
    // was.
    [[nodiscard]] static bool BodyMissed(const HpNoteState &state) noexcept
    {
        const bool tookNoTick = state.definition.target.ticks != 0 && state.acceptedTicks == 0;
        return tookNoTick && std::ranges::all_of(state.resolvedTicks, std::identity{});
    }
};
} // namespace

const IHpNoteKind &HpNoteKindOf(const NoteAccuracyKind kind) noexcept
{
    static const TimingHitsHp timingHits;
    static const HitCountHp hitCount;
    static const TicksHp ticks;
    static const HoldHp hold;
    // style-allow(enum-switch): the one place that maps a kind to its object; the objects hold the behaviour.
    switch (kind)
    {
    case NoteAccuracyKind::HitCount:
        return hitCount;
    case NoteAccuracyKind::Ticks:
        return ticks;
    case NoteAccuracyKind::Hold:
        return hold;
    case NoteAccuracyKind::TimingHits:
        break;
    }
    return timingHits;
}
