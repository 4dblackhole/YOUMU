#pragma once
#include "Gauge/PlayHp.h"
#include "Mode/Replay/AttemptLog.h"
#include "Mode/Replay/ReplayProblem.h"
#include "Mode/Results/IPlayResult.h"
#include <memory>
#include <optional>
#include <variant>
#include <vector>

class PlaySession;

// Gives the session the replay's keys (PlaySession::InputLayout) instead of the ones it was made with. False, with the
// session as it was, when the replay's columns are not the session's mode's.
[[nodiscard]] bool UseReplayKeys(PlaySession &session, const AttemptReplay &replay);

// Passes one step to the session, as the attempt did.
void RunAttemptStep(PlaySession &session, const AttemptStep &step);

// What a whole run of a replay leaves: its result (never null) and the steps that still count at its end.
struct ReplayRun
{
    std::unique_ptr<IPlayResult> result;
    std::vector<AttemptJudgedStep> steps;
    // What the attempt showed of its HP (PlayHp::ShownHistory); empty when its gauge is not counted any more
    // (HpGaugeKind::Legacy).
    std::vector<HpShownPoint> hpShown;
    // The time of the step the chosen gauge ended at (PlaySession::HpRanOutAt), which ended the attempt.
    std::optional<RhythmTime> hpRanOutAt;
};

// Plays `replay` from start to end on `session`, a new one of the same chart and options; `recorded` gives only when the
// attempt started, ended and why. The session keeps its judged state, but its HP gauge has ended with the call, and the
// replay's keys (PlaySession::InputLayout), not the ones it was made with. Damaged when the replay's columns are not the
// session's mode's.
[[nodiscard]] std::variant<ReplayRun, ReplayProblem> RunReplay(PlaySession &session, const AttemptReplay &replay,
                                                              const PlayResultSummary &recorded);

// RunReplay, when it gives exactly the result `recorded` (see CheckReplay); otherwise why it does not.
[[nodiscard]] std::variant<ReplayRun, ReplayProblem> RunCheckedReplay(PlaySession &session, const AttemptReplay &replay,
                                                                     const IPlayResult &recorded);

// Whether playing `replay` on `session` (see RunReplay) gives exactly the result `recorded`: the mode's whole detail
// (IPlayResult::SaveDetail) and the summary a record keeps in columns. Nothing when it does.
[[nodiscard]] std::optional<ReplayProblem> CheckReplay(PlaySession &session, const AttemptReplay &replay,
                                                       const IPlayResult &recorded);
