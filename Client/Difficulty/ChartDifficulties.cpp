#include "Difficulty/ChartDifficulties.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <set>
#include <stop_token>
#include <thread>
#include <tuple>
#include <utility>

struct ChartDifficulties::State
{
    struct Waiting
    {
        DifficultyChart chart;
        std::size_t interruptions{};

        // The place in the queue (see the class).
        [[nodiscard]] auto Order() const noexcept { return std::pair{interruptions != 1, chart.noteCount}; }
    };

    State(std::optional<std::filesystem::path> database, DifficultyRules measuring) : rules(std::move(measuring))
    {
        if (database)
            store.emplace(std::move(*database), rules.Text());
        reading = store.has_value();
        thread = std::jthread([this](const std::stop_token stop) { Run(stop); });
    }

    // The next functions are called with the mutex held.
    [[nodiscard]] std::vector<Waiting>::iterator FindWaiting(const DifficultyKey &key)
    {
        return std::ranges::find(waiting, key, [](const Waiting &entry) -> const DifficultyKey & { return entry.chart.key; });
    }
    void Insert(Waiting entry)
    {
        const auto place = std::ranges::upper_bound(waiting, entry.Order(), {}, &Waiting::Order);
        waiting.insert(place, std::move(entry));
    }
    // Gives up the running measurement when the chosen chart waits for it.
    void PreferChosen()
    {
        const bool yields = running && givenUp < MaximumGivenUp;
        if (yields && chosen && FindWaiting(*chosen) != waiting.end())
            static_cast<void>(measurement.request_stop());
    }
    [[nodiscard]] bool HasWork() const noexcept
    {
        return active && (reading || !waiting.empty());
    }
    [[nodiscard]] Waiting Take()
    {
        auto next = chosen ? FindWaiting(*chosen) : waiting.end();
        if (next == waiting.end())
            next = waiting.begin();
        auto taken = std::move(*next);
        waiting.erase(next);
        running = taken.chart.key;
        givenUp = taken.interruptions;
        measurement = std::stop_source{};
        return taken;
    }
    void Publish(StoredDifficulty value)
    {
        measured.insert(value.key);
        published.push_back(std::move(value));
        news.store(true, std::memory_order_release);
    }
    void Tell(std::string why)
    {
        if (why == told)
            return;
        told = why;
        problem = std::move(why);
        news.store(true, std::memory_order_release);
    }
    void Settle()
    {
        settled = true;
        news.store(true, std::memory_order_release);
    }

    void Run(const std::stop_token stop)
    {
        while (true)
        {
            std::unique_lock lock(mutex);
            static_cast<void>(wake.wait(lock, stop, [this] { return HasWork(); }));
            if (stop.stop_requested())
                return;
            if (reading)
            {
                lock.unlock();
                ReadStored();
                continue;
            }
            auto next = Take();
            const auto stopped = measurement.get_token();
            lock.unlock();
            Finish(std::move(next), stopped);
        }
    }
    // Reads the stored values once. While the file cannot be read (another program holds it), the charts are measured
    // without it and it is tried again with every save.
    void ReadStored()
    {
        auto loaded = store->Load();
        const std::scoped_lock lock(mutex);
        reading = false;
        if (auto *const why = std::get_if<std::string>(&loaded))
        {
            unread = true;
            Tell(std::move(*why));
            return;
        }
        unread = false;
        for (auto &value : std::get<std::vector<StoredDifficulty>>(loaded))
            Publish(std::move(value));
        std::erase_if(waiting, [this](const Waiting &entry) { return measured.contains(entry.chart.key); });
        Settle();
    }
    void Finish(Waiting taken, const std::stop_token &stopped)
    {
        const auto result = rules.MeasureFile(taken.chart.pattern, taken.chart.key.chartHash, stopped);
        const auto *const values = std::get_if<DifficultyValues>(&result);
        {
            const std::scoped_lock lock(mutex);
            running.reset();
            if (std::holds_alternative<DifficultyStopped>(result))
            {
                ++taken.interruptions;
                Insert(std::move(taken));
                return;
            }
            if (values != nullptr)
            {
                Publish({taken.chart.key, values->difficulty});
                unsaved.push_back({{std::move(taken.chart.key), values->difficulty}, values->table});
            }
            if (waiting.empty())
                Settle();
        }
        if (values != nullptr)
            Save();
    }
    // Saves the new value with the ones a save before it could not keep. Without a store all of them stay unsaved.
    void Save()
    {
        if (!store)
            return;
        auto why = store->Save(unsaved); // Without the mutex: only this thread changes the list.
        const std::scoped_lock lock(mutex);
        if (why)
        {
            Tell(std::move(*why));
            return;
        }
        unsaved.clear();
        reading = unread;
    }

    const DifficultyRules rules;
    std::optional<DifficultyStore> store; // Any thread may read a table from it.
    // Changed on the thread only and with the mutex held, so the thread reads it without and the others with it.
    std::vector<DifficultyRecord> unsaved;

