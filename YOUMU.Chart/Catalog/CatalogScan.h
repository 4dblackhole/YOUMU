#pragma once
#include "Catalog/SongCatalog.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// What every reader of a Songs folder does the same way: listing a folder level, telling whether a file changed, and
// the order a catalog comes in.
namespace catalog_scan
{
    void AddError(SongCatalogLoadResult &result, const std::filesystem::path &path, std::string message);

    // One directory level in path order. A folder that cannot be read reports one catalog error.
    [[nodiscard]] std::vector<std::filesystem::directory_entry> ListDirectory(const std::filesystem::path &folder,
                                                                              SongCatalogLoadResult &result);
    [[nodiscard]] bool IsDirectory(const std::filesystem::path &path);
    // A listed entry already says what it is, so the disk is not asked again.
    [[nodiscard]] bool IsDirectory(const std::filesystem::directory_entry &entry);
    // Lowercase extension of a regular file; empty for anything else.
    [[nodiscard]] std::wstring FileExtension(const std::filesystem::directory_entry &entry,
                                             SongCatalogLoadResult &result);
    // Whether a scan can list `songsRoot`. When it cannot, the result says so and names it a missing folder.
    [[nodiscard]] bool RootIsThere(const std::filesystem::path &songsRoot, SongCatalogLoadResult &result);

    // What a file looked like when it was read; the same later means it need not be read again.
    struct FileTimes
    {
        std::filesystem::file_time_type modified;
        std::uintmax_t size{};
        friend bool operator==(const FileTimes &, const FileTimes &) = default;
    };
    // The write time and size as the scan listed them; nothing for an entry Windows cannot read.
    [[nodiscard]] std::optional<FileTimes> TimesOf(const std::filesystem::directory_entry &file);

    // A song's patterns by name.
    void SortPatterns(std::vector<SongCatalogPattern> &patterns);
    // By display name.
    void SortSongs(std::vector<SongCatalogEntry> &songs);
    [[nodiscard]] SongCatalogLoadResult CancelledCatalog();
} // namespace catalog_scan
