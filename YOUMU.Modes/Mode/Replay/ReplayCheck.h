#pragma once
#include "Mode/Replay/AttemptLog.h"
#include "Mode/Replay/ReplayProblem.h"
#include "Mode/Results/IPlayResult.h"
#include <memory>
#include <optional>
#include <variant>

class PlaySession;

// Passes one step to the session, as the attempt did.
void RunAttemptStep(PlaySession &session, const AttemptStep &step);

// Plays `replay` from start to end on `session`, a new one of the same chart and options, and returns its result;
// `recorded` gives only when the attempt started, ended and why. The session keeps its judged state, but its HP gauge
// has ended with the call. Damaged when the replay's keys do not fit the session's mode.
[[nodiscard]] std::variant<std::unique_ptr<IPlayResult>, ReplayProblem> RunReplay(
    PlaySession &session, const AttemptReplay &replay, const PlayResultSummary &recorded);

// Whether playing `replay` on `session` (see RunReplay) gives exactly the result `recorded`: the mode's whole detail
// (IPlayResult::SaveDetail) and the summary a record keeps in columns. Nothing when it does.
[[nodiscard]] std::optional<ReplayProblem> CheckReplay(PlaySession &session, const AttemptReplay &replay,
                                                       const IPlayResult &recorded);
