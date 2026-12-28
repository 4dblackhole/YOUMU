#pragma once

#include <filesystem>
#include <optional>

// User data the game writes lives in the game folder (beside the EXE) so players can find,
// back up and move it with the game: <game>/Data/...
// Each path is built from gameFolder, the executable's folder: BuiltInAssets::ExecutableDirectory for code that
// borrows the built-in assets, FindExecutableDirectory in wWinMain before they exist (the log's folder).

// %LOCALAPPDATA%/YOUMU: what the game can make again from the player's files (the song list's index, the measured
// difficulties). None without a user cache directory.
[[nodiscard]] std::optional<std::filesystem::path> GameCacheDirectory();

// <game>/Data
[[nodiscard]] std::filesystem::path GameDataDirectory(const std::filesystem::path &gameFolder);

// <game>/Data/Result/plays.sqlite3. Records of the earlier per-user location
// (%LOCALAPPDATA%/YOUMU/Records) are not read: they predate scores (schema 1) and the user chose
// to start over. That folder is left as it is.
[[nodiscard]] std::filesystem::path PlayRecordDatabasePath(const std::filesystem::path &gameFolder);

// <game>/Data/LocalOffsets.txt: per-pattern local offsets (LocalOffsetStore).
[[nodiscard]] std::filesystem::path LocalOffsetFilePath(const std::filesystem::path &gameFolder);

// <game>/Data/Logs: one log file per run (game_log).
[[nodiscard]] std::filesystem::path GameLogDirectory(const std::filesystem::path &gameFolder);

// <game>/Data/Crash: dump files written when the game dies or its main loop stalls.
[[nodiscard]] std::filesystem::path GameCrashDirectory(const std::filesystem::path &gameFolder);

// <game>/Data/Screenshots: F12 screenshots (ScreenshotCapture). Made when the first one is saved.
[[nodiscard]] std::filesystem::path GameScreenshotDirectory(const std::filesystem::path &gameFolder);

// <game>/Data/Videos: exported replays (ReplayExport). Made when the first one is written.
[[nodiscard]] std::filesystem::path GameVideoDirectory(const std::filesystem::path &gameFolder);
