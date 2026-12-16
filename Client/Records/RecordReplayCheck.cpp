#include "RecordReplayCheck.h"
#include "Catalog/ChartHash.h"
#include "Mode/PlayGameModeFactory.h"
#include "Mode/Replay/ReplayFormat.h"
#include <stdexcept>

namespace
{
    // The recorded result, or nothing when its detail is damaged.
    [[nodiscard]] std::unique_ptr<IPlayResult> KeptResult(const PlayRecord &record)
    {
        try
        {
            return record.LoadKeptResult().result;
        }
        catch (const std::runtime_error &) // style-allow(catch): LoadResult reports a damaged detail by throwing; a value here.
        {
            return nullptr;
        }
    }

    // What the replay needs to run: its log, the recorded result and the mode that makes its sessions.
    struct ReadRecord
    {
        AttemptReplay replay;
        std::unique_ptr<IPlayResult> recorded;
        std::unique_ptr<IPlayGameMode> mode;
    };

    [[nodiscard]] std::variant<ReadRecord, ReplayProblem> Read(const PlayRecord &record, const RecordedReplay &replay)
    {
        auto decoded = DecodeReplay(replay.data);
        if (const auto *problem = std::get_if<ReplayProblem>(&decoded))
            return *problem;
        // Every column and the detail are written with the replay, so only a detail its mode left empty can be missing.
        if (record.detail.empty())
            return ReplayProblem::ResultMissing;
        if (TryChartFileHash(record.patternPath) != replay.chartHash)
            return ReplayProblem::ChartChanged;
        // The replay brings its own keys; the session needs none of the player's current ones.
        auto mode = TryCreatePlayGameMode(record.mode, {record.globalOffset, {}, record.options});
        if (!mode)
            return ReplayProblem::ChartNotOpened;
        return ReadRecord{std::get<AttemptReplay>(std::move(decoded)), KeptResult(record), std::move(mode)};
    }
} // namespace

std::optional<ReplayProblem> CheckRecordReplay(const PlayRecord &record, const RecordedReplay &replay,
                                               const std::optional<std::filesystem::path> &effectPath)
{
    const auto read = Read(record, replay);
    if (const auto *problem = std::get_if<ReplayProblem>(&read))
        return *problem;
    const auto &kept = std::get<ReadRecord>(read);
    const auto loaded = kept.mode->LoadSession(record.patternPath, effectPath);
    if (!loaded.Succeeded())
        return ReplayProblem::ChartNotOpened;
    if (!kept.recorded)
        return ReplayProblem::Damaged;
    return CheckReplay(*loaded.session, kept.replay, *kept.recorded);
}

std::optional<std::variant<OpenedReplay, ReplayProblem>> OpenRecordReplay(
    const PlayRecord &record, const std::optional<std::filesystem::path> &effectPath, const std::stop_token stop)
{
    if (!record.replay)
        return ReplayProblem::Damaged;
    const auto read = Read(record, *record.replay);
    if (const auto *problem = std::get_if<ReplayProblem>(&read))
        return *problem;
    const auto &kept = std::get<ReadRecord>(read);
    if (!kept.recorded)
        return ReplayProblem::Damaged;
    // One session is judged to the end by the check; the replay plays on a second one.
    const auto checked = kept.mode->LoadSession(record.patternPath, effectPath, stop);
    auto playing = kept.mode->LoadSession(record.patternPath, effectPath, stop);
    if (checked.cancelled || playing.cancelled)
        return std::nullopt;
    if (!checked.Succeeded() || !playing.Succeeded())
        return ReplayProblem::ChartNotOpened;
    auto script = OpenReplay(*checked.session, kept.replay, *kept.recorded);
    if (const auto *problem = std::get_if<ReplayProblem>(&script))
        return *problem;
    if (!UseReplayKeys(*playing.session, kept.replay))
        return ReplayProblem::Damaged;
    return OpenedReplay{std::get<ReplayScript>(std::move(script)), std::move(playing.session)};
}
