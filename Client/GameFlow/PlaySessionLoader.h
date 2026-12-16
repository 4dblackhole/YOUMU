#pragma once
#include "GameLog/GameLog.h"
#include "GameFlow/AutoPlayLaunch.h"
#include "GameFlow/ChartLoadJob.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include "Mode/PlayGameModeFactory.h"
#include "Mode/Replay/AutoPlay.h"
#include "Parsing/LoadCancellation.h"
#include "PhantomCore.h"
#include "Contract/ContractFailure.h"
#include "Utf8/Utf8.h"
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>

// Opens a chart for the play Scene: the session a player plays or, when the request's options ask for Auto and its mode
// can, the replay of the mode's own play. The worker owns a request snapshot and domain data only. Poll never waits.
class PlaySessionLoader final
{
  public:
    // What the play Scene is entered with, or why the chart cannot be played (UTF-8).
    using Result = std::variant<PreparedPlay, std::string>;

    // The workers belong to the game client, which outlives every loader (see ChartLoadWorkers).
    explicit PlaySessionLoader(ChartLoadWorkers &workers) noexcept : workers_(workers) {}
    bool Busy() const noexcept { return job_.Busy(); }
    void Cancel() noexcept { job_.Cancel(); }
    void Start(GameplayLaunchRequest request)
    {
        if (Busy())
            FailContract("A pattern load is already in progress.");
        job_ = StartChartLoad(workers_, [request = std::move(request)](std::stop_token stop) -> std::optional<Result>
        {
            PhantomCore::BackgroundWork work("load chart");
            std::optional<Result> opened;
            try
            {
                opened = Open(request, stop);
            }
            catch (const std::exception &error) // style-allow(catch): the chart and effect code still throws on broken files; this is the one place that turns it into the failure text.
            {
                opened = std::string(error.what());
            }
            if (!opened)
                work.Cancelled();
            else if (std::holds_alternative<std::string>(*opened))
                work.Failed();
            return opened;
        });
    }
    // A cancelled load has nothing to show and is dropped like one that has not finished.
    std::optional<Result> Poll()
    {
        auto finished = job_.Poll();
        if (!finished)
            return std::nullopt;
        return std::move(*finished);
    }

  private:
    // Nothing when the load was cancelled.
    [[nodiscard]] static std::optional<Result> Open(const GameplayLaunchRequest &request, const std::stop_token stop)
    {
        if (ChartLoadStopped(stop))
            return std::nullopt;
        const PlayOptions options = PlayOptionsIn(request.mode, request.playOptions);
        const auto mode = TryCreatePlayGameMode(request.mode, {request.CompiledOffset(), request.inputKeys, options});
        // A chart for a mode this build lacks fails like a chart that does not open.
        if (!mode)
            return "Unsupported game mode: " + request.mode;
        auto loaded = LoadSession(*mode, request, stop);
        if (!loaded)
            return std::nullopt;
        if (auto *const problem = std::get_if<std::string>(&*loaded))
            return std::move(*problem);
        auto session = std::get<std::unique_ptr<PlaySession>>(std::move(*loaded));
        if (!options.autoPlay)
            return PreparedPlay{std::move(session)};
        // That session is judged to its end; the play is shown on a second one.
        auto playing = LoadSession(*mode, request, stop);
        if (!playing)
            return std::nullopt;
        if (auto *const problem = std::get_if<std::string>(&*playing))
            return std::move(*problem);
        auto launch = OpenAutoPlay(*mode, *session, std::get<std::unique_ptr<PlaySession>>(std::move(*playing)));
        if (!launch)
            return std::string("The mode cannot play this chart itself.");
        // A chart nobody can play to the full still plays; the log says which one.
        if (!IsPerfectPlay(launch->result->Summary()))
            game_log::Write("auto play: not every note can be hit in " + utf8::PathToUtf8Lossy(request.patternPath));
        return PreparedPlay{std::move(*launch)};
    }
    // A session of the chart that can enter play, or why there is none; nothing when the load was cancelled.
    [[nodiscard]] static std::optional<std::variant<std::unique_ptr<PlaySession>, std::string>> LoadSession(
        const IPlayGameMode &mode, const GameplayLaunchRequest &request, const std::stop_token stop)
    {
        auto loaded = mode.LoadSession(request.patternPath, request.effectPath, stop);
        if (loaded.cancelled || ChartLoadStopped(stop))
            return std::nullopt;
        if (!loaded.Succeeded())
            return loaded.Problem();
        if (!loaded.session->CanEnterGameplay())
            return std::string("A chart with no playable notes cannot be played.");
        return std::move(loaded.session);
    }
    ChartLoadWorkers &workers_;
    ChartLoadJob<std::optional<Result>> job_; // Empty inside: the load was cancelled.
};
