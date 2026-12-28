#include "GameFlow/AutoPlayLaunch.h"
#include "Mode/Replay/AutoPlay.h"
#include <utility>

namespace
{
    // Where a play's clock starts at the latest; the play Scene starts earlier when a slow note shows before that.
    constexpr RhythmTime Start{-2'000'000};
} // namespace

std::optional<ReplayLaunch> OpenAutoPlay(const IPlayGameMode &mode, PlaySession &judged,
                                         std::unique_ptr<PlaySession> playing)
{
    auto run = RunAutoPlay(mode, judged, Start);
    if (!run)
        return std::nullopt;
    auto result = std::move(run->result);
    const auto &summary = result->Summary();
    // The keys on screen are the ones the play presses: the mode's own, not the player's.
    if (!summary.replay || !UseReplayKeys(*playing, *summary.replay))
        return std::nullopt;
    auto script = MakeReplayScript(summary, std::move(*run));
    script.cues = CollectCues(*playing, script.steps);
    ReplayLaunch launch{{std::move(script), std::move(playing)},
                        "Replay.autoPlay",
                        nullptr,
                        std::nullopt,
                        false};
    launch.result = std::move(result);
    return launch;
}
