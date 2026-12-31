#pragma once
#include "GameFlow/GameplayLaunchStore.h"
#include "GameFlow/PlaySessionLoader.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "GameScene/ResultScene/IResultLaunch.h"
#include "Records/LocalOffsetStore.h"
#include "PhantomCore.h"
#include "Contract/ContractFailure.h"
#include <filesystem>
#include <utility>

// Retry from the result screen (after a play or from a record) starts the play the way song select does:
// PlaySessionLoader opens the chart on a worker and the play Scene is entered only with that validated
// session (GameplayLaunchStore::SetValidated). A chart that no longer opens stays on the result screen. The options are
// the attempt's, so a retry of an auto play is an auto play.
class GameplayRetry final : public IResultLaunch
{
  public:
    // store: the game client's launch store, which the play Scene reads the next launch from. workers: the game
    // client's chart load workers. Both outlive the result Scene that owns this retry.
    // localOffsets: the local offset file (GameDataPaths.h).
    GameplayRetry(GameplayLaunchStore &store, GameplayLaunchRequest played, ChartLoadWorkers &workers,
                  std::filesystem::path localOffsets)
        : store_(store), played_(std::move(played)), loader_(workers), localOffsets_(std::move(localOffsets))
    {
    }

    [[nodiscard]] Progress Advance(PhantomCore::SceneManager &scenes, std::unique_ptr<IPlayResult> &) override
    {
        if (!loader_.Busy())
        {
            // A retry owns a fresh session; the local offset may have changed during the attempt.
            played_.localOffsetMs = LocalOffsetStore(localOffsets_).Get(played_.Chart());
            loader_.Start(played_);
        }
        auto loaded = loader_.Poll();
        if (!loaded)
            return {};
        if (auto *const problem = std::get_if<std::string>(&*loaded))
            return {Progress::State::Failed, std::move(*problem)};
        store_.SetValidated(played_, std::get<PreparedPlay>(std::move(*loaded)));
        if (!scenes.ChangeScene(RhythmTestSceneId))
            FailContract("Failed to retry the completed pattern."); // an unregistered Scene
        return {Progress::State::Entered, {}};
    }
    void Cancel() noexcept override { loader_.Cancel(); }

  private:
    // The game client's (see the constructor); the Scenes, and this retry with its result Scene, are destroyed in the
    // engine's Shutdown, before the game client's members.
    GameplayLaunchStore &store_; // style-allow(reference-member): ClientLogic: no engine dependency
    GameplayLaunchRequest played_;
    PlaySessionLoader loader_;
    std::filesystem::path localOffsets_;
};
