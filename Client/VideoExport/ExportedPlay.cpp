#include "VideoExport/ExportedPlay.h"

#include "Contract/ContractFailure.h"
#include "GameFlow/OsuChartReader.h"
#include "GameFlow/ReplayLaunch.h"

#include <utility>

namespace
{
    [[nodiscard]] PlayRecord RecordOf(const IPlayResult &result, const std::optional<PlayRecord> &record)
    {
        if (record)
            return *record;
        return PlayRecord::From(result);
    }
} // namespace

RecordedPlay::RecordedPlay(ChartLoadWorkers &workers, const IPlayResult &result, const std::optional<PlayRecord> &record,
                           const std::optional<std::filesystem::path> &effectPath)
    : result_(result),
      // The worker owns a copy of what it reads, so leaving the result screen never waits for it.
      opening_(StartChartLoad(workers, [record = RecordOf(result, record),
                                        effectPath = effectPath](const std::stop_token stop) {
          PhantomCore::BackgroundWork work("open replay for a video");
          const OsuChartReader osuCharts;
          Checked opened = OpenRecordReplay(record, effectPath, stop, &osuCharts);
          if (opened && std::holds_alternative<ReplayProblem>(*opened))
              work.Failed();
          return opened;
      }))
{
}

std::optional<IExportedPlay::Opened> RecordedPlay::Poll()
{
    auto opened = opening_.Poll();
    if (!opened || !*opened)
        return std::nullopt;
    return std::visit([](auto &&kind) { return Opened(std::move(kind)); }, std::move(**opened));
}

AutoPlayed::AutoPlayed(ChartLoadWorkers &workers, GameplayLaunchRequest launch) : loader_(workers)
{
    loader_.Start(std::move(launch));
}

std::optional<IExportedPlay::Opened> AutoPlayed::Poll()
{
    auto loaded = loader_.Poll();
    if (!loaded)
        return std::nullopt;
    if (auto *const problem = std::get_if<std::string>(&*loaded))
        return Opened(std::move(*problem));
    auto *const launch = std::get_if<ReplayLaunch>(&std::get<PreparedPlay>(*loaded));
    if (launch == nullptr)
        FailContract("An auto play opens as a replay.");
    result_ = std::move(launch->result);
    return Opened(std::move(launch->replay));
}
