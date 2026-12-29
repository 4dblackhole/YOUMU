#pragma once
#include "Mode/IOsuChartReader.h"

// The game's reader of .osu charts: the OsuTaikoConverter library (OsuChartReading.h), which nothing else in the game
// uses. It has no state, so whoever opens a chart makes one on the spot.
class OsuChartReader final : public IOsuChartReader
{
  public:
    [[nodiscard]] std::variant<TimedChart, Diagnostic> Read(std::string_view text, const std::filesystem::path &path,
                                                            const PlaySessionOptions &options) const override;
};
