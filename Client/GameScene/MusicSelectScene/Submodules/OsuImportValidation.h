#pragma once
#include "OsuSongPlacement.h"
#include <filesystem>
#include <string>
#include <string_view>
#include <variant>

// The Client owns playability checks of what the converter wrote. `output` is the converter's
// JSON v1 result and `outputFolder` the folder it was told to write into. Returns the parsed
// chart (its sourceFolder is left empty for the caller), or why the osu! chart cannot be played
// (a diagnostic, no audio, an unsupported mode, lost notes; UTF-8). A converter that broke its own
// contract (a malformed result, a file outside the folder, file references or note rows that do
// not match the result) or a file system error is reported the same way.
[[nodiscard]] std::variant<ConvertedOsuChart, std::string> ValidateConvertedOsuResult(
    std::string_view output, const std::filesystem::path &outputFolder);
