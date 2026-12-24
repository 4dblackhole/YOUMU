#include "App/GameDataPaths.h"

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
