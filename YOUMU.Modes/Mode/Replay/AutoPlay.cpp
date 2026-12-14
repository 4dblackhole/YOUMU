#include "AutoPlay.h"
#include "Mode/PlayGameMode.h"
#include "Mode/Submodules/PlaySession.h"
#include <utility>

namespace
{
    // PlaySession::CompletionDelay in chart time, which runs Accelerate times as fast.
    [[nodiscard]] RhythmDuration CompletionDelayOf(const PlaySession &session)
    {
        return std::chrono::duration_cast<RhythmDuration>(PlaySession::CompletionDelay * session.Options().accelerate);
    }
} // namespace

std::optional<ReplayRun> RunAutoPlay(const IPlayGameMode &mode, PlaySession &session, const RhythmTime start)
{
    const auto play = mode.CreateAutoPlay(session);
    if (!play)
        return std::nullopt;
    const auto steps = play->log.Steps();
    PlayResultSummary span;
    span.initialTime = start;
    span.endTime = steps.empty() ? start : StepTime(steps.back()) + CompletionDelayOf(session);
    span.endReason = PlayEndReason::Completed;
    auto run = RunReplay(session, *play, span);
    // The keys are the mode's own columns, so they fit its session.
    auto *played = std::get_if<ReplayRun>(&run);
    return played ? std::optional{std::move(*played)} : std::nullopt;
}

bool IsPerfectPlay(const PlayResultSummary &summary) noexcept
{
    return summary.accuracy.Units() == AccuracyScore::MaximumUnits && summary.maximumCombo == summary.totalNotes;
}
