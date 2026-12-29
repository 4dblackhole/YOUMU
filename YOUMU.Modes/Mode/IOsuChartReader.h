#pragma once
#include "Mode/ModeInputLayout.h"
#include "Model/Submodules/TimedChart.h"
#include <filesystem>
#include <string_view>
#include <variant>

// The mode every .osu chart is played in.
inline constexpr std::string_view OsuChartMode = "Taiko";

// Reads the text of a .osu file into a ready chart. The rules are the OsuTaikoConverter library's, which only the game
// links (GameFlow/OsuChartReader.h): the domain libraries and their tests build without it. A reader keeps no state, so
// any number of threads may use one at the same time.
class IOsuChartReader
{
  public:
    virtual ~IOsuChartReader() = default;
    // The chart for one play's options: the global offset, NSV and the metronome. `path` only names the file in what is
    // returned. The Error, at its line, of a file that cannot be played.
    [[nodiscard]] virtual std::variant<TimedChart, Diagnostic> Read(std::string_view text,
                                                                    const std::filesystem::path &path,
                                                                    const PlaySessionOptions &options) const = 0;
};
