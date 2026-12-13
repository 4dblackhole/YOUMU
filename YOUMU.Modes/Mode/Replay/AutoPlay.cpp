#include "AutoPlay.h"
#include "Mode/PlayGameMode.h"
#include "Mode/Replay/ReplayCheck.h"
#include <utility>

std::unique_ptr<IPlayResult> RunAutoPlay(const IPlayGameMode &mode, PlaySession &session, const RhythmTime start)
{
    const auto play = mode.CreateAutoPlay(session);
    if (!play)
        return nullptr;
    const auto steps = play->log.Steps();
    PlayResultSummary span;
    span.initialTime = start;
    span.endTime = steps.empty() ? start : StepTime(steps.back());
    span.endReason = PlayEndReason::Completed;
    auto run = RunReplay(session, *play, span);
    // The keys are the mode's own columns, so they fit its session.
    auto *result = std::get_if<std::unique_ptr<IPlayResult>>(&run);
    return result ? std::move(*result) : nullptr;
}

bool IsPerfectPlay(const PlayResultSummary &summary) noexcept
{
    return summary.accuracy.Units() == AccuracyScore::MaximumUnits && summary.maximumCombo == summary.totalNotes;
}
