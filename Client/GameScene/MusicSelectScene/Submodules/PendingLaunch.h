#pragma once
#include "GameFlow/ChartLoadJob.h"
#include "GameFlow/GameplayLaunchRequest.h"
#include <optional>
#include <utility>

// A chart loader (PlaySessionLoader, EditorDocumentLoader) together with the launch it is loading for, so a finished
// load always comes with its own request and a cancelled one takes the request with it.
template <class Loader> class PendingLaunch final
{
  public:
    using Result = typename decltype(std::declval<Loader &>().Poll())::value_type;
    struct Finished
    {
        GameplayLaunchRequest request;
        Result result;
    };

    // The workers belong to the game client, which outlives every loader (see ChartLoadWorkers).
    explicit PendingLaunch(ChartLoadWorkers &workers) noexcept : loader_(workers) {}
    [[nodiscard]] bool Busy() const noexcept { return loader_.Busy(); }
    void Start(GameplayLaunchRequest request)
    {
        request_ = request;
        loader_.Start(std::move(request));
    }
    void Cancel() noexcept
    {
        request_.reset();
        loader_.Cancel();
    }
    // The finished load, once. stillWanted(request) says whether the launch is still wanted; one that is not is
    // cancelled. Never waits.
    template <class StillWanted> [[nodiscard]] std::optional<Finished> Poll(const StillWanted &stillWanted)
    {
        if (request_ && !stillWanted(*request_))
        {
            Cancel();
            return std::nullopt;
        }
        auto result = loader_.Poll();
        if (!result || !request_)
            return std::nullopt;
        auto request = std::exchange(request_, std::nullopt);
        return Finished{std::move(*request), std::move(*result)};
    }

  private:
    Loader loader_;
    std::optional<GameplayLaunchRequest> request_;
};
