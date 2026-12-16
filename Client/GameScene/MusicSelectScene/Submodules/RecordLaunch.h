#pragma once
#include "GameFlow/GameplayLaunchRequest.h"
#include "Mode/Results/IPlayResult.h"
#include "Records/PlayRecordStore.h"
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <variant>

// Opens a clicked record: its detail and replay load on a worker, and the launch Retry will repeat waits with it.
class RecordLaunch final
{
  public:
    struct Opened
    {
        GameplayLaunchRequest request;
        std::unique_ptr<IPlayResult> result;
        // The record itself, with its detail and its replay for the result screen's Replay.
        PlayRecord record;
    };
    // The opened record, or why it cannot be shown (UTF-8).
    using Finished = std::variant<Opened, std::string>;

    // Also true while a cancelled record is still being read: one record is read at a time.
    [[nodiscard]] bool Busy() const noexcept { return job_.valid(); }
    void Start(GameplayLaunchRequest request, std::filesystem::path database, PlayRecord record, std::string patternName);
    // The record is dropped when its worker finishes.
    void Cancel() noexcept { request_.reset(); }
    // Once, when the record was read and is still wanted. Never waits.
    [[nodiscard]] std::optional<Finished> Poll();

  private:
    struct Read
    {
        std::unique_ptr<IPlayResult> result; // Null when the record keeps none.
        PlayRecord record;
    };
    // The read record, or why its detail or replay could not be read (a database error, a damaged detail).
    std::future<std::variant<Read, std::string>> job_;
    std::optional<GameplayLaunchRequest> request_;
};
