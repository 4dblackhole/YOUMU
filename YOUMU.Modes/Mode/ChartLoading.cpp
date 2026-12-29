#include "Mode/ChartLoading.h"
#include "Catalog/OsuChartFile.h"
#include <utility>

ModeLoadResult LoadChartSession(const IPlayGameMode &mode, const std::filesystem::path &patternPath,
                                const std::optional<std::filesystem::path> &effectPath,
                                const IOsuChartReader *const osuCharts, std::stop_token stop)
{
    if (!IsOsuChartFile(patternPath))
        return mode.LoadSession(patternPath, effectPath, std::move(stop));
    if (osuCharts != nullptr)
        return mode.LoadOsuSession(patternPath, *osuCharts, std::move(stop));
    return ModeLoadResult::Failed(
        {DiagnosticSeverity::Error, {patternPath, 1, 1}, "This program does not read .osu charts."});
}
