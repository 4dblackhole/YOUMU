#include "Note/Submodules/NoteTypes.h"
#include "Contract/ContractFailure.h"
#include "Note/Submodules/NoteAccuracyKinds.h"
#include "Note/Submodules/RuleHelpers.h"
#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace
{
    template <typename Value> void AppendMoved(std::vector<Value> &target, std::vector<Value> &source)
    {
        if (target.empty() && target.capacity() == 0)
            target.swap(source); // First contribution transfers its allocation through Lane/Gear aggregation.
        else
            target.insert(target.end(), std::make_move_iterator(source.begin()), std::make_move_iterator(source.end()));
    }

    // The least share of a long note a completion grade takes. Not the timing grades' scores (AccuracyRange): a change
    // of those leaves this text as it is.
    struct CompletionBand
    {
        JudgementGrade grade{};
        double minimumRate{};
    };
    // Anything below the last is Good.
    constexpr std::array<CompletionBand, 3> CompletionBands{{
        {JudgementGrade::Max, 1.0}, {JudgementGrade::Perfect, 0.99}, {JudgementGrade::Great, 0.90}}};
}

void NoteProcessResult::Append(NoteProcessResult other)
{
    AppendMoved(events, other.events);
    AppendMoved(audioCues, other.audioCues);
    AppendMoved(finalizedAccuracies, other.finalizedAccuracies);
}

HitScoreRates::HitScoreRates(const std::span<const double> rates)
{
    Resize(rates.size());
    std::ranges::copy(rates, rates_.begin());
}

void HitScoreRates::Resize(const std::size_t count)
{
    if (count > MaximumHits)
        FailContract("A note takes at most eight timing hits.");
    if (count > count_)
        std::fill(rates_.begin() + static_cast<std::ptrdiff_t>(count_),
                  rates_.begin() + static_cast<std::ptrdiff_t>(count), 0.0);
    count_ = count;
}

AccuracyScore NoteAccuracy::Score() const noexcept
{
    return AccuracyKindOf(target.kind).Score(*this);
}

bool NoteAccuracy::JudgesTiming() const noexcept
{
    return AccuracyKindOf(target.kind).JudgesTiming(*this);
}

JudgementGrade NoteAccuracy::CompletionGrade() const noexcept
{
    if (!HasProgress())
        return JudgementGrade::Miss;
    // A note with body ticks that took none of them is a MISS, even when a Buzz head landed (user decision).
    if (target.ticks != 0 && acceptedTicks == 0)
        return JudgementGrade::Miss;
    const double rate = ScoreRate();
    for (const CompletionBand &band : CompletionBands)
        if (rate >= band.minimumRate)
            return band.grade;
    return JudgementGrade::Good;
}

#if defined(_DEBUG)
std::wstring NoteAccuracy::DebugText() const
{
    std::wstring result;
    for (std::size_t index = 0; index < hitScoreRates.size(); ++index)
    {
        result += std::format(L"Hit{}={:.6f}%{}  ", index + 1, hitScoreRates[index] * 100.0,
                              index < acceptedHits ? L"" : L" (unfilled)");
    }
    AccuracyKindOf(target.kind).AppendDebugText(*this, result);
    return result +
           std::format(L"{}={:.6f}%", finalized ? L"Final" : L"Current", ScoreRate() * 100.0);
}
#endif
