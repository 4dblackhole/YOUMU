#include "Records/RecordWriter.h"
#include "GameLog/GameLog.h"
#include "PhantomCore.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string_view>
#include <thread>

// The queue and the thread that serves it. The thread borrows this state, which RecordWriter keeps behind a
// unique_ptr until it is joined, so it never moves under the thread.
struct RecordWriter::State
{
    struct Job
    {
        std::filesystem::path database;
        PlayRecord record;
        // Shared with the Scene that queued the save: either may go first, the Scene by leaving, this by finishing.
        std::shared_ptr<RecordSave> status;
    };

    // Waits for a job; false once closing and nothing is left, so every queued save runs before the thread ends.
    // The save taken before has ended by now.
    bool WaitAndPop(Job &job)
    {
        std::unique_lock lock(mutex);
        saving = false;
        if (jobs.empty())
            idle.notify_all();
        wake.wait(lock, [this] { return closing || !jobs.empty(); });
        if (jobs.empty())
            return false;
        job = std::move(jobs.front());
        jobs.pop_front();
        saving = true;
        return true;
    }
    // Starts the log's line about a save that kept no record.
    static constexpr std::string_view NotSaved = "record not saved: ";
    static void Save(Job &job) noexcept
    {
        PhantomCore::BackgroundWork work("save record");
        try
        {
            // The store returns its own failures (an inconsistent record, a database error).
            auto saved = PlayRecordStore(job.database).Save(job.record);
            if (auto *error = std::get_if<std::string>(&saved))
            {
                work.Failed();
                game_log::Write(NotSaved, *error);
                job.status->error_ = std::move(*error);
            }
            else
                job.status->recordId_ = std::get<std::int64_t>(saved);
        }
        catch (const std::exception &error) // style-allow(catch): the writer thread's boundary; running out of memory must not end the thread and its queued saves.
        {
            work.Failed();
            game_log::Write(NotSaved, error.what());
            try { job.status->error_ = error.what(); }
            catch (...) { /* Without room for the text the save still reports that it ended. */ } // style-allow(catch): no memory for the text; the save still reports that it ended.
        }
        job.status->finished_.store(true, std::memory_order_release);
    }
    void Run() noexcept
    {
        Job job;
        while (WaitAndPop(job))
            Save(job);
    }

    std::mutex mutex;
    // wake: a job was queued or the writer closes. idle: nothing is queued and no save is running.
    std::condition_variable wake, idle;
    std::deque<Job> jobs;
    bool closing{};
    // The thread took a job that has not ended yet.
    bool saving{};
    // Last, so the thread is joined before the queue it reads is destroyed.
    std::thread thread;
};

RecordWriter::RecordWriter() : state_(std::make_unique<State>())
{
    state_->thread = std::thread([state = state_.get()] { state->Run(); });
}

RecordWriter::~RecordWriter()
{
    {
        std::scoped_lock lock(state_->mutex);
        state_->closing = true;
    }
    state_->wake.notify_all();
    if (state_->thread.joinable())
        state_->thread.join();
}

bool RecordWriter::WaitForQueued(const std::chrono::milliseconds limit)
{
    std::unique_lock lock(state_->mutex);
    return state_->idle.wait_for(lock, limit, [this] { return state_->jobs.empty() && !state_->saving; });
}

std::shared_ptr<const RecordSave> RecordWriter::Enqueue(std::filesystem::path database, PlayRecord record)
{
    auto status = std::make_shared<RecordSave>();
    {
        std::scoped_lock lock(state_->mutex);
        state_->jobs.push_back({std::move(database), std::move(record), status});
    }
    state_->wake.notify_one();
    return status;
}
