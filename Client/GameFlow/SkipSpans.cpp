#include "GameFlow/SkipSpans.h"
#include <algorithm>
#include <cmath>
#include <ranges>

namespace
{
    [[nodiscard]] std::vector<SkipNote> NotesOf(const PlaySession &session)
    {
        std::vector<SkipNote> notes;
        for (const Lane &lane : session.Gear().Lanes())
            for (const INote &note : lane.Notes())
                notes.push_back({note.Timing(), note.ExpireTime()});
        return notes;
    }
} // namespace

SkipSpans::SkipSpans(const PlaySession &session, const double rate) : SkipSpans(NotesOf(session), rate)
{
}

SkipSpans::SkipSpans(std::vector<SkipNote> notes, const double rate)
    : hold_(static_cast<RhythmDuration::rep>(
          std::llround(std::chrono::duration<double, std::micro>(HoldTime).count() * rate)))
{
    if (notes.empty())
        return;
    std::ranges::sort(notes, {}, &SkipNote::timing);
    if (notes.front().timing >= MinimumFirstNote)
        spans_.push_back({RhythmTime::min(), notes.front().timing - LeadIn, false});
    const RhythmDuration minimumRest = MinimumRest();
    // The latest end of judgement among the notes so far, in every lane.
    RhythmTime judged = notes.front().expire;
    for (const SkipNote &note : notes | std::views::drop(1))
    {
        if (note.timing - judged > minimumRest)
            spans_.push_back({judged, note.timing - LeadIn, true});
        judged = std::max(judged, note.expire);
    }
}

const SkipSpan *SkipSpans::At(const RhythmTime time) const noexcept
{
    // Targets rise with the chart, so the first target after `time` belongs to the only span that can hold it.
    const auto span = std::ranges::upper_bound(spans_, time, {}, &SkipSpan::target);
    if (span == spans_.end() || time <= span->begin)
        return nullptr;
    return &*span;
}
