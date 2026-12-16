#include "Note/Submodules/NoteAccuracyKinds.h"

#include <algorithm>
#include <format>
#include <numeric>

namespace
{
[[nodiscard]] double Ratio(const std::size_t accepted, const std::size_t required) noexcept
{
    return required == 0 ? 0.0 : std::min(1.0, static_cast<double>(accepted) / static_cast<double>(required));
}

// The average hit score, summed in hit order.
[[nodiscard]] double TimingRate(const HitScoreRates &rates) noexcept
{
    return rates.empty() ? 0.0
                         : std::accumulate(rates.begin(), rates.end(), 0.0) / static_cast<double>(rates.size());
}

#if defined(_DEBUG)
void AppendTickText(const NoteAccuracy &accuracy, std::wstring &text, const wchar_t *suffix)
{
    const double ratio = accuracy.target.ticks == 0 ? 0.0
                                                    : 100.0 * static_cast<double>(accuracy.acceptedTicks) /
                                                          static_cast<double>(accuracy.target.ticks);
    text += std::format(L"Ticks={}/{} ({:.6f}%){}  ", accuracy.acceptedTicks, accuracy.target.ticks, ratio, suffix);
}
#endif

// Every hit is graded on its timing; the score is the average hit score.
class TimingHitsKind final : public INoteAccuracyKind
{
  public:
    AccuracyScore Score(const NoteAccuracy &accuracy) const noexcept override
    {
        return AccuracyScore::FromRate(TimingRate(accuracy.hitScoreRates));
    }
    bool JudgesTiming(const NoteAccuracy &) const noexcept override { return true; }
    bool GradesPressTiming(const NoteAccuracy &) const noexcept override { return true; }
    bool KeepsHitScores() const noexcept override { return true; }
    bool IsTimingNote() const noexcept override { return true; }
    void CountAcceptedTick(NoteAccuracy &accuracy) const noexcept override { ++accuracy.acceptedTicks; }
#if defined(_DEBUG)
    void AppendDebugText(const NoteAccuracy &, std::wstring &) const override {}
#endif
};

// A roll or balloon: the share of the required hits taken, with no timing grade.
class HitCountKind final : public INoteAccuracyKind
{
  public:
    AccuracyScore Score(const NoteAccuracy &accuracy) const noexcept override
    {
        return AccuracyScore::FromRate(Ratio(accuracy.acceptedHits, accuracy.target.hits));
    }
    bool JudgesTiming(const NoteAccuracy &) const noexcept override { return false; }
    bool GradesPressTiming(const NoteAccuracy &) const noexcept override { return false; }
    bool KeepsHitScores() const noexcept override { return false; }
    bool IsTimingNote() const noexcept override { return false; }
    // A counted press arrives as a tick and counts as one more hit.
    void CountAcceptedTick(NoteAccuracy &accuracy) const noexcept override { ++accuracy.acceptedHits; }
#if defined(_DEBUG)
    void AppendDebugText(const NoteAccuracy &accuracy, std::wstring &text) const override
    {
        text += std::format(L"Hits={}/{}  ", accuracy.acceptedHits, accuracy.target.hits);
    }
#endif
};

// A tick roll: the share of its ticks taken. A press still has a timing grade, but judges no timing.
class TicksKind final : public INoteAccuracyKind
{
  public:
    AccuracyScore Score(const NoteAccuracy &accuracy) const noexcept override
    {
        return AccuracyScore::FromRate(Ratio(accuracy.acceptedTicks, accuracy.target.ticks));
    }
    bool JudgesTiming(const NoteAccuracy &) const noexcept override { return false; }
    bool GradesPressTiming(const NoteAccuracy &) const noexcept override { return true; }
    bool KeepsHitScores() const noexcept override { return false; }
    bool IsTimingNote() const noexcept override { return false; }
    void CountAcceptedTick(NoteAccuracy &accuracy) const noexcept override { ++accuracy.acceptedTicks; }
#if defined(_DEBUG)
    void AppendDebugText(const NoteAccuracy &accuracy, std::wstring &text) const override
    {
        AppendTickText(accuracy, text, L"");
    }
#endif
};

// A Buzz: a timed head, then body ticks. With ticks the score is half head and half ticks.
class HoldKind final : public INoteAccuracyKind
{
  public:
    AccuracyScore Score(const NoteAccuracy &accuracy) const noexcept override
    {
        const double timing = TimingRate(accuracy.hitScoreRates);
        return AccuracyScore::FromRate(accuracy.target.ticks == 0
                                           ? timing
                                           : 0.5 * timing + 0.5 * Ratio(accuracy.acceptedTicks, accuracy.target.ticks));
    }
    // Only the head is judged on its timing; once it is taken the body is not.
    bool JudgesTiming(const NoteAccuracy &accuracy) const noexcept override { return accuracy.acceptedHits == 0; }
    bool GradesPressTiming(const NoteAccuracy &accuracy) const noexcept override
    {
        return accuracy.acceptedHits == 0;
    }
    bool KeepsHitScores() const noexcept override { return true; }
    bool IsTimingNote() const noexcept override { return false; }
    void CountAcceptedTick(NoteAccuracy &accuracy) const noexcept override { ++accuracy.acceptedTicks; }
#if defined(_DEBUG)
    void AppendDebugText(const NoteAccuracy &accuracy, std::wstring &text) const override
    {
        AppendTickText(accuracy, text, L" [head/ticks 50:50]");
    }
#endif
};
} // namespace

const INoteAccuracyKind &AccuracyKindOf(const NoteAccuracyKind kind) noexcept
{
    static const TimingHitsKind timingHits;
    static const HitCountKind hitCount;
    static const TicksKind ticks;
    static const HoldKind hold;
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
