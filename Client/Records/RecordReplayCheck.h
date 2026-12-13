#pragma once
#include "Mode/Replay/ReplayProblem.h"
#include "Records/PlayRecordStore.h"
#include <filesystem>
#include <optional>

// Whether a record's replay still plays exactly the recorded result: the chart file is the one that was played, and
// judging the whole log again gives the record's columns and detail. Nothing when it does. A record of an earlier build
// has no replay (PlayRecordStore::LoadReplay), so there is nothing to ask here.
// `record` carries its detail (PlayRecordStore::LoadDetail). The effect file only decides scrolling and sounds in most
// charts, but it can also widen judgement ranges, so the caller names the chart's as it would for a play; none uses
// the one the chart names. Loads the chart and judges the attempt, so it belongs on a worker thread.
[[nodiscard]] std::optional<ReplayProblem> CheckRecordReplay(
    const PlayRecord &record, const RecordedReplay &replay,
    const std::optional<std::filesystem::path> &effectPath = std::nullopt);
