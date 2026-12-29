#pragma once
#include "Model/Submodules/ChartTypes.h"
#include <filesystem>
#include <optional>
#include <string>
#include <variant>

// A .osu file as the chart files know it: its name and its bytes. What its lines mean belongs to the reader the game
// supplies (Mode/IOsuChartReader.h).

[[nodiscard]] bool IsOsuChartFile(const std::filesystem::path &path);

struct OsuChartText
{
    std::string text;
    // ChartBytesHash of the text, so the hash names exactly the bytes that are read.
    std::optional<std::string> chartHash;
};
// The Error, at the file's first line, when it cannot be read.
[[nodiscard]] std::variant<OsuChartText, Diagnostic> ReadOsuChartFile(const std::filesystem::path &path);
