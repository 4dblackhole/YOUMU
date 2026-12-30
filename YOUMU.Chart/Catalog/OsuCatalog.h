#pragma once
#include "Catalog/IOsuListReader.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

// Raise when what the list keeps of a .osu file changes: the converter library's ReadOsuListing or ReadOsuMode, or the
// numbers the game makes from it (OsuListReader). A rise of OsuReadingRevision counts by itself.
inline constexpr std::uint32_t OsuListRevision = 2;
inline constexpr std::uint32_t OsuListCacheSchema = 2;

// Lists the .osu charts of a Songs folder: the ones directly in it and in its direct children, whatever else is there,
// with the audio and the pictures they name beside them. The charts of one folder that name the same audio file are one
// song, so a folder of several audio files is several songs; its blank charts are left out. The charts of an osu! pack
// are called by their own songs' names as far as the files of the Songs folder tell them (IOsuListReader). The files
// are only read.
class OsuCatalog final : public ISongCatalog
{
  public:
    // cacheFile: the disk index read before and written after a scan; none keeps the index in memory only.
    // readThreads: how many threads read the changed files; none takes CatalogReadThreads of this PC. The result does
    // not depend on it.
    OsuCatalog(std::optional<std::filesystem::path> cacheFile, std::unique_ptr<const IOsuListReader> reader,
               std::optional<std::size_t> readThreads = std::nullopt);

    // Progress is one whole song at a time, once every chart of its folder was read; the songs of packs come last, as
    // their names need every file read. A file that is refused is left
    // out, and the scan that read it says why; later scans leave it out without a word. A scan that was cancelled keeps
    // what it read, in the disk index too, so the next one goes on from there.
    [[nodiscard]] SongCatalogLoadResult Load(const std::filesystem::path &songsRoot, std::stop_token stop = {},
                                             ProgressHandler progress = {}) override;

  private:
    // What a .osu file gave when it was read.
    struct CachedFile
    {
        std::filesystem::file_time_type modified;
        std::uintmax_t size{};
        OsuFileNames names;
        // None for another mode's file and for one that was refused. Its paths are left out (SongsOf adds them), and a
        // pack's names are the file's: the guesses change with the other files, so every scan makes them again.
        std::optional<OsuListedChart> listed;
    };
    using Files = std::unordered_map<std::filesystem::path, CachedFile>;
    // One file as a reading thread leaves it for the scan's thread.
    struct FileRead
    {
        std::filesystem::path path;
        // None when the file could not be read: it is not listed, and the next scan tries again.
        std::optional<CachedFile> file;
        std::optional<Diagnostic> refused;
    };
    // The .osu files directly in one folder.
    struct Folder
    {
        std::filesystem::path path;
        std::vector<std::filesystem::directory_entry> files;
    };
    // A chart of a folder as it is listed. A copy, so the names a pack's chart is given stay out of the cache.
    struct FolderChart
    {
        std::reference_wrapper<const std::filesystem::path> path;
        std::reference_wrapper<const OsuFileNames> names;
        OsuListedChart listed;
    };
    struct Pack
    {
        std::reference_wrapper<const Folder> folder;
        std::vector<FolderChart> charts;
    };

    [[nodiscard]] bool LoadFolders(const std::filesystem::path &songsRoot, std::stop_token stop,
                                   const ProgressHandler &progress, SongCatalogLoadResult &result);
    // The folders with .osu files; false after a stop.
    [[nodiscard]] static bool Discover(const std::filesystem::path &songsRoot, const std::stop_token &stop,
                                       std::vector<Folder> &folders, SongCatalogLoadResult &result);
    void PruneDeleted(std::span<const Folder> folders);
    [[nodiscard]] bool IsCurrent(const std::filesystem::directory_entry &file) const;
    // On the reading threads: opens files and touches no cache.
    [[nodiscard]] FileRead ReadFile(const std::filesystem::directory_entry &file) const;
    void Keep(FileRead read, SongCatalogLoadResult &result);
    // From what the cache holds of the folder's files.
    [[nodiscard]] OsuFolderKind KindOf(const Folder &folder) const;
    [[nodiscard]] std::vector<FolderChart> ChartsOf(const Folder &folder, bool severalAudios) const;
    void NamePacks(std::span<Pack> packs) const;
    [[nodiscard]] std::vector<SongCatalogEntry> SongsOf(const Folder &folder, std::vector<FolderChart> charts) const;
    void ReadIndex();
    void WriteIndex();

    std::optional<std::filesystem::path> cacheFile_;
    std::unique_ptr<const IOsuListReader> reader_;
    std::size_t readThreads_;
    std::filesystem::path root_; // The folder files_ is of.
    Files files_;
    bool dirty_{}; // files_ is not as the disk index has it.
};
