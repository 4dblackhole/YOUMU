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
        DifficultyRate rate{};
        DifficultyGraphChoice choice;
    };
    struct TableRequest
    {
        DifficultyKey key;
        DifficultyRate rate{};
        RateConversion conversion;
    };

    explicit State(const ChartDifficulties &from)
        : source(from), thread([this](const std::stop_token stop) { Run(stop); })
    {
    }
    ~State() { Drop(); }
    State(const State &) = delete;
    State &operator=(const State &) = delete;

    // In place of a table asked for before.
    void AskTable(TableRequest request)
    {
        {
            const std::scoped_lock lock(mutex);
            table.reset();
            ++tableTurn;
            tableAsked = std::move(request);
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
            if (auto wanted = std::exchange(tableAsked, std::nullopt))
                ReadTable(std::move(lock), *wanted);
            else if (auto request = std::exchange(graphAsked, std::nullopt))
                MeasureGraph(std::move(lock), *request);
        }
    }
    void ReadTable(std::unique_lock<std::mutex> lock, const TableRequest &request)
    {
        const auto turn = tableTurn;
        lock.unlock();
        auto loaded = source.LoadTable(request.key, request.rate);
        auto *const found = std::get_if<std::optional<DifficultyTable>>(&loaded);
        const bool read = found != nullptr && found->has_value();
        if (read)
            request.conversion.Convert(**found);
        lock.lock();
        if (turn == tableTurn && read)
            table = RatedTable{std::move(**found), request.rate};
    }
    void MeasureGraph(std::unique_lock<std::mutex> lock, const GraphRequest &request)
    {
        measurement = std::stop_source{};
        const auto stopped = measurement.get_token();
        lock.unlock();
        const auto &[chart, rate, choice] = request;
        const auto &rules = source.Rules();
        auto measured = rules.MeasureGraph(chart.pattern, chart.key.chartHash, rate, choice.style, choice.way, stopped);
        if (measured)
            rules.ConversionTo(chart.multiplier, rate).Convert(*measured);
        lock.lock();
        if (!stopped.stop_requested())
            graph = std::move(measured);
    }

    const ChartDifficulties &source; // style-allow(reference-member): ClientLogic: no engine dependency
    std::mutex mutex;
    std::condition_variable_any wake;
    // Guarded by mutex.
    std::optional<TableRequest> tableAsked;
    std::optional<GraphRequest> graphAsked;
    std::uint64_t tableTurn{}; // A read of an earlier turn is not taken.
    std::stop_source measurement{std::nostopstate}; // The running graph's.
    std::optional<RatedTable> table;                // Done and not taken yet.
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

void DifficultyDetails::Show(std::filesystem::path pattern, DifficultyKey key, const double multiplier)
{
    Close();
    chart_.emplace(std::move(pattern), std::move(key), multiplier);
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
    asked_.reset();
    ++revision_;
}

void DifficultyDetails::Choose(const std::optional<DifficultyGraphChoice> &graph)
{
    if (!chart_ || graph == choice_)
        return;
    choice_ = graph;
    AskGraph();
}

void DifficultyDetails::AskGraph()
{
    graph_.reset();
    ++revision_;
    if (choice_ && table_)
        Worker().AskGraph({*chart_, table_->rate, *choice_});
    else if (state_)
    {
        const std::scoped_lock lock(state_->mutex);
        state_->DropGraph();
    }
}

void DifficultyDetails::FollowTable()
{
    const auto *const value = source_.Find(chart_->key);
    if (value == nullptr || asked_ == value->rate)
        return;
    asked_ = value->rate;
    const auto conversion = Rules().ConversionTo(chart_->multiplier, value->rate);
    if (auto unsaved = source_.UnsavedTable(chart_->key, value->rate))
    {
        conversion.Convert(*unsaved);
        TakeTable({std::move(*unsaved), value->rate});
    }
    else
        Worker().AskTable({chart_->key, value->rate, conversion});
}

void DifficultyDetails::TakeTable(RatedTable table)
{
    table_ = std::move(table);
    AskGraph();
}

void DifficultyDetails::Poll()
{
    if (!chart_)
        return;
    FollowTable();
    if (!state_)
        return;
    std::optional<RatedTable> table;
    {
        const std::scoped_lock lock(state_->mutex);
        table = std::exchange(state_->table, std::nullopt);
        if (state_->graph)
        {
            graph_ = std::exchange(state_->graph, std::nullopt);
            ++revision_;
        }
    }
    if (table)
        TakeTable(std::move(*table));
}
