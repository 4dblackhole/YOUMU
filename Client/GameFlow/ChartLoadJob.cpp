#include "GameFlow/ChartLoadJob.h"

#include "Contract/ContractFailure.h"
#include <array>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

// The queue and the threads that serve it. The threads borrow this state, which the owner keeps behind a
// unique_ptr until they are joined, so it never moves under them.
struct ChartLoadWorkers::State
{
    struct Operation
    {
        std::stop_token cancellation;
        std::function<void(std::stop_token)> execute;
    };

    bool WaitAndPop(std::stop_token stop, Operation& operation)
    {
        std::unique_lock lock(mutex);
        static_cast<void>(wake.wait(lock, stop, [this] { return !operations.empty(); }));
        if (operations.empty())
            return false;
        operation = std::move(operations.front());
        operations.pop_front();
        return true;
    }
    void Run(std::stop_token stop)
    {
        for (;;)
        {
            Operation operation;
            if (!WaitAndPop(stop, operation))
                return;
            // Canceled captures are released on a worker, outside the queue
            // lock. Shutdown drains queued ownership without starting work.
            if (stop.stop_requested() || operation.cancellation.stop_requested())
                continue;
            // The operation is a packaged_task (StartChartLoad), which keeps its error in the future instead of throwing.
            operation.execute(stop);
        }
    }

    std::mutex mutex;
    std::condition_variable_any wake;
    std::deque<Operation> operations;
    // Last, so the threads stop and join before the queue they read is destroyed.
    std::array<std::jthread, 2> workers;
};

ChartLoadWorkers::ChartLoadWorkers() : state_(std::make_unique<State>())
{
    for (auto& worker : state_->workers)
        worker = std::jthread([state = state_.get()](std::stop_token stop) { state->Run(stop); });
}

ChartLoadWorkers::~ChartLoadWorkers()
{
    for (auto& worker : state_->workers)
        static_cast<void>(worker.request_stop());
    state_->wake.notify_all();
    for (auto& worker : state_->workers)
        if (worker.joinable())
            worker.join();
}

void ChartLoadWorkers::Enqueue(std::stop_token cancellation, std::function<void(std::stop_token)> operation)
{
    if (!operation)
        FailContract("A chart load operation is required.");
    {
        const std::scoped_lock lock(state_->mutex);
        state_->operations.push_back({std::move(cancellation), std::move(operation)});
    }
    state_->wake.notify_one();
}
