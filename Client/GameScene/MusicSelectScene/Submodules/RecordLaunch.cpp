#include "RecordLaunch.h"
#include "PhantomCore.h"
#include <chrono>
#include <utility>

void RecordLaunch::Start(GameplayLaunchRequest request, std::filesystem::path database, PlayRecord record,
                         std::string patternName)
{
    request_ = std::move(request);
    // Retry repeats the recorded play: its options, Random seed included.
    request_->playOptions = record.options;
    job_ = std::async(std::launch::async,
                      [database = std::move(database), record = std::move(record), name = std::move(patternName)]() mutable
                      {
                          const PhantomCore::BackgroundWork work("open record");
                          const PlayRecordStore store(database);
                          auto detail = store.LoadDetail(record.id);
                          if (auto *problem = std::get_if<std::string>(&detail))
                              return std::variant<Read, std::string>{std::move(*problem)};
                          record.detail = std::get<RecordDetail>(std::move(detail)).text;
                          auto replay = store.LoadReplay(record.id);
                          if (auto *problem = std::get_if<std::string>(&replay))
                              return std::variant<Read, std::string>{std::move(*problem)};
                          record.replay = std::get<std::optional<RecordedReplay>>(std::move(replay));
                          auto loaded = record.LoadKeptResult(std::move(name));
                          if (!loaded.problem.empty())
                              return std::variant<Read, std::string>{std::move(loaded.problem)};
                          return std::variant<Read, std::string>{Read{std::move(loaded.result), std::move(record)}};
                      });
}

std::optional<RecordLaunch::Finished> RecordLaunch::Poll()
{
    if (!job_.valid() || job_.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return std::nullopt;
    auto request = std::exchange(request_, std::nullopt);
    auto finished = job_.get();
    if (!request)
        return std::nullopt;
    // A database that cannot be read, or a damaged detail.
    if (auto *problem = std::get_if<std::string>(&finished))
        return Finished{std::move(*problem)};
    auto &read = std::get<Read>(finished);
    if (!read.result)
        return Finished{"This record keeps no result detail."};
    return Finished{Opened{std::move(*request), std::move(read.result), std::move(read.record)}};
}
