#pragma once

#include "GameFlow/ChartLoadJob.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include "GameFlow/PlaySessionLoader.h"
#include "Mode/Results/IPlayResult.h"
#include "Records/PlayRecordStore.h"
#include "Records/RecordReplayCheck.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <variant>

// The play a video shows, opened on a worker: its steps and the result they give. A kind of play is one class.
class IExportedPlay
{
  public:
    // Ready to play, or why it cannot be (UTF-8 for a chart that does not open).
    using Opened = std::variant<OpenedReplay, ReplayProblem, std::string>;

    virtual ~IExportedPlay() = default;
    // The opened play, once; nothing while it still opens.
    [[nodiscard]] virtual std::optional<Opened> Poll() = 0;
    // Its result; valid once Poll gave the play, and as long as this lives.
    [[nodiscard]] virtual const IPlayResult &Result() const = 0;
    virtual void Cancel() noexcept = 0;
};

// A play that was played: the replay its result or its record keeps, checked against it as on screen.
class RecordedPlay final : public IExportedPlay
{
  public:
    // result: the result screen's, which outlives this. record: the one it was opened from; none for a play that just
    // ended, whose result has its replay itself. workers: the game client's.
    RecordedPlay(ChartLoadWorkers &workers, const IPlayResult &result, const std::optional<PlayRecord> &record,
                 const std::optional<std::filesystem::path> &effectPath);
    [[nodiscard]] std::optional<Opened> Poll() override;
    [[nodiscard]] const IPlayResult &Result() const override { return result_; }
    void Cancel() noexcept override { opening_.Cancel(); }

  private:
    using Checked = std::optional<std::variant<OpenedReplay, ReplayProblem>>; // Empty when cancelled.

    const IPlayResult &result_; // style-allow(reference-member): domain type: no anchor
    ChartLoadJob<Checked> opening_;
};

// The mode's own play of a chart, made now as an auto play on screen. The launch's options ask for Auto.
class AutoPlayed final : public IExportedPlay
{
  public:
    AutoPlayed(ChartLoadWorkers &workers, GameplayLaunchRequest launch);
    [[nodiscard]] std::optional<Opened> Poll() override;
    [[nodiscard]] const IPlayResult &Result() const override { return *result_; }
    void Cancel() noexcept override { loader_.Cancel(); }

  private:
    PlaySessionLoader loader_;
    std::unique_ptr<IPlayResult> result_; // From the opened play on.
};
