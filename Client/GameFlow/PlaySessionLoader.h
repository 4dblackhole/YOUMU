#pragma once
#include "GameFlow/GameplayLaunchRequest.h"
#include "GameFlow/ChartLoadJob.h"
#include "Mode/PlayGameModeFactory.h"
#include "Parsing/LoadCancellation.h"
#include "PhantomCore.h"
#include <stdexcept>

// The worker owns a request snapshot and domain data only. Poll never waits.
class PlaySessionLoader final
{
  public:
    // The workers belong to the game client, which outlives every loader (see ChartLoadWorkers).
    explicit PlaySessionLoader(ChartLoadWorkers &workers) noexcept : workers_(workers) {}
    bool Busy() const noexcept { return job_.Busy(); }
    void Cancel() noexcept { job_.Cancel(); }
    void Start(GameplayLaunchRequest request)
    {
        if (Busy())
            throw std::logic_error("A pattern load is already in progress.");
        job_ = StartChartLoad(workers_, [request = std::move(request)](std::stop_token stop)
        {
            PhantomCore::BackgroundWork work("load chart");
            try
            {
                if (ChartLoadStopped(stop))
                    return Cancelled(work);
                const auto mode = TryCreatePlayGameMode(request.mode,
                    {request.CompiledOffset(), request.inputKeys, request.playOptions});
                if (!mode)
                    return UnsupportedMode(request, work);
                auto result = mode->LoadSession(request.patternPath, request.effectPath, stop);
                if (result.cancelled || ChartLoadStopped(stop))
                    return Cancelled(work);
                if (result.Succeeded() && !result.session->CanEnterGameplay())
                {
                    result.session.reset();
                    result.diagnostics.push_back({DiagnosticSeverity::Error, {request.patternPath, 1, 1},
                        "A chart with no playable notes cannot be played."});
                }
                if (!result.Succeeded())
                    work.Failed();
                return result;
            }
            catch (const std::exception& error)
            {
                work.Failed();
                ModeLoadResult result;
                result.diagnostics.push_back({DiagnosticSeverity::Error, {request.patternPath, 1, 1}, error.what()});
                return result;
            }
        });
    }
    // A cancelled load has nothing to show and is dropped like one that has not finished.
    std::optional<ModeLoadResult> Poll()
    {
        auto result = job_.Poll();
        if (result && result->cancelled)
            return {};
        return result;
    }
  private:
    [[nodiscard]] static ModeLoadResult Cancelled(PhantomCore::BackgroundWork& work)
    {
        work.Cancelled();
        return ModeLoadResult::Cancelled();
    }
    // A chart for a mode this build lacks fails like a chart that does not open.
    [[nodiscard]] static ModeLoadResult UnsupportedMode(const GameplayLaunchRequest& request,
                                                        PhantomCore::BackgroundWork& work)
    {
        work.Failed();
        ModeLoadResult result;
        result.diagnostics.push_back({DiagnosticSeverity::Error, {request.patternPath, 1, 1},
            "Unsupported game mode: " + request.mode});
        return result;
    }
    ChartLoadWorkers &workers_;
    ChartLoadJob<ModeLoadResult> job_;
};
