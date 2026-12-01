#pragma once
#include "Catalog/SongCatalog.h"
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// What one delete from the song select right-click menu sends to the Recycle Bin. Every path sits
// inside the Songs folder; a plan that would reach outside it is refused.
struct SongDeletion
{
    std::vector<std::filesystem::path> paths;
    bool wholeSong{};
};

// A difficulty: its YMP, the YME when no other chart of the song uses it, and the chart set folder
// instead when nothing else would be left in it. A missing difficulty or a path outside songsRoot is
// refused: the plan holds why instead (UTF-8).
[[nodiscard]] std::variant<SongDeletion, std::string> PlanDifficultyDeletion(const SongCatalogEntry &song,
                                                                            std::size_t pattern,
                                                                            const std::filesystem::path &songsRoot);
// The whole song folder (<song>/Music, Chart and BG). Refused (with why) when the folder is not one folder
// inside songsRoot.
[[nodiscard]] std::variant<SongDeletion, std::string> PlanSongDeletion(const SongCatalogEntry &song,
                                                                      const std::filesystem::path &songsRoot);
// The paths shown in the confirmation, relative to songsRoot with '/' separators.
[[nodiscard]] std::wstring DeletionListing(const SongDeletion &deletion, const std::filesystem::path &songsRoot);

// Sends the paths to the Windows Recycle Bin. Windows asks first when an item cannot be recycled and
// would be deleted for good. Returns why when the operation fails or the user cancelled it.
[[nodiscard]] std::optional<std::string> TryRecyclePaths(const std::vector<std::filesystem::path> &paths);
// Opens the folder in Windows Explorer. Returns why when Explorer cannot open it.
[[nodiscard]] std::optional<std::string> TryOpenFolderInExplorer(const std::filesystem::path &folder);
// The same, throwing std::runtime_error with that message. Kept for MusicSelectScene until it moves to the
// Try versions.
void RecyclePaths(const std::vector<std::filesystem::path> &paths);
void OpenFolderInExplorer(const std::filesystem::path &folder);
