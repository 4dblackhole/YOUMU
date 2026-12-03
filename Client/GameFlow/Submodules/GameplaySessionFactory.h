#pragma once

#include "GameFlow/PlaySessionLoader.h"
#include <memory>
#include <optional>
#include <string>
#include <variant>

// Why a chart cannot be played (UTF-8): the chart file it concerns, or empty, and the cause.
struct ChartOpenError
{
    std::string location;
    std::string cause;
};

class GameplaySessionFactory final
{
  public:
    // The play session (never null), or why there is none.
    using Result = std::variant<std::unique_ptr<PlaySession>, ChartOpenError>;

    explicit GameplaySessionFactory(ChartLoadWorkers &workers) noexcept : loader_(workers) {}
    static void PrepareDebugLaunchRequest(GameplayLaunchRequest &request, bool debugMode);
    [[nodiscard]] static Result Create(const GameplayLaunchRequest &request, bool debugMode);
    // Nothing while the asynchronous session load is still running.
    [[nodiscard]] std::optional<Result> Poll(const GameplayLaunchRequest &request);

  private:
    [[nodiscard]] static std::unique_ptr<PlaySession> CreateDemoSession();
    [[nodiscard]] static std::unique_ptr<PlaySession> CreateLongNoteDebugSession();

    PlaySessionLoader loader_;
};
