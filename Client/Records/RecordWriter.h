#pragma once
#include "PhantomCore.h"

#include "Records/PlayRecordStore.h"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

// How one queued record save ended. The writer fills it on its thread; the Scene that queued the save reads it.
class RecordSave final
{
  public:
    // True once the save has ended, whether it kept the record or not.
    [[nodiscard]] bool Finished() const noexcept
    {
        return finished_.load(std::memory_order_acquire);
    }
    // Why the save failed; none when it kept the record. Read only after Finished.
    [[nodiscard]] const std::optional<std::string> &Error() const noexcept
    {
        return error_;
    }
    // The id the record is stored under (PlayRecordStore::Save); none when the save failed. Read only after Finished.
    [[nodiscard]] std::optional<std::int64_t> RecordId() const noexcept
    {
        return recordId_;
    }

  private:
    friend class RecordWriter;
    std::optional<std::string> error_;
    std::optional<std::int64_t> recordId_;
    std::atomic<bool> finished_{};
};

// Saves play records on one worker thread, so leaving the result screen never waits for SQLite. The game client
// (YOUMUGame) owns one for the process as a value member and lends it to each result Scene, which is destroyed
// before it. A record is never dropped: destruction takes no new saves, finishes every queued one and then joins.
// That wait is bounded by the store's busy timeout per queued save.
class RecordWriter final
{
  public:
    RecordWriter();
    ~RecordWriter();
    RecordWriter(const RecordWriter &) = delete;
    RecordWriter &operator=(const RecordWriter &) = delete;

    // Queues one save into database. The caller may keep the returned status to show the outcome; dropping it does
    // not cancel the save. The writer logs why a save failed, so a failure after its screen is gone leaves a trace.
    [[nodiscard]] std::shared_ptr<const RecordSave> Enqueue(std::filesystem::path database, PlayRecord record);
    // Waits until every save queued so far has ended, for at most limit. False when some were still left then: they
    // go on, and a later wait or the destructor sees them through.
    [[nodiscard]] bool WaitForQueued(std::chrono::milliseconds limit);

  private:
    struct State;
    std::unique_ptr<State> state_;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};
