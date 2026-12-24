#pragma once

#include "Parsing/LoadCancellation.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <functional>
#include <optional>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

// Runs read(0) .. read(count - 1) on threads of its own and gives the results back in that order to the one thread that
// owns it, so what the owner builds does not depend on the number of threads. A thread that is done takes the next item
// nobody has, so one slow item keeps only its own thread busy. With one thread (or one item) no thread is made and Next
// reads the item itself.
// The threads live as long as this object: its destructor waits for the items being read and drops the rest. `read` runs
// on several threads at once and must not change what it shares; it must not throw.
template <class Result> class OrderedReads final
{
  public:
    using Read = std::function<Result(std::size_t)>;

    OrderedReads(const std::size_t count, const std::size_t threads, Read read, std::stop_token stop)
        : read_(std::move(read)), stop_(std::move(stop)), slots_(count)
    {
        const std::size_t wanted = std::min(threads, count);
        if (wanted <= 1)
            return;
        threads_.reserve(wanted);
        for (std::size_t thread = 0; thread < wanted; ++thread)
            threads_.emplace_back([this] { Work(); });
    }
    ~OrderedReads() { abandoned_.store(true, std::memory_order_relaxed); }
    OrderedReads(const OrderedReads &) = delete;
    OrderedReads &operator=(const OrderedReads &) = delete;

    // The next item's result, after waiting for it; nothing after a stop and past the last item.
    [[nodiscard]] std::optional<Result> Next()
    {
        if (given_ == slots_.size() || ChartLoadStopped(stop_))
            return std::nullopt;
        const std::size_t item = given_++;
        if (threads_.empty())
            return read_(item);
        slots_[item].done.wait(false, std::memory_order_acquire);
        return std::exchange(slots_[item].result, std::nullopt);
    }

  private:
    struct Slot
    {
        std::atomic<bool> done{};
        std::optional<Result> result; // Written by its thread before done, then only the owner's.
    };

    // After a stop the items left are marked done without a result, so the owner never waits for one nobody reads.
    void Work()
    {
        for (std::size_t item = next_.fetch_add(1); item < slots_.size(); item = next_.fetch_add(1))
        {
            const bool stopped = ChartLoadStopped(stop_) || abandoned_.load(std::memory_order_relaxed);
            if (!stopped)
                slots_[item].result.emplace(read_(item));
            slots_[item].done.store(true, std::memory_order_release);
            slots_[item].done.notify_one();
        }
    }

    Read read_;
    std::stop_token stop_;
    std::vector<Slot> slots_;
    std::size_t given_{};
    std::atomic<std::size_t> next_{};
    std::atomic<bool> abandoned_{};
    // Last, so the threads join before anything they use goes.
    std::vector<std::jthread> threads_;
};
