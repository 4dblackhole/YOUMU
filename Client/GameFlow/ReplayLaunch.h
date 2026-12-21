#pragma once
#include "GameFlow/GameplayLaunchRequest.h"
#include "Mode/Results/IPlayResult.h"
#include "Records/PlayRecordStore.h"
#include "Records/RecordReplayCheck.h"
#include <memory>
#include <optional>
#include <string>
#include <variant>

// A replay on its way to the play Scene: what plays, what the screen calls it and where it leads.
struct ReplayLaunch
{
    OpenedReplay replay;
    // The text table's name for what plays (Replay.tag or Replay.autoPlay).
    std::string tagKey;
    // The result screen's at the end. It is shown like an opened record: nothing is saved again.
    std::unique_ptr<IPlayResult> result;
    // The record that keeps the result and its replay, so the result screen can play it again.
    std::optional<PlayRecord> record;
    // Where Back leads before the end: to the result, or to song select when there was none before.
    bool backToResult{true};
};

// How far a replay's music runs ahead of chart time: the offsets the player has now (launch, its local offset read when
// the replay opened) against the one the chart was compiled with. The steps keep their recorded times, so what they judge
// never changes; only where the hit sounds and notes fall against the music does. The recorded offsets, and the local
// offset change the attempt made, stay in the record.
[[nodiscard]] inline RhythmDuration ReplayMusicLead(const GameplayLaunchRequest &launch, const ReplayScript &script) noexcept
{
    return launch.CompiledOffset() - script.recordedOffset;
}

// What an opened chart enters the play Scene with: the session a player plays (never null), or a replay, which brings
// its own.
using PreparedPlay = std::variant<std::unique_ptr<PlaySession>, ReplayLaunch>;
