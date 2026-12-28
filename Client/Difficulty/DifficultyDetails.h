#pragma once
#include "Difficulty/ChartDifficulties.h"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>

// Which graph is shown: a way of playing (an index of DifficultyRules::Styles()) and how it hits the chart.
struct DifficultyGraphChoice
{
    std::size_t style{};
    DifficultyWay way;
    friend bool operator==(const DifficultyGraphChoice &, const DifficultyGraphChoice &) = default;
};

// The values of the one chart the difficulty panel shows: its table, from what was measured for the song list, and the
// graph of the chosen way of playing, measured when it is chosen and not kept. Its thread reads and measures beside the
// one that measures the list, so neither waits for the other; it starts with the first chart shown and sleeps between
// requests. Only the newest request counts: a graph chosen before is given up. Only the main thread calls this and no
// call waits, but closing the game waits until a graph being measured ends (up to half a second for a chart of tens of
// thousands of notes).
class DifficultyDetails final
{
  public:
    // source outlives this.
    explicit DifficultyDetails(const ChartDifficulties &source) noexcept;
    ~DifficultyDetails();
    DifficultyDetails(const DifficultyDetails &) = delete;
    DifficultyDetails &operator=(const DifficultyDetails &) = delete;

    // Shows this chart, without a table until it has one: a chart not measured yet gets it when the list's measurement
    // is done with it.
    void Show(std::filesystem::path pattern, DifficultyKey key);
    // Shows no chart and gives up what is being read or measured.
    void Close() noexcept;
    // The graph to show, or none. The shown one goes; the same choice again changes nothing.
    void Choose(const std::optional<DifficultyGraphChoice> &graph);
    // Each frame while a chart is shown: takes what is done.
    void Poll();

    // Null while there is none. They live until the next call that changes this.
    [[nodiscard]] const DifficultyTable *Table() const noexcept { return table_ ? &*table_ : nullptr; }
    [[nodiscard]] const DifficultyGraph *Graph() const noexcept { return graph_ ? &*graph_ : nullptr; }
    // Changes with the table and the graph, for who draws them.
    [[nodiscard]] std::uint64_t Revision() const noexcept { return revision_; }
    [[nodiscard]] const DifficultyRules &Rules() const noexcept { return source_.Rules(); }

  private:
    struct Chart
    {
        std::filesystem::path pattern;
        DifficultyKey key;
    };
    struct State;
    // Asks for the table once the chart has a value.
    void FollowTable();
    [[nodiscard]] State &Worker();

    const ChartDifficulties &source_;
    std::optional<Chart> chart_;
    std::optional<DifficultyGraphChoice> choice_;
    std::optional<DifficultyTable> table_;
    std::optional<DifficultyGraph> graph_;
    bool tableAsked_{};
    std::uint64_t revision_{};
    // Null until the first request; behind a pointer so it never moves under its thread.
    std::unique_ptr<State> state_;
};
