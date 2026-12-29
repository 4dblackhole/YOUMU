#pragma once
#include "Mode/IOsuChartReader.h"
#include "Mode/PlayGameMode.h"
#include <filesystem>
#include <optional>
#include <stop_token>

// Opens a chart file of any kind for a play: play, auto play, replays and their checks all come through here.
// `effectPath` belongs to a YMP. `osuCharts` reads a .osu file and is only used during the call; a program without one
// refuses such a file.
[[nodiscard]] ModeLoadResult LoadChartSession(const IPlayGameMode &mode, const std::filesystem::path &patternPath,
                                              const std::optional<std::filesystem::path> &effectPath,
                                              const IOsuChartReader *osuCharts, std::stop_token stop = {});