    std::mutex mutex;
    std::condition_variable_any wake;
    // Guarded by mutex.
    bool active{};
    bool reading{}; // The stored values are to be read next.
    bool unread{};  // Reading them failed.
    std::vector<Waiting> waiting; // In Order.
    std::optional<DifficultyKey> chosen;
    std::optional<DifficultyKey> running;
    std::size_t givenUp{}; // How often the running chart was stopped before.
    std::stop_source measurement{std::nostopstate}; // The running measurement's.
    std::set<DifficultyKey> measured;               // Every chart with a value.
    std::vector<StoredDifficulty> published;        // Values Poll has not taken yet.
    bool settled{};
    std::optional<std::string> problem;
    std::string told; // The last problem.
    // Set with anything for Poll, so a frame without news takes no lock.
    std::atomic<bool> news{};
    // Last, so it stops and joins before what it uses is destroyed.
    std::jthread thread;
};

ChartDifficulties::ChartDifficulties(std::optional<std::filesystem::path> database, DifficultyRules rules)
    : state_(std::make_unique<State>(std::move(database), std::move(rules)))
{
}

ChartDifficulties::~ChartDifficulties()
{
    Stop();
}

void ChartDifficulties::Start()
{
    {
        const std::scoped_lock lock(state_->mutex);
        state_->active = true;
    }
    state_->wake.notify_one();
}

void ChartDifficulties::Stop() noexcept
{
    const std::scoped_lock lock(state_->mutex);
    state_->active = false;
    static_cast<void>(state_->measurement.request_stop());
}

void ChartDifficulties::SetCharts(std::vector<DifficultyChart> charts)
{
    std::ranges::sort(charts, {}, [](const DifficultyChart &chart) { return std::tie(chart.noteCount, chart.key); });
    {
        const std::scoped_lock lock(state_->mutex);
        const auto before = std::exchange(state_->waiting, {});
        std::map<DifficultyKey, std::size_t> interruptions;
        for (const auto &entry : before)
            if (entry.interruptions > 0)
                interruptions.emplace(entry.chart.key, entry.interruptions);
        state_->waiting.reserve(charts.size());
        for (auto &chart : charts)
        {
            // Copies of one chart file share a key, and so a value. They have the same notes and stand together.
            const bool copy = !state_->waiting.empty() && state_->waiting.back().chart.key == chart.key;
            if (copy || state_->measured.contains(chart.key) || state_->running == chart.key)
                continue;
            const auto found = interruptions.find(chart.key);
            state_->waiting.push_back({std::move(chart), found != interruptions.end() ? found->second : 0});
        }
        std::ranges::stable_sort(state_->waiting, {}, &State::Waiting::Order);
        state_->PreferChosen();
    }
    state_->wake.notify_one();
}

void ChartDifficulties::Choose(const std::optional<DifficultyKey> &chart, const double deltaSeconds)
{
    const bool rested = restedSeconds_ >= ChoiceRestSeconds;
    if (chart != resting_)
    {
        resting_ = chart;
        restedSeconds_ = 0;
        return;
    }
    if (rested)
        return;
    restedSeconds_ += deltaSeconds;
    if (restedSeconds_ < ChoiceRestSeconds)
        return;
    const std::scoped_lock lock(state_->mutex);
    state_->chosen = resting_;
    state_->PreferChosen();
}

ChartDifficulties::News ChartDifficulties::Poll()
{
    if (!state_->news.exchange(false, std::memory_order_acq_rel))
        return {};
    std::vector<StoredDifficulty> published;
    News news;
    {
        const std::scoped_lock lock(state_->mutex);
        published.swap(state_->published);
        news.settled = std::exchange(state_->settled, false);
        news.problem = std::exchange(state_->problem, std::nullopt);
    }
    for (auto &value : published)
    {
        news.charts.insert(value.key.chartHash);
        values_.insert_or_assign(std::move(value.key), value.difficulty);
    }
    return news;
}

std::optional<DifficultyKey> ChartDifficulties::Measuring() const
{
    const std::scoped_lock lock(state_->mutex);
    return state_->running;
}

const ChartDifficulty *ChartDifficulties::Find(const DifficultyKey &key) const
{
    const auto found = values_.find(key);
    return found != values_.end() ? &found->second : nullptr;
}

std::optional<DifficultyTable> ChartDifficulties::UnsavedTable(const DifficultyKey &key) const
{
    const std::scoped_lock lock(state_->mutex);
    const auto found = std::ranges::find(state_->unsaved, key,
                                         [](const DifficultyRecord &record) -> const DifficultyKey & { return record.value.key; });
    return found != state_->unsaved.end() ? std::optional{found->table} : std::nullopt;
}

std::variant<std::optional<DifficultyTable>, std::string> ChartDifficulties::LoadTable(const DifficultyKey &key) const
{
    if (!state_->store)
        return std::optional<DifficultyTable>{};
    return state_->store->LoadTable(key);
}

const DifficultyRules &ChartDifficulties::Rules() const noexcept
{
    return state_->rules;
}
