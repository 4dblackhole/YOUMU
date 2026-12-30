#include "Difficulty/ChartDifficulties.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <iterator>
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
    [[nodiscard]] static bool SameMeasurement(const DifficultyChart &one, const DifficultyChart &other) noexcept
    {
        return one.rate == other.rate && one.key == other.key;
    }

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
        if (yields && chosen && Waits(*chosen))
            static_cast<void>(work.request_stop());
    }
    // In the list the thread works on, or in the one it takes next.
    [[nodiscard]] bool Waits(const DifficultyKey &key) const
    {
        const auto isKey = [&key](const DifficultyChart &chart) { return chart.key == key; };
        return asked ? std::ranges::any_of(*asked, isKey) : std::ranges::any_of(waiting, isKey, &Waiting::chart);
    }
    [[nodiscard]] bool HasWork() const noexcept
    {
        const bool listed = asked || !waiting.empty();
        return active && (reading || listed);
    }
    // Takes the list asked for in place of the one before. The mutex is let go for the sorting.
    void Arrange(std::unique_lock<std::mutex> &lock)
    {
        auto charts = std::move(*asked);
        asked.reset();
        const auto before = std::exchange(waiting, {});
        seeking = !charts.empty();
        const auto turnTaken = turn;
        lock.unlock();
        std::map<DifficultyKey, const Waiting *> interrupted;
        for (const auto &entry : before)
            if (entry.interruptions > 0)
                interrupted.emplace(entry.chart.key, &entry);
        std::ranges::sort(charts, {}, [](const DifficultyChart &chart) { return std::tie(chart.noteCount, chart.key); });
        std::vector<Waiting> arranged;
        arranged.reserve(charts.size());
        for (auto &chart : charts)
        {
            // Copies of one chart file share a key, and so a value. They have the same notes and stand together.
            if (!arranged.empty() && arranged.back().chart.key == chart.key)
                continue;
            const auto found = interrupted.find(chart.key);
            const bool again = found != interrupted.end() && SameMeasurement(found->second->chart, chart);
            arranged.push_back({std::move(chart), again ? found->second->interruptions : 0});
        }
        std::ranges::stable_sort(arranged, {}, &Waiting::Order);
        lock.lock();
        // Another list asked for meanwhile replaces this one, and keeps count of what was interrupted.
        waiting = turn == turnTaken ? std::move(arranged) : before;
    }
    [[nodiscard]] Waiting Take()
    {
        auto next = chosen ? FindWaiting(*chosen) : waiting.end();
        if (next == waiting.end())
            next = waiting.begin();
        auto taken = std::move(*next);
        waiting.erase(next);
        running = taken.chart;
        givenUp = taken.interruptions;
        work = std::stop_source{};
        return taken;
    }
    void Publish(StoredDifficulty value)
    {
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
            // The list first: the first reading then says what of it is stored.
            if (asked)
            {
                Arrange(lock);
                continue;
            }
            if (reading)
            {
                lock.unlock();
                ReadStored();
                continue;
            }
            if (seeking && !waiting.empty())
            {
                Seek(std::move(lock));
                continue;
            }
            auto next = Take();
            const auto stopped = work.get_token();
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
        auto &values = std::get<std::vector<StoredDifficulty>>(loaded);
        std::set<DifficultyKey> kept;
        for (const auto &value : values)
            kept.insert(value.key);
        for (auto &entry : waiting)
            if (!entry.chart.known && kept.contains(entry.chart.key))
                entry.chart.known = DifficultyRate{};
        std::erase_if(waiting, [&kept](const Waiting &entry) {
            return entry.chart.rate.IsOriginal() && kept.contains(entry.chart.key);
        });
        stored.assign(std::make_move_iterator(values.begin()), std::make_move_iterator(values.end()));
        news.store(true, std::memory_order_release);
        Settle();
    }
    // Looks for values nearer to what is asked for than the ones the list has, in the file and among the unsaved ones. The
    // charts it finds at their rate need no measurement.
    void Seek(std::unique_lock<std::mutex> lock)
    {
        seeking = false;
        work = std::stop_source{};
        const auto stopped = work.get_token();
        const auto searched = turn;
        const bool fileFails = unread;
        std::vector<DifficultyRequest> requests;
        requests.reserve(waiting.size());
        for (const auto &entry : waiting)
            requests.push_back({entry.chart.key, entry.chart.rate, entry.chart.known});
        lock.unlock();
        // A file that could not be read is tried again with the next save, not for every list.
        auto loaded = store && !fileFails ? store->LoadNearest(requests, stopped) : DifficultyStore::Loaded{};
        auto *const why = std::get_if<std::string>(&loaded);
        auto found = why == nullptr ? std::move(std::get<std::vector<StoredDifficulty>>(loaded)) : std::vector<StoredDifficulty>{};
        AddUnsaved(requests, found);
        lock.lock();
        if (why != nullptr)
        {
            unread = true;
            Tell(std::move(*why));
        }
        // Another list was asked for meanwhile; its own search comes next.
        if (turn != searched || stopped.stop_requested())
        {
            seeking = true;
            return;
        }
        const bool any = !found.empty();
        std::map<DifficultyKey, DifficultyRate> rates;
        for (auto &value : found)
        {
            rates.emplace(value.key, value.rate);
            Publish(std::move(value));
        }
        for (auto &entry : waiting)
            if (const auto had = rates.find(entry.chart.key); had != rates.end())
                entry.chart.known = had->second;
        std::erase_if(waiting, [](const Waiting &entry) { return entry.chart.known == entry.chart.rate; });
        if (any)
            Settle();
    }
    // The unsaved values that are nearer than what was found and known. Without the mutex: only this thread changes them.
    void AddUnsaved(const std::vector<DifficultyRequest> &requests, std::vector<StoredDifficulty> &found) const
    {
        if (unsaved.empty())
            return;
        std::map<DifficultyKey, std::pair<DifficultyRate, std::optional<DifficultyRate>>> best;
        for (const auto &request : requests)
            best.emplace(request.key, std::pair{request.wanted, request.known});
        for (const auto &value : found)
            best.at(value.key).second = value.rate;
        for (const auto &record : unsaved)
        {
            const auto request = best.find(record.key);
            if (request == best.end())
                continue;
            auto &[wanted, nearest] = request->second;
            if (nearest && !record.rate.IsNearer(wanted, *nearest))
                continue;
            nearest = record.rate;
            std::erase_if(found, [&record](const StoredDifficulty &value) { return value.key == record.key; });
            found.push_back({record.key, ListedStylesOf(record.values.table), record.rate});
        }
    }
    void Finish(Waiting taken, const std::stop_token &stopped)
    {
        const auto &chart = taken.chart;
        const auto result = rules.MeasureFile(chart.pattern, chart.key.chartHash, chart.rate, stopped);
        const auto *const values = std::get_if<DifficultyValues>(&result);
        {
            const std::scoped_lock lock(mutex);
            // SetCharts takes the running chart away when nobody asks for it any more.
            const bool wanted = running.has_value();
            running.reset();
            if (std::holds_alternative<DifficultyStopped>(result))
            {
                ++taken.interruptions;
                if (wanted)
                    Insert(std::move(taken));
                return;
            }
            if (values != nullptr)
            {
                if (wanted)
                    Publish({chart.key, ListedStylesOf(values->table), chart.rate});
                unsaved.push_back({chart.key, *values, chart.rate});
            }
            if (wanted && waiting.empty() && !asked)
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
        // The file can be written again: what could not be read before is tried anew. A search asked for meanwhile stays.
        if (unread)
            reading = seeking = true;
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
    bool seeking{}; // The values for the waiting charts are to be looked for next.
    std::optional<std::vector<DifficultyChart>> asked; // The newest list, as it came; the thread takes it next.
    std::vector<Waiting> waiting; // In Order.
    std::uint64_t turn{}; // Counts SetCharts.
    std::optional<DifficultyKey> chosen;
    std::optional<DifficultyChart> running;
    std::size_t givenUp{}; // How often the running chart was stopped before.
    std::stop_source work{std::nostopstate}; // The running measurement's or search's.
    // Values Poll has not taken yet: the first reading's, and then the ones for the charts asked for.
    std::deque<StoredDifficulty> stored, published;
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
    static_cast<void>(state_->work.request_stop());
}

void ChartDifficulties::SetCharts(std::vector<DifficultyChart> charts)
{
    {
        const std::scoped_lock lock(state_->mutex);
        // What was found or measured for the list before is of its rates. The thread looks for it again where it is asked for.
        state_->published.clear();
        ++state_->turn;
        state_->asked = std::move(charts);
        const bool runs = state_->running && std::ranges::any_of(*state_->asked, [this](const DifficultyChart &chart) {
                              return State::SameMeasurement(*state_->running, chart);
                          });
        if (!runs)
        {
            state_->running.reset();
            static_cast<void>(state_->work.request_stop());
        }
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
    std::vector<StoredDifficulty> stored, published;
    News news;
    {
        const std::scoped_lock lock(state_->mutex);
        const auto take = [&](std::deque<StoredDifficulty> &from, std::vector<StoredDifficulty> &to) {
            for (; !from.empty() && stored.size() + published.size() < MaximumTaken; from.pop_front())
                to.push_back(std::move(from.front()));
        };
        take(state_->stored, stored);
        take(state_->published, published);
        news.problem = std::exchange(state_->problem, std::nullopt);
        if (state_->stored.empty() && state_->published.empty())
            news.settled = std::exchange(state_->settled, false);
        else
            state_->news.store(true, std::memory_order_release);
    }
    // The first reading knows nothing of the rates asked for: what the list has already stays.
    for (auto &value : stored)
        if (const auto [kept, isNew] = values_.try_emplace(std::move(value.key), value.rate, std::move(value.styles)); isNew)
            news.charts.insert(kept->first.chartHash);
    for (auto &value : published)
    {
        const auto [kept, isNew] = values_.try_emplace(std::move(value.key), value.rate, std::move(value.styles));
        if (!isNew && kept->second.rate == value.rate)
            continue; // Looked for again, and the same.
        if (!isNew)
            kept->second = {value.rate, std::move(value.styles)};
        news.charts.insert(kept->first.chartHash);
    }
    return news;
}

std::optional<DifficultyKey> ChartDifficulties::Measuring() const
{
    const std::scoped_lock lock(state_->mutex);
    return state_->running ? std::optional{state_->running->key} : std::nullopt;
}

const ListedDifficulty *ChartDifficulties::Find(const DifficultyKey &key) const
{
    const auto found = values_.find(key);
    return found != values_.end() ? &found->second : nullptr;
}

std::optional<DifficultyTable> ChartDifficulties::UnsavedTable(const DifficultyKey &key, const DifficultyRate rate) const
{
    const std::scoped_lock lock(state_->mutex);
    const auto found = std::ranges::find_if(state_->unsaved, [&](const DifficultyRecord &record) {
        return record.rate == rate && record.key == key;
    });
    return found != state_->unsaved.end() ? std::optional{found->values.table} : std::nullopt;
}

std::variant<std::optional<DifficultyTable>, std::string> ChartDifficulties::LoadTable(const DifficultyKey &key,
                                                                                       const DifficultyRate rate) const
{
    if (!state_->store)
        return std::optional<DifficultyTable>{};
    return state_->store->LoadTable(key, rate);
}

const DifficultyRules &ChartDifficulties::Rules() const noexcept
{
    return state_->rules;
}
