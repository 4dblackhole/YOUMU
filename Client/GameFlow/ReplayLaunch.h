#pragma once
#include "Mode/Results/IPlayResult.h"
#include "Records/PlayRecordStore.h"
#include "Records/RecordReplayCheck.h"
#include <memory>
#include <optional>
#include <string>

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
