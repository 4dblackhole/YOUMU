#pragma once
#include "GameFlow/ReplayLaunch.h"
#include "Mode/PlayGameMode.h"
#include <memory>
#include <optional>

// Auto play as the play Scene takes it: the mode's perfect play (Mode/Replay/AutoPlay.h) as a replay whose result is
// new, so Back before its end leads to song select. `judged` and `playing` are two new sessions of one chart that `mode`
// made: the play is judged to its end on the first and shown on the second. Nothing for a mode that cannot play itself.
// It belongs on the thread that loads the chart.
[[nodiscard]] std::optional<ReplayLaunch> OpenAutoPlay(const IPlayGameMode &mode, PlaySession &judged,
                                                       std::unique_ptr<PlaySession> playing);
