#include "Catalog/SongsFolderStamp.h"
#include "Catalog/SongLayout.h"

#include <system_error>

SongsFolderStamp SongsFolderStamp::Take(const std::filesystem::path &songsRoot)
{
    SongsFolderStamp stamp;
    // Songs/<song folder>/ then its Music files and Chart/<chart set>/ files, as SongCatalog reads them.
    for (const auto &song : stamp.List(songsRoot))
    {
        static_cast<void>(stamp.List(song));
        static_cast<void>(stamp.List(song / SongLayout::MusicFolder));
        for (const auto &set : stamp.List(song / SongLayout::ChartFolder))
            static_cast<void>(stamp.List(set));
    }
    return stamp;
}

std::vector<std::filesystem::path> SongsFolderStamp::List(const std::filesystem::path &folder)
{
    std::vector<std::filesystem::path> folders;
    std::error_code error;
    std::filesystem::directory_iterator iterator(folder, std::filesystem::directory_options::skip_permission_denied,
                                                 error);
    for (const std::filesystem::directory_iterator end; !error && iterator != end; iterator.increment(error))
    {
        // The listing already holds the write time, size and kind of each entry (no file is opened). A directory
        // counts by its name only: the time its parent's listing shows is updated late (NTFS), and what it holds is
        // listed on its own.
        const auto &entry = *iterator;
        std::error_code ignored;
        if (entry.is_directory(ignored))
        {
            entries_.push_back({entry.path(), {}, 0});
            folders.push_back(entry.path());
            continue;
        }
        entries_.push_back({entry.path(), entry.last_write_time(ignored), entry.file_size(ignored)});
    }
    return folders;
}
