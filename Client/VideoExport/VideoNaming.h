#pragma once

#include "Screenshots/ScreenshotNaming.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

// Video file names: "<song> - <chart> YYYY-MM-DD_HH-MM-SS.mp4" in local time, and _2, _3, ... after the time when that
// name is taken. Characters a file name cannot have become "_" and a long title is cut.
[[nodiscard]] std::wstring VideoFileName(std::wstring_view song, std::wstring_view chart, const ScreenshotTime &time,
                                         std::uint32_t sequence);

// The first name in folder that no file has.
[[nodiscard]] std::filesystem::path NextVideoPath(const std::filesystem::path &folder, std::wstring_view song,
                                                  std::wstring_view chart, const ScreenshotTime &time);
