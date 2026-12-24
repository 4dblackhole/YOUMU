#pragma once
#include "Mode/Submodules/PlaySession.h"
#include <chrono>
#include <span>
#include <vector>

// A stretch of a chart without notes that SKIP may leave early (PAUSE-01.6, PAUSE-01.12).
struct SkipSpan
{
    // The clock must be past this: the judgement of every earlier note has ended. RhythmTime::min() before the first
    // note.
    RhythmTime begin{};
    // Where SKIP moves the clock: SkipSpans::LeadIn before the next note.
    RhythmTime target{};
    // Taken by holding the control for SkipSpans::HoldTime (a rest between notes) rather than by one press (the wait
    // before the first note).
    bool held{};
};

// One note as a skip sees it: when it is due and when its judgement ends (a long note's tail, a tap's last window).
struct SkipNote
{
    RhythmTime timing{};
    RhythmTime expire{};
};

// The spans of one attempt, found once from its notes when the chart is opened; a frame only looks its clock up.
class SkipSpans final
{
  public:
    // osu!'s SKIP: a first note at MinimumFirstNote or later may be reached LeadIn before it. Chart time.
    static constexpr RhythmDuration MinimumFirstNote{3'000'000}, LeadIn{2'000'000};
    // A rest is left by holding the control this long, in real time.
    static constexpr std::chrono::milliseconds HoldTime{500};
    // A rest is offered when holding from its start still saves more than this of the chart: it is longer than the
    // hold, the lead-in and this together (4.5 s at Accelerate 1.0).
    static constexpr RhythmDuration MinimumGain{2'000'000};

    SkipSpans() = default;
    // notes: every lane's, in any order. rate: chart time per real time (Accelerate), which is how much of the chart
    // one hold takes.
    SkipSpans(std::vector<SkipNote> notes, double rate);
    // Of the session's notes.
    SkipSpans(const PlaySession &session, double rate);

    // HoldTime in chart time.
    [[nodiscard]] RhythmDuration Hold() const noexcept { return hold_; }
    // The shortest rest that is offered must be longer than this.
    [[nodiscard]] RhythmDuration MinimumRest() const noexcept { return hold_ + LeadIn + MinimumGain; }
    // The span the clock is inside at `time` (begin < time < target), or nothing.
    [[nodiscard]] const SkipSpan *At(RhythmTime time) const noexcept;
    [[nodiscard]] std::span<const SkipSpan> All() const noexcept { return spans_; }

  private:
    std::vector<SkipSpan> spans_; // In chart order; they do not overlap.
    RhythmDuration hold_{};
};
