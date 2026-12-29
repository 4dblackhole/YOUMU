#include "GameFlow/GameplayReplay.h"
#include "GameFlow/OsuChartReader.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "Records/LocalOffsetStore.h"
#include "Contract/ContractFailure.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <array>
#include <stdexcept>
#include <stop_token>
#include <utility>

using namespace PhantomCore;

namespace
{
    // Why a replay does not play, in the player's language.
    constexpr std::array ProblemKeys{
        std::pair{ReplayProblem::ChartChanged, "Replay.chartChanged"},
        std::pair{ReplayProblem::ChartNotOpened, "Replay.chartNotOpened"},
        std::pair{ReplayProblem::ResultDiffers, "Replay.resultDiffers"},
        std::pair{ReplayProblem::ResultMissing, "Replay.resultMissing"},
        std::pair{ReplayProblem::Damaged, "Replay.damaged"},
        std::pair{ReplayProblem::UnknownVersion, "Replay.unknownVersion"},
    };
} // namespace

std::wstring_view ReplayProblemText(const TextCatalog &texts, const ReplayProblem problem)
{
    return texts.Get(std::ranges::find(ProblemKeys, problem, &std::pair<ReplayProblem, const char *>::first)->second);
}

GameplayReplay::GameplayReplay(GameplayLaunchStore &store, ChartLoadWorkers &workers, const TextCatalog &texts,
                               std::optional<PlayRecord> record, std::optional<std::filesystem::path> effectPath,
                               std::filesystem::path localOffsets)
    : store_(store), workers_(workers), texts_(texts), record_(std::move(record)), effectPath_(std::move(effectPath)),
      localOffsets_(std::move(localOffsets))
{
}

bool GameplayReplay::HasReplay(const IPlayResult &result, const std::optional<PlayRecord> &record) noexcept
{
    if (record)
        return record->replay.has_value();
    // Retry plays an auto play again, exactly the same; no record keeps its replay.
    if (result.Summary().playOptions.autoPlay)
        return false;
    return result.Summary().replay.has_value() && result.Summary().chartVersion.has_value();
}

void GameplayReplay::Start(const IPlayResult &result)
{
    // The worker owns a copy of everything it reads, so leaving the result screen never waits for it.
    auto record = record_ ? *std::exchange(record_, std::nullopt) : PlayRecord::From(result);
    job_ = StartChartLoad(workers_, [record = std::move(record),
                                     effect = effectPath_](const std::stop_token stop) mutable {
        BackgroundWork work("open replay");
        Finished finished{std::move(record), std::nullopt};
        const OsuChartReader osuCharts;
        finished.replay = OpenRecordReplay(finished.record, effect, stop, &osuCharts);
        if (finished.replay && std::holds_alternative<ReplayProblem>(*finished.replay))
            work.Failed();
        return finished;
    });
}

IResultLaunch::Progress GameplayReplay::Advance(SceneManager &scenes, std::unique_ptr<IPlayResult> &result)
{
    if (!job_.Busy())
        Start(*result);
    auto finished = job_.Poll();
    if (!finished || !finished->replay)
        return {};
    if (const auto *problem = std::get_if<ReplayProblem>(&*finished->replay))
    {
        record_ = std::move(finished->record);
        return {Progress::State::Failed, utf8::ToUtf8Lossy(ReplayProblemText(*texts_, *problem))};
    }
    // A replay lines its music up with the offsets of now (ReplayMusicLead), and its -/+ keys add to the saved local
    // offset. That may have changed during the attempt, so it is read again, as for a retry.
    auto played = store_.Snapshot();
    played.localOffsetMs = LocalOffsetStore(localOffsets_).Get(played.patternPath);
    store_.Set(std::move(played));
    store_.SetReplay({std::get<OpenedReplay>(std::move(*finished->replay)), "Replay.tag", std::move(result),
                      std::move(finished->record), true});
    if (!scenes.ChangeScene(RhythmTestSceneId))
        FailContract("Failed to enter the replay."); // an unregistered Scene
    return {Progress::State::Entered, {}};
}
