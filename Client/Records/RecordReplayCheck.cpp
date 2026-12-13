#include "RecordReplayCheck.h"
#include "Catalog/ChartHash.h"
#include "Mode/PlayGameModeFactory.h"
#include "Mode/Replay/ReplayCheck.h"
#include "Mode/Replay/ReplayFormat.h"
#include <stdexcept>

namespace
{
    // The recorded result, or nothing when its detail is damaged.
    [[nodiscard]] std::unique_ptr<IPlayResult> KeptResult(const PlayRecord &record)
    {
        try
        {
            return record.LoadKeptResult();
        }
        catch (const std::runtime_error &) // style-allow(catch): LoadResult reports a damaged detail by throwing; a value here.
        {
            return nullptr;
        }
    }
} // namespace

std::optional<ReplayProblem> CheckRecordReplay(const PlayRecord &record, const RecordedReplay &replay,
                                               const std::optional<std::filesystem::path> &effectPath)
{
    const auto decoded = DecodeReplay(replay.data);
    if (const auto *problem = std::get_if<ReplayProblem>(&decoded))
        return *problem;
    // Every column and the detail are written with the replay, so only a detail its mode left empty can be missing.
    if (record.detail.empty())
        return ReplayProblem::ResultMissing;
    if (TryChartFileHash(record.patternPath) != replay.chartHash)
        return ReplayProblem::ChartChanged;
    // The replay brings its own keys; the session needs none of the player's current ones.
    const auto mode = TryCreatePlayGameMode(record.mode, {record.globalOffset, {}, record.options});
    if (!mode)
        return ReplayProblem::ChartNotOpened;
    const auto loaded = mode->LoadSession(record.patternPath, effectPath);
    if (!loaded.Succeeded())
        return ReplayProblem::ChartNotOpened;
    const auto recorded = KeptResult(record);
    if (!recorded)
        return ReplayProblem::Damaged;
    return CheckReplay(*loaded.session, std::get<AttemptReplay>(decoded), *recorded);
}
