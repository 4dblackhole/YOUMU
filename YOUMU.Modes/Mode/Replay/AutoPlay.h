#pragma once
#include "Mode/Replay/ReplayCheck.h"
#include <optional>

class IPlayGameMode;
class PlaySession;

// Plays `session`, a new one that `mode` made, with the mode's perfect play (IPlayGameMode::CreateAutoPlay) from start to
// as long after the last step as a player's goes on (PlaySession::CompletionDelay), judged by the same code. The
// result's replay is the finished log to play back. Nothing when the mode cannot play itself. Runs in one go without a
// clock, so it belongs on the thread that loads the chart.
[[nodiscard]] std::optional<ReplayRun> RunAutoPlay(const IPlayGameMode &mode, PlaySession &session, RhythmTime start);

// Every note at 100% in one combo. A chart can refuse this to anyone: a negative delay that puts a note inside a long
// note or a Buzz tick before its head, or a tick roll without ticks.
[[nodiscard]] bool IsPerfectPlay(const PlayResultSummary &summary) noexcept;
