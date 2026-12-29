#include "RecordReplayCheck.h"
#include "Mode/ChartLoading.h"
#include "Mode/PlayGameModeFactory.h"
#include "Mode/Replay/ReplayFormat.h"

namespace
{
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
        // A pattern that was moved or deleted is not the one played; an edited one is found once it is loaded.
        std::error_code error;
        if (!std::filesystem::is_regular_file(record.patternPath, error))
            return ReplayProblem::ChartChanged;
        // The replay brings its own keys; the session needs none of the player's current ones.
        auto mode = TryCreatePlayGameMode(record.mode, {record.globalOffset, {}, record.options});
        if (!mode)
            return ReplayProblem::ChartNotOpened;
        return ReadRecord{std::get<AttemptReplay>(std::move(decoded)), record.LoadKeptResult().result, std::move(mode)};
    }
    // The session was made from other pattern or effect bytes than the record was played on (DATA-01.15).
    [[nodiscard]] bool ChartChanged(const PlayRecord &record, const PlaySession &session)
    {
        return session.ChartVersion() != record.chartVersion;
    }
} // namespace

std::optional<ReplayProblem> CheckRecordReplay(const PlayRecord &record, const RecordedReplay &replay,
                                               const std::optional<std::filesystem::path> &effectPath,
                                               const IOsuChartReader *const osuCharts)
{
    const auto read = Read(record, replay);
    if (const auto *problem = std::get_if<ReplayProblem>(&read))
        return *problem;
    const auto &kept = std::get<ReadRecord>(read);
    const auto loaded = LoadChartSession(*kept.mode, record.patternPath, effectPath, osuCharts);
    if (!loaded.Succeeded())
        return ReplayProblem::ChartNotOpened;
    if (ChartChanged(record, *loaded.session))
        return ReplayProblem::ChartChanged;
    if (!kept.recorded)
        return ReplayProblem::Damaged;
    return CheckReplay(*loaded.session, kept.replay, *kept.recorded);
}

std::optional<std::variant<OpenedReplay, ReplayProblem>> OpenRecordReplay(
    const PlayRecord &record, const std::optional<std::filesystem::path> &effectPath, const std::stop_token stop,
    const IOsuChartReader *const osuCharts)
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
    const auto checked = LoadChartSession(*kept.mode, record.patternPath, effectPath, osuCharts, stop);
    auto playing = LoadChartSession(*kept.mode, record.patternPath, effectPath, osuCharts, stop);
    if (checked.cancelled || playing.cancelled)
        return std::nullopt;
    if (!checked.Succeeded() || !playing.Succeeded())
        return ReplayProblem::ChartNotOpened;
    if (ChartChanged(record, *checked.session) || ChartChanged(record, *playing.session))
        return ReplayProblem::ChartChanged;
    auto script = OpenReplay(*checked.session, kept.replay, *kept.recorded);
    if (const auto *problem = std::get_if<ReplayProblem>(&script))
        return *problem;
    if (!UseReplayKeys(*playing.session, kept.replay))
        return ReplayProblem::Damaged;
    OpenedReplay opened{std::get<ReplayScript>(std::move(script)), std::move(playing.session)};
    opened.script.cues = CollectCues(*opened.session, opened.script.steps);
    return opened;
}
