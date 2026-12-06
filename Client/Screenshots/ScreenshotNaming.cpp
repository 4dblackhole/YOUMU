#include "Screenshots/ScreenshotNaming.h"

#include <Windows.h>

#include <algorithm>
#include <format>
#include <system_error>

namespace
{
    // The product's short name (the EXE's), not the long title.
    constexpr std::wstring_view Prefix = L"YOUMU";
    constexpr std::wstring_view Extension = L".png";

    [[nodiscard]] bool Taken(const std::filesystem::path &path, const std::span<const std::filesystem::path> pending)
    {
        if (std::ranges::find(pending, path) != pending.end())
            return true;
        // A path that cannot be checked counts as free: the save then reports why the folder cannot be written.
        std::error_code error;
        return std::filesystem::exists(path, error);
    }
} // namespace

ScreenshotTime LocalScreenshotTime()
{
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return {now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond};
}

std::wstring ScreenshotFileName(const ScreenshotTime &time, const std::uint32_t sequence)
{
    std::wstring name = std::format(L"{}_{:04}-{:02}-{:02}_{:02}-{:02}-{:02}", Prefix, time.year, time.month, time.day,
                                    time.hour, time.minute, time.second);
    if (sequence > 1)
        name += std::format(L"_{}", sequence);
    return name + std::wstring(Extension);
}

std::filesystem::path NextScreenshotPath(const std::filesystem::path &folder, const ScreenshotTime &time,
                                         const std::span<const std::filesystem::path> pending)
{
    std::uint32_t sequence = 1;
    std::filesystem::path path = folder / ScreenshotFileName(time, sequence);
    while (Taken(path, pending))
        path = folder / ScreenshotFileName(time, ++sequence);
    return path;
}
