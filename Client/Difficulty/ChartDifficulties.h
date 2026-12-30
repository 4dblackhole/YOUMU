#pragma once
#include "Difficulty/DifficultyStore.h"
#include <cstddef>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

// A chart to measure.
struct DifficultyChart
{
    std::filesystem::path pattern;
    DifficultyKey key;
    // Orders the charts nobody chose: the time to measure one grows with its notes, and faster.
    std::size_t noteCount{};
    // The rate to measure it at.
    DifficultyRate rate{};
    // The rate of the value the list has, when it has one: that one is not looked for again.
    std::optional<DifficultyRate> known;
};
// What a list shows of a chart, and the rate it was measured at.
struct ListedDifficulty
{
    DifficultyRate rate{};
    ListedStyles styles;
    friend bool operator==(const ListedDifficulty &, const ListedDifficulty &) = default;
};

// The difficulties of the charts song select lists: it measures the ones not measured yet on its own thread, one at a
// time, and keeps what the list shows of every chart (ListedStyles) at one rate in memory and every value in a
// DifficultyStore. A chart asked for at another rate gets the nearest stored one at once and is then measured. The
// game client owns one for the process and lends it to both song selects; only their thread (the main thread) calls
// it, and no call waits for a measurement or the disk.
//
// Order: the chosen chart first, then the others from the fewest notes up. A chart whose measurement was stopped starts
// over: the first time ahead of the others, after that in its place by notes, so a long one that keeps being stopped
// holds up only the longer ones and is still measured once a screen stays long enough. A chart is given up for a chosen
// one MaximumGivenUp times at most, so walking on through the list does not keep long charts from being measured.
class ChartDifficulties final
{
  public:
    // How long a chart must stay chosen before the measurement of another is given up for it, so that walking through
    // the list does not start and stop one per chart.
    static constexpr double ChoiceRestSeconds = 0.3;
    static constexpr std::size_t MaximumGivenUp = 2;

    // database: where values are kept; none keeps them in memory only.
    ChartDifficulties(std::optional<std::filesystem::path> database, DifficultyRules rules);
    // Stops the measurement and joins the thread.
    ~ChartDifficulties();
    ChartDifficulties(const ChartDifficulties &) = delete;
    ChartDifficulties &operator=(const ChartDifficulties &) = delete;

    // Measuring runs only between Start and Stop (song select is shown and starts nothing). Stop gives up the running
    // measurement, which ends within milliseconds; it does not wait for that.
    void Start();
    void Stop() noexcept;
    // The charts to measure, in any order and in place of the ones asked for before: those of the list without a value at the rate they are
    // wanted at. The thread first looks for stored values: one at the wanted rate ends it, a nearer one than the list has
    // comes as news too. A measurement nobody asks for any more is given up.
    void SetCharts(std::vector<DifficultyChart> charts);
    // Each frame: the chart that is chosen, or none.
    void Choose(const std::optional<DifficultyKey> &chart, double deltaSeconds);

    // How many values one Poll takes, so that a frame which gets the stored values of a whole library stays short; the next
    // ones follow frame by frame.
    static constexpr std::size_t MaximumTaken = 250;
    // What came since the last Poll.
    struct News
    {
        // The charts with a new value, by chartHash.
        std::set<std::string> charts;
        // Every stored value was taken, or the last chart asked for was measured: a time to order a list by them.
        bool settled{};
        // Why values could not be read or kept (UTF-8), for the log; the same reason is told once.
        std::optional<std::string> problem;
    };
    [[nodiscard]] News Poll();
    // The chart being measured right now; none before the first, between two and after a Stop has taken effect.
    [[nodiscard]] std::optional<DifficultyKey> Measuring() const;
    // What a list shows of a chart as of the last Poll (GradesFor picks the shown grades from it); null while the chart
    // has no value at any rate that was asked for. It lives until the next Poll.
    [[nodiscard]] const ListedDifficulty *Find(const DifficultyKey &key) const;
    [[nodiscard]] const DifficultyRules &Rules() const noexcept;
    // The table of a chart that has a value (DifficultyDetails shows it): UnsavedTable copies the one still waiting to be
    // saved, and without one LoadTable reads the file, which takes a moment, so another thread than the main one calls
    // it. Tables are not kept in memory once they are saved.
    [[nodiscard]] std::optional<DifficultyTable> UnsavedTable(const DifficultyKey &key, DifficultyRate rate) const;
    [[nodiscard]] std::variant<std::optional<DifficultyTable>, std::string> LoadTable(const DifficultyKey &key,
                                                                                      DifficultyRate rate) const;

  private:
    struct State;
    // One rate a chart, so another Accelerate takes the place of the one before.
    std::map<DifficultyKey, ListedDifficulty> values_;
    std::optional<DifficultyKey> resting_; // The chosen chart, and for how long.
    double restedSeconds_{};
    // Behind a pointer so it never moves under its thread.
    std::unique_ptr<State> state_;
};
