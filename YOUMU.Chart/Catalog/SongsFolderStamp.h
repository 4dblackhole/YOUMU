#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

// What the song catalog reads from a Songs folder, without opening a file: every song folder and its direct entries,
// the files of its Music folder and of each chart set (SongLayout), each file with its write time and size (a folder
// by its name only). Two stamps
// differ when a song, a chart set or one of those files was added, removed, renamed or rewritten, so a screen scans
// the catalog again only then. A folder that cannot be listed adds nothing; a Songs folder that is missing gives an
// empty stamp.
class SongsFolderStamp final
{
  public:
    [[nodiscard]] static SongsFolderStamp Take(const std::filesystem::path &songsRoot);

    [[nodiscard]] std::size_t EntryCount() const noexcept { return entries_.size(); }
    friend bool operator==(const SongsFolderStamp &, const SongsFolderStamp &) = default;

  private:
    struct Entry
    {
        std::filesystem::path path;
        std::filesystem::file_time_type written{};
        std::uintmax_t size{};
        friend bool operator==(const Entry &, const Entry &) = default;
    };
    // Adds the entries of folder (directories by name only) and returns its subdirectories.
    std::vector<std::filesystem::path> List(const std::filesystem::path &folder);

    // In listing order: the same folder listed again gives the same order, so equal folders give equal stamps.
    std::vector<Entry> entries_;
};
