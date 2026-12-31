#pragma once
#include "GameFlow/ChartLoadJob.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "GameScene/ResultScene/IResultLaunch.h"
#include "Records/PlayRecordStore.h"
#include "Records/RecordReplayCheck.h"
#include "Texts/TextCatalog.h"
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <variant>

// Why a replay does not play, in the player's language.
[[nodiscard]] std::wstring_view ReplayProblemText(const TextCatalog &texts, ReplayProblem problem);

// Replay from the result screen, of the play that just ended or of an opened record. A worker opens the chart and plays
// the log once against the result; the play Scene is entered only when they agree. The result goes along and comes back
// to the result screen at the replay's end.
class GameplayReplay final : public IResultLaunch
{
  public:
    // store, workers, texts: the game client's, which outlive every Scene. record: the one the result was opened from;
    // a play's result has its replay itself. effectPath: the played chart's effect file. localOffsets: the local offset
    // file (GameDataPaths.h).
    GameplayReplay(GameplayLaunchStore &store, ChartLoadWorkers &workers, const TextCatalog &texts,
                   std::optional<PlayRecord> record, std::optional<std::filesystem::path> effectPath,
                   std::filesystem::path localOffsets);

    // Whether there is a replay to play; it may still not fit the chart any more. An auto play's result has none.
    [[nodiscard]] static bool HasReplay(const IPlayResult &result, const std::optional<PlayRecord> &record) noexcept;

    [[nodiscard]] Progress Advance(PhantomCore::SceneManager &scenes, std::unique_ptr<IPlayResult> &result) override;
    void Cancel() noexcept override { job_.Cancel(); }

  private:
    struct Finished
    {
        PlayRecord record;
        std::optional<std::variant<OpenedReplay, ReplayProblem>> replay; // Empty when cancelled.
    };
    void Start(const IPlayResult &result);

    // The game client's (see the constructor).
    GameplayLaunchStore &store_; // style-allow(reference-member): ClientLogic: no engine dependency
    ChartLoadWorkers &workers_; // style-allow(reference-member): ClientLogic: no engine dependency
    PhantomCore::Borrowed<const TextCatalog> texts_;
    std::optional<PlayRecord> record_; // With the worker while it opens the replay.
    std::optional<std::filesystem::path> effectPath_;
    std::filesystem::path localOffsets_;
    ChartLoadJob<Finished> job_;
};
