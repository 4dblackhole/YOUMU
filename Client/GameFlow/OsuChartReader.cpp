#include "GameFlow/OsuChartReader.h"
#include "OsuChartReading.h"

std::variant<TimedChart, Diagnostic> OsuChartReader::Read(const std::string_view text,
                                                          const std::filesystem::path &path,
                                                          const PlaySessionOptions &options) const
{
    return osu_taiko::ReadOsuChart(text, path,
                                   {.offset = options.globalOffset,
                                    .ignoreSpeed = options.play.ignoreScrollEffects,
                                    .metronome = options.play.metronome});
}
