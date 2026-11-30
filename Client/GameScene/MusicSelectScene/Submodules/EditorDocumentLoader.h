#pragma once
#include "EditorScene/Submodules/Modes/EditorModeFactory.h"
#include "Editing/IEditorDocument.h"
#include "GameFlow/ChartLoadJob.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include "PhantomCore.h"
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

// The editor's counterpart of PlaySessionLoader: song select opens the selected chart the way the editor
// will (its mode's OpenDocument) on a process-owned worker, and enters the editor only with that document.
// A chart that does not open stays in song select with its error instead of ending the game.
// The worker owns a request snapshot and a mode of its own; Poll never waits.
class EditorDocumentLoader final
{
  public:
    struct Result
    {
        std::unique_ptr<IEditorDocument> document; // Null when the chart did not open.
        std::string error;
        bool cancelled{};
    };

    // The workers belong to the game client, which outlives every loader (see ChartLoadWorkers).
    explicit EditorDocumentLoader(ChartLoadWorkers &workers) noexcept : workers_(workers) {}
    bool Busy() const noexcept { return job_.Busy(); }
    void Cancel() noexcept { job_.Cancel(); }
    void Start(GameplayLaunchRequest request)
    {
        if (Busy())
            throw std::logic_error("An editor chart load is already in progress.");
        job_ = StartChartLoad(workers_, [request = std::move(request)](std::stop_token stop)
        {
            PhantomCore::BackgroundWork work("open chart in editor");
            Result result;
            if (stop.stop_requested())
            {
                work.Cancelled();
                result.cancelled = true;
                return result;
            }
            try
            {
                // The parser and ChartEditor are domain code; the mode object is this worker's own.
                result.document = CreateEditorMode(request.mode)->OpenDocument(request);
            }
            catch (const std::exception &error)
            {
                work.Failed();
                result.error = error.what();
            }
            if (stop.stop_requested())
            {
                work.Cancelled();
                result.document.reset();
                result.cancelled = true;
            }
            return result;
        });
    }
    // A cancelled load has nothing to show and is dropped like one that has not finished.
    std::optional<Result> Poll()
    {
        auto result = job_.Poll();
        if (result && result->cancelled)
            return {};
        return result;
    }

  private:
    ChartLoadWorkers &workers_;
    ChartLoadJob<Result> job_;
};
