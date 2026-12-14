#pragma once
#include "PhantomCore.h"
#include <optional>
#include <string>
#include <variant>

// What the result asks its scene to do.
struct ResultCommand final
{
    struct Back {};
    struct Retry {};
    struct Replay {};
    using Any = std::variant<Back, Retry, Replay>;
};
struct ResultViewContext
{
    std::wstring songTitle;
    std::wstring patternCreator;
    bool canRetry{};
    std::wstring songArtist;
    // The play record file to save this result in; none for a result that saves nothing (a replayed record).
    std::optional<std::filesystem::path> recordDatabase;
    std::optional<std::filesystem::path> backgroundPath; // The chart's BG; none for a chart without one.
    double backgroundOffsetX{}, backgroundOffsetY{}; // Logical units at reference height 720.
    bool canReplay{};
};
class IResultView
{
  public:
    virtual ~IResultView() = default;
    virtual void Initialize(const PhantomCore::EngineServices &services) = 0;
    virtual void SetVisible(bool visible) noexcept = 0;
    // deltaSeconds paces hover hints; input is empty while something covers the result.
    virtual std::optional<ResultCommand::Any> Update(const PhantomCore::InputState &input, double deltaSeconds) = 0;
    virtual void OnResize(std::uint32_t width, std::uint32_t height) = 0;
    virtual void Shutdown() noexcept = 0;
};
