#include "RecordLaunch.h"
#include "PhantomCore.h"
#include <chrono>
#include <exception>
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
                          record.detail = PlayRecordStore(database).LoadDetail(record.id);
                          return record.LoadKeptResult(std::move(name));
                      });
}

std::optional<RecordLaunch::Finished> RecordLaunch::Poll()
{
    if (!job_.valid() || job_.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return std::nullopt;
    auto request = std::exchange(request_, std::nullopt);
    std::unique_ptr<IPlayResult> result;
    try
    {
        result = job_.get();
    }
    catch (const std::exception &error) // style-allow(catch): LoadDetail and the future report a damaged record by throwing; shown as a value here.
    {
        // A damaged detail or a database that cannot be read.
        return request ? std::optional<Finished>{error.what()} : std::nullopt;
    }
    if (!request)
        return std::nullopt;
    if (!result)
        return Finished{"This record keeps no result detail."};
    return Finished{Opened{std::move(*request), std::move(result)}};
}
