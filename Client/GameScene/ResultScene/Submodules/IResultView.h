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
    struct Export {};       // Makes a video of the play.
    struct CancelExport {}; // Stops the one being made.
    using Any = std::variant<Back, Retry, Replay, Export, CancelExport>;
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
    bool canExport{};
    // The chart's difficulty as song select showed it; none for a chart without one.
    std::optional<double> difficulty;
    // Off for the result picture of a video, which has no bottom bar.
    bool showsActions{true};
};
class IResultView
{
  public:
    virtual ~IResultView() = default;
    virtual void Initialize(const PhantomCore::EngineServices &services) = 0;
    virtual void SetVisible(bool visible) noexcept = 0;
    // deltaSeconds paces hover hints; input is empty while something covers the result.
    virtual std::optional<ResultCommand::Any> Update(const PhantomCore::InputState &input, double deltaSeconds) = 0;
    // While a video is made its progress (0..1) stands in place of the export button; none shows the button again.
    virtual void ShowExport(std::optional<double> progress) = 0;
    virtual void OnResize(std::uint32_t width, std::uint32_t height) = 0;
    virtual void Shutdown() noexcept = 0;
};
