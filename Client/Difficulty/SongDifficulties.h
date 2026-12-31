#pragma once
#include "Difficulty/ChartDifficulties.h"
#include "Difficulty/DifficultyDetails.h"
#include "GameScene/MusicSelectScene/Submodules/SongSelectionState.h"
#include <optional>
#include <span>
#include <string>
#include <vector>

// What a chart's shown difficulty is: the options' number, goal, type and way of playing, and the strokes and Accelerate of
// the play options.
struct DifficultyView
{
    DifficultyScale scale{DifficultyScale::Level};
    DifficultyGoal goal{DifficultyGoal::Accuracy96};
    DifficultyType type{DifficultyType::Total};
    DifficultyBasis basis;
    DifficultyStrokes strokes{DifficultyStrokes::Two};
    // As in PlayOptions: a target BPM is another multiplier for each chart.
    PlayOptions::ScrollUnit accelerateUnit{PlayOptions::ScrollUnit::Multiplier};
    double accelerate{1.0};

    // How fast the chart is played; nothing for one a target BPM gives no multiplier for, which cannot be played either.
    [[nodiscard]] std::optional<double> MultiplierFor(const SongCatalogPattern &pattern) const
    {
        return PlayOptions::AccelerateMultiplier(accelerateUnit, accelerate, pattern.pattern.baseBpm);
    }
    [[nodiscard]] bool PlaysAsFastAs(const DifficultyView &other) const noexcept
    {
        return accelerateUnit == other.accelerateUnit && accelerate == other.accelerate;
    }
    friend bool operator==(const DifficultyView &, const DifficultyView &) = default;
};

// The key a listed chart is measured under; nothing for one without a difficulty (no notes, a mode this build cannot
// play, a file that could not be hashed).
[[nodiscard]] std::optional<DifficultyKey> DifficultyKeyOf(const SongCatalogPattern &pattern);

// Puts the measured difficulties into one song list: every chart of it carries the number its screen shows
// (SongCatalogPattern::calculatedDifficulty and difficultyGoals), made again when the view changes, and the charts
// without one are asked for. A chart has a number at every Accelerate as soon as it was measured at any: until it is
// measured at the step nearest to the chosen one, and between two steps, it is worked out from the nearest value
// (RateConversion). A song library owns one beside its selection.
class SongDifficulties final
{
  public:
    // Both outlive this: the game client's measurement, and the selection of the same song library.
    SongDifficulties(ChartDifficulties &source, SongSelectionState &selection) : source_(source), selection_(selection), details_(source)
    {
    }
    SongDifficulties(const SongDifficulties &) = delete;
    SongDifficulties &operator=(const SongDifficulties &) = delete;

    // The screen comes in or goes. While another screen was shown the other song select may have measured charts of this
    // list, so every number is made again on entry; the caller lists the songs afterwards.
    void Enter(const DifficultyView &view);
    void Leave() noexcept;
    // Songs on their way into the list (a scan's batch or its result).
    void Fill(std::span<SongCatalogEntry> songs) const;
    // A finished scan is in the list: asks for its charts.
    void CatalogFinished();

    enum class Change
    {
        None,
        // Shown numbers changed. The list keeps its songs and their order.
        Numbers,
        // The list should be made again: another view, or every chart asked for has its value. Only for a list that is
        // ordered or filtered by the difficulty; any other gets Numbers. After another Accelerate it waits a moment for the
        // stored values, so the songs do not move twice.
        List,
    };
    // How long the list keeps its order for the stored values of another Accelerate.
    static constexpr double OrderWaitSeconds = 0.2;
    // Each frame of the entered screen. measures: no play or editor is about to start.
    [[nodiscard]] Change Update(const DifficultyView &view, double deltaSeconds, bool measures);
    // The view of the last Update or Enter.
    [[nodiscard]] const DifficultyView &View() const noexcept { return view_; }
    // The number the list would show with the Accelerate of `options`, the rest of the view as it is, from the value it has.
    [[nodiscard]] std::optional<double> NumberWith(const SongCatalogPattern &pattern, const PlayOptions &options) const;
    // The one chart whose every value the difficulty panel shows. Leave closes it.
    [[nodiscard]] DifficultyDetails &Details() noexcept { return details_; }
    // Why a value could not be read or kept, once per reason, for the log.
    [[nodiscard]] std::optional<std::string> TakeProblem();

  private:
    void SetMeasuring(bool measuring);
    // What there is of a chart for a view: its key, how fast it is played and the value the source has, null without one.
    struct Listed
    {
        std::optional<DifficultyKey> key;
        std::optional<double> multiplier;
        // style-allow(raw-pointer-member): one chart's lookup, dropped before the next Poll
        const ListedDifficulty *value{};
    };
    [[nodiscard]] Listed Look(const SongCatalogPattern &pattern, const DifficultyView &view) const;
    void ShowOn(SongCatalogPattern &pattern) const { Show(pattern, Look(pattern, view_)); }
    void Show(SongCatalogPattern &pattern, const Listed &listed) const;
    // Adds the chart to the ones to ask for where it has no value at the rate it is wanted at.
    static void AddMissing(const SongCatalogPattern &pattern, Listed listed, std::vector<DifficultyChart> &charts);
    // The grades of `view`; nothing for a chart without a value.
    [[nodiscard]] std::optional<GoalGrades> GradesIn(const Listed &listed, const DifficultyView &view) const;
    [[nodiscard]] Change ListChange() const;

    ChartDifficulties &source_; // style-allow(reference-member): ClientLogic: no engine dependency
    SongSelectionState &selection_; // style-allow(reference-member): ClientLogic: no engine dependency
    DifficultyView view_;
    bool entered_{}, measuring_{};
    double orderWait_{}; // The list's order still waits this long; 0 when it does not.
    std::optional<std::string> problem_;
    DifficultyDetails details_;
};
