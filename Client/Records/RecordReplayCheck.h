#pragma once
#include "Mode/IOsuChartReader.h"
#include "Mode/Replay/ReplayPlayback.h"
#include "Mode/Submodules/PlaySession.h"
#include "Records/PlayRecordStore.h"
#include <filesystem>
#include <memory>
#include <optional>
#include <stop_token>
#include <variant>

// A record's replay, checked and ready to play: the script and the new session it plays on, with the replay's keys.
struct OpenedReplay
{
    ReplayScript script;
    std::unique_ptr<PlaySession> session;
};

// Opens the replay `record` keeps, with its detail, when it still plays exactly the recorded result; otherwise why not
// (see CheckRecordReplay). Nothing when `stop` cancelled it. `osuCharts` opens the record of a .osu chart; without one its
// chart does not open.
[[nodiscard]] std::optional<std::variant<OpenedReplay, ReplayProblem>> OpenRecordReplay(
    const PlayRecord &record, const std::optional<std::filesystem::path> &effectPath, std::stop_token stop,
    const IOsuChartReader *osuCharts = nullptr);

// Whether a record's replay still plays exactly the recorded result: the pattern and effect files are the ones that
// were played (the record's chart version), and judging the whole log again gives the record's columns and detail.
// Nothing when it does. A record of an earlier build has no replay (PlayRecordStore::LoadReplay), so there is nothing
// to ask here.
// `record` carries its detail (PlayRecordStore::LoadDetail). The effect file only decides scrolling and sounds in most
// charts, but it can also widen judgement ranges, so the caller names the chart's as it would for a play; none uses
// the one the chart names. Loads the chart and judges the attempt, so it belongs on a worker thread.
[[nodiscard]] std::optional<ReplayProblem> CheckRecordReplay(
    const PlayRecord &record, const RecordedReplay &replay,
    const std::optional<std::filesystem::path> &effectPath = std::nullopt, const IOsuChartReader *osuCharts = nullptr);
