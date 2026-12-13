#pragma once
#include "Mode/Results/IPlayResult.h"
#include <memory>

class IPlayGameMode;
class PlaySession;

// Plays `session`, a new one that `mode` made, with the mode's perfect play (IPlayGameMode::CreateAutoPlay) from start to
// the last step, judged by the same code as a player's. The result's replay is the finished log to play back. Null when
// the mode cannot play itself. Runs in one go without a clock, so it belongs on the thread that loads the chart.
[[nodiscard]] std::unique_ptr<IPlayResult> RunAutoPlay(const IPlayGameMode &mode, PlaySession &session,
                                                      RhythmTime start);

// Every note at 100% in one combo. A chart can refuse this to anyone: a negative delay that puts a note inside a long
// note or a Buzz tick before its head, or a tick roll without ticks.
[[nodiscard]] bool IsPerfectPlay(const PlayResultSummary &summary) noexcept;
