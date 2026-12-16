#pragma once
#include "EditorScene/Submodules/Modes/EditorModeFactory.h"
#include "Editing/IEditorDocument.h"
#include "GameFlow/ChartLoadJob.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include "PhantomCore.h"
#include "Contract/ContractFailure.h"
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <variant>

// The editor's counterpart of PlaySessionLoader: song select opens the selected chart the way the editor
// will (its mode's OpenDocument) on a process-owned worker, and enters the editor only with that document.
// A chart that does not open stays in song select with its error instead of ending the game.
// The worker owns a request snapshot and a mode of its own; Poll never waits.
class EditorDocumentLoader final
{
  public:
    // The opened chart (never null), or why it did not open.
    using Result = EditorDocumentOpen;

    // The workers belong to the game client, which outlives every loader (see ChartLoadWorkers).
    explicit EditorDocumentLoader(ChartLoadWorkers &workers) noexcept : workers_(workers) {}
    bool Busy() const noexcept { return job_.Busy(); }
    void Cancel() noexcept { job_.Cancel(); }
    void Start(GameplayLaunchRequest request)
    {
        if (Busy()) // Song select starts a load only when none is running.
            FailContract("An editor chart load is already in progress.");
        job_ = StartChartLoad(workers_, [request = std::move(request)](std::stop_token stop) -> std::optional<Result>
        {
            PhantomCore::BackgroundWork work("open chart in editor");
            if (stop.stop_requested())
            {
                work.Cancelled();
                return std::nullopt;
            }
            auto result = Open(request, work);
            if (stop.stop_requested())
            {
                work.Cancelled();
                return std::nullopt;
            }
            return result;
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
    [[nodiscard]] static Result Open(const GameplayLaunchRequest &request, PhantomCore::BackgroundWork &work)
    {
        try
        {
            // The parser and ChartEditor are domain code; the mode object is this worker's own.
            const auto mode = CreateEditorMode(request.mode);
            auto opened = mode ? mode->OpenDocument(request) : Result{"Unsupported editor mode: " + request.mode};
            if (std::holds_alternative<std::string>(opened))
                work.Failed();
            return opened;
        }
        catch (const std::exception &error) // style-allow(catch): MusicalTimeline and Rational (YOUMU.Chart) still throw for chart input until their callers use the Try forms.
        {
            work.Failed();
            return std::string(error.what());
        }
    }
    ChartLoadWorkers &workers_;
    ChartLoadJob<std::optional<Result>> job_; // Empty inside: the load was cancelled.
};
