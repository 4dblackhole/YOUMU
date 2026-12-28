#include "App/GameDataPaths.h"
#include <cstdlib>
#include <memory>

std::optional<std::filesystem::path> GameCacheDirectory()
{
    wchar_t *directory{};
    std::size_t count{};
    if (_wdupenv_s(&directory, &count, L"LOCALAPPDATA") != 0 || !directory)
        return std::nullopt;
    const std::unique_ptr<wchar_t, decltype(&std::free)> owned(directory, &std::free);
    return std::filesystem::path{directory} / L"YOUMU";
}

std::filesystem::path GameDataDirectory(const std::filesystem::path &gameFolder)
{
    return gameFolder / L"Data";
}

std::filesystem::path PlayRecordDatabasePath(const std::filesystem::path &gameFolder)
{
    return GameDataDirectory(gameFolder) / L"Result" / L"plays.sqlite3";
}

std::filesystem::path LocalOffsetFilePath(const std::filesystem::path &gameFolder)
{
    return GameDataDirectory(gameFolder) / L"LocalOffsets.txt";
}

std::filesystem::path GameLogDirectory(const std::filesystem::path &gameFolder)
{
    return GameDataDirectory(gameFolder) / L"Logs";
}

std::filesystem::path GameCrashDirectory(const std::filesystem::path &gameFolder)
{
    return GameDataDirectory(gameFolder) / L"Crash";
}

std::filesystem::path GameScreenshotDirectory(const std::filesystem::path &gameFolder)
{
    return GameDataDirectory(gameFolder) / L"Screenshots";
}

std::filesystem::path GameVideoDirectory(const std::filesystem::path &gameFolder)
{
    return GameDataDirectory(gameFolder) / L"Videos";
}
