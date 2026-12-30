#pragma once
#include "ChartDifficulty.h"
#include "Common/RhythmTypes.h"
#include "DifficultyTable.h"
#include "Judgement/JudgeLevel.h"
#include "Mode/IOsuChartReader.h"
#include "Mode/PlayOptions.h"
#include "Model/Submodules/PatternDocument.h"
#include <compare>
#include <cstdint>
#include <filesystem>
#include <istream>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <variant>

// The judgement windows a chart is measured with: the half widths of GREAT and GOOD at its own JudgeLevel.
struct DifficultyWindows
{
    RhythmDuration great{}, good{};

    [[nodiscard]] static DifficultyWindows At(JudgeLevel level);
    auto operator<=>(const DifficultyWindows &) const = default;
};

// The measurement was asked to stop before its end; there is no value.
struct DifficultyStopped
{
};
// The chart has no difficulty: it cannot be read or played, it has no notes, or its mode is not measured.
struct DifficultyUnknown
{
};
// The chart's own difficulty and the table it was picked from.
struct DifficultyValues
{
    ChartDifficulty difficulty;
    DifficultyTable table;
};
using DifficultyMeasurement = std::variant<DifficultyValues, DifficultyStopped, DifficultyUnknown>;

// Counts the changes to which notes the game gives the measurement (IPlayGameMode::PlayedNotes and the parsing before
// it, and what a .osu file is read into). Raise it with a change that gives a chart file other notes; every chart is then
// measured again.
inline constexpr std::uint32_t DifficultyNotesRevision = 1;

// How charts are measured: the only door to the RhythmDifficulty module (Dependencies/RhythmDifficulty), which owns the
// calculation. It does not change once made, and any number of threads may use one at the same time.
class DifficultyRules final
{
  public:
    // The module's built-in numbers. `osuCharts` reads the .osu files and outlives the rules; without one such a file
    // has no difficulty.
    explicit DifficultyRules(const IOsuChartReader *osuCharts = nullptr);
    // The numbers of a parameter file's text, the built-in ones for what it does not set. No .osu files.
    [[nodiscard]] static DifficultyRules Read(std::istream &parameters);
    ~DifficultyRules();
    DifficultyRules(DifficultyRules &&) noexcept;
    DifficultyRules &operator=(DifficultyRules &&) noexcept;

    // Two rules of the same text give every chart file the same difficulty: the module's version, the game's
    // DifficultyNotesRevision and every number.
    [[nodiscard]] const std::string &Text() const noexcept;

    // Measures the chart at rate 1 with its own JudgeLevel. Takes seconds for a long chart; `stop` ends it early.
    [[nodiscard]] DifficultyMeasurement Measure(const PatternDocument &pattern, std::stop_token stop) const;
    // The same for a chart file, as long as its bytes are still the ones `chartHash` (ChartBytesHash) names.
    [[nodiscard]] DifficultyMeasurement MeasureFile(const std::filesystem::path &pattern, std::string_view chartHash,
                                                    std::stop_token stop) const;

    // The graph of one way of playing (an index of Styles()) for a chart file whose bytes are still the ones `chartHash`
    // names. Takes a small part of the whole measurement. Nothing when `stop` ended it or the chart cannot be read or
    // played.
    [[nodiscard]] std::optional<DifficultyGraph> MeasureGraph(const std::filesystem::path &pattern,
                                                              std::string_view chartHash, std::size_t style,
                                                              const DifficultyWay &way, std::stop_token stop) const;

    // Every way of playing the module measures, in its order.
    [[nodiscard]] static std::span<const DifficultyStyle> Styles();
    // The way of playing the module names so, as an index of Styles(); none for a name it does not know.
    [[nodiscard]] static std::optional<std::size_t> FindStyle(std::string_view name);
    // Every number a chart is measured by, in the module's order.
    [[nodiscard]] std::vector<DifficultyParameter> Parameters() const;

    // The number a grade is shown as; nothing for a goal no skill reaches.
    [[nodiscard]] std::optional<double> Shown(double grade, DifficultyScale scale) const noexcept;

  private:
    struct State;
    explicit DifficultyRules(std::unique_ptr<const State> state) noexcept;
    std::unique_ptr<const State> state_;
    // style-allow(raw-pointer-member): domain library: no engine dependency
    const IOsuChartReader *osuCharts_{}; // Borrowed, see the constructor.
};

// The strokes the difficulty assumes for the chosen options: one for Max Stroke 1, two for more.
[[nodiscard]] DifficultyStrokes DifficultyStrokesFor(const PlayOptionValues &options);

// Whether a player on `tool` whose hand makes up to `strokes` hits of one motion plays the way.
[[nodiscard]] constexpr bool Plays(const DifficultyStyle &style, const DifficultyTool tool,
                                   const DifficultyStrokes strokes) noexcept
{
    return style.tool == tool && style.strokes <= strokes;
}
// The grades a chart is shown with: those of `type` of one way of playing for each goal. With a way of playing chosen
// that one, whatever the strokes. Without one the way that asks the least in total, whatever the type, among the ways of
// the basis's tool that a hand of `strokes` plays (Plays); the first of equal ones. Infinite where `styles` has no such
// way of playing or no skill reaches the goal.
[[nodiscard]] GoalGrades GradesFor(const ListedStyles &styles, const DifficultyBasis &basis, DifficultyStrokes strokes,
                                   DifficultyType type);
