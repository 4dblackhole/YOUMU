#include "Difficulty/DifficultyDetails.h"
#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <thread>
#include <utility>
#include <variant>

struct DifficultyDetails::State
{
    struct GraphRequest
    {
        Chart chart;
        DifficultyGraphChoice choice;
    };

    explicit State(const ChartDifficulties &from)
        : source(from), thread([this](const std::stop_token stop) { Run(stop); })
    {
    }
    ~State() { Drop(); }
    State(const State &) = delete;
    State &operator=(const State &) = delete;

    void AskTable(DifficultyKey key)
    {
        {
            const std::scoped_lock lock(mutex);
            tableAsked = std::move(key);
        }
        wake.notify_one();
    }
    // In place of a graph asked for before.
    void AskGraph(GraphRequest request)
    {
        {
            const std::scoped_lock lock(mutex);
            DropGraph();
            graphAsked = std::move(request);
        }
        wake.notify_one();
    }
    void Drop()
    {
        const std::scoped_lock lock(mutex);
        tableAsked.reset();
        table.reset();
        ++tableTurn;
        DropGraph();
    }
    // With the mutex held: nothing asked for, being measured or done is taken any more.
    void DropGraph()
    {
        graphAsked.reset();
        graph.reset();
        static_cast<void>(measurement.request_stop());
    }

    void Run(const std::stop_token stop)
    {
        while (true)
        {
            std::unique_lock lock(mutex);
            static_cast<void>(wake.wait(lock, stop, [this] { return tableAsked || graphAsked; }));
            if (stop.stop_requested())
                return;
            if (auto key = std::exchange(tableAsked, std::nullopt))
                ReadTable(std::move(lock), *key);
            else if (auto request = std::exchange(graphAsked, std::nullopt))
                MeasureGraph(std::move(lock), *request);
        }
    }
    void ReadTable(std::unique_lock<std::mutex> lock, const DifficultyKey &key)
    {
        const auto turn = tableTurn;
        lock.unlock();
        auto loaded = source.LoadTable(key);
        auto *const found = std::get_if<std::optional<DifficultyTable>>(&loaded);
        lock.lock();
        if (turn == tableTurn && found != nullptr)
            table = std::move(*found);
    }
    void MeasureGraph(std::unique_lock<std::mutex> lock, const GraphRequest &request)
    {
        measurement = std::stop_source{};
        const auto stopped = measurement.get_token();
        lock.unlock();
        const auto &[chart, choice] = request;
        auto measured = source.Rules().MeasureGraph(chart.pattern, chart.key.chartHash, choice.style, choice.way, stopped);
        lock.lock();
        if (!stopped.stop_requested())
            graph = std::move(measured);
    }

    const ChartDifficulties &source;
    std::mutex mutex;
    std::condition_variable_any wake;
    // Guarded by mutex.
    std::optional<DifficultyKey> tableAsked;
    std::optional<GraphRequest> graphAsked;
    std::uint64_t tableTurn{}; // A read of an earlier turn is not taken.
    std::stop_source measurement{std::nostopstate}; // The running graph's.
    std::optional<DifficultyTable> table;           // Done and not taken yet.
    std::optional<DifficultyGraph> graph;
    // Last, so it stops and joins before what it uses is destroyed.
    std::jthread thread;
};

DifficultyDetails::DifficultyDetails(const ChartDifficulties &source) noexcept : source_(source)
{
}

DifficultyDetails::~DifficultyDetails() = default;

DifficultyDetails::State &DifficultyDetails::Worker()
{
    if (!state_)
        state_ = std::make_unique<State>(source_);
    return *state_;
}

void DifficultyDetails::Show(std::filesystem::path pattern, DifficultyKey key)
{
    Close();
    chart_.emplace(std::move(pattern), std::move(key));
    FollowTable();
}

void DifficultyDetails::Close() noexcept
{
    if (state_)
        state_->Drop();
    chart_.reset();
    choice_.reset();
    table_.reset();
    graph_.reset();
    tableAsked_ = false;
    ++revision_;
}

void DifficultyDetails::Choose(const std::optional<DifficultyGraphChoice> &graph)
{
    if (!chart_ || graph == choice_)
        return;
    choice_ = graph;
    graph_.reset();
    ++revision_;
    if (choice_)
        Worker().AskGraph({*chart_, *choice_});
    else if (state_)
    {
        const std::scoped_lock lock(state_->mutex);
        state_->DropGraph();
    }
}

void DifficultyDetails::FollowTable()
{
    if (tableAsked_ || source_.Find(chart_->key) == nullptr)
        return;
    tableAsked_ = true;
    table_ = source_.UnsavedTable(chart_->key);
    if (table_)
        ++revision_;
    else
        Worker().AskTable(chart_->key);
}

void DifficultyDetails::Poll()
{
    if (!chart_)
        return;
    FollowTable();
    if (!state_)
        return;
    const std::scoped_lock lock(state_->mutex);
    if (state_->table)
    {
        table_ = std::exchange(state_->table, std::nullopt);
        ++revision_;
    }
    if (state_->graph)
    {
        graph_ = std::exchange(state_->graph, std::nullopt);
        ++revision_;
    }
}
