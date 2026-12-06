#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

// Screenshot file names: YOUMU_YYYY-MM-DD_HH-MM-SS.png in local time, and _2, _3, ... after the time when that
// name is taken (several screenshots in one second). A name is never reused, so a saved file is never replaced.
struct ScreenshotTime
{
    int year{};
    int month{};
    int day{};
    int hour{};
    int minute{};
    int second{};
};

// The local time now.
[[nodiscard]] ScreenshotTime LocalScreenshotTime();

// sequence 1 is the plain name; 2 and up add _<sequence>.
[[nodiscard]] std::wstring ScreenshotFileName(const ScreenshotTime &time, std::uint32_t sequence);

// The first name of time in folder that is neither a file there nor one of pending (saves still being written).
[[nodiscard]] std::filesystem::path NextScreenshotPath(const std::filesystem::path &folder, const ScreenshotTime &time,
                                                       std::span<const std::filesystem::path> pending);
