#include "Catalog/CatalogScan.h"
#include "Utf8/Utf8.h"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <system_error>
#include <utility>

namespace
{
    [[nodiscard]] std::string Lowercase(std::string text)
    {
        std::ranges::transform(text, text.begin(),
                               [](const unsigned char value) { return static_cast<char>(std::tolower(value)); });
        return text;
    }

    [[nodiscard]] std::string DisplaySortKey(const SongCatalogEntry &song)
    {
        if (!song.music.names.empty())
            return Lowercase(song.music.names.front());
        return Lowercase(utf8::GenericPathToUtf8Lossy(song.metadataPath.stem().lexically_normal()));
    }
} // namespace

namespace catalog_scan
{
    void AddError(SongCatalogLoadResult &result, const std::filesystem::path &path, std::string message)
    {
        result.diagnostics.push_back({DiagnosticSeverity::Error, {path, 1, 1}, std::move(message)});
    }

    std::vector<std::filesystem::directory_entry> ListDirectory(const std::filesystem::path &folder,
                                                                SongCatalogLoadResult &result)
    {
        std::vector<std::filesystem::directory_entry> entries;
        std::error_code error;
        std::filesystem::directory_iterator iterator(folder, std::filesystem::directory_options::skip_permission_denied,
                                                     error);
        for (const std::filesystem::directory_iterator end; !error && iterator != end; iterator.increment(error))
            entries.push_back(*iterator);
        if (error)
            AddError(result, folder, "Unable to scan a catalog directory: " + error.message());
        std::ranges::sort(entries, {}, [](const auto &entry) -> const std::filesystem::path & { return entry.path(); });
        return entries;
    }

    bool IsDirectory(const std::filesystem::path &path)
    {
        std::error_code error;
        return std::filesystem::is_directory(path, error);
    }

    bool IsDirectory(const std::filesystem::directory_entry &entry)
    {
        std::error_code error;
        return entry.is_directory(error);
    }

    std::wstring FileExtension(const std::filesystem::directory_entry &entry, SongCatalogLoadResult &result)
    {
        std::error_code error;
        const bool file = entry.is_regular_file(error);
        if (error)
            AddError(result, entry.path(), "Unable to inspect a catalog entry: " + error.message());
        if (!file)
            return {};
        std::wstring extension = entry.path().extension().wstring();
        std::ranges::transform(extension, extension.begin(),
                               [](const wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        return extension;
    }

    bool RootIsThere(const std::filesystem::path &songsRoot, SongCatalogLoadResult &result)
    {
        std::error_code error;
        if (std::filesystem::is_directory(songsRoot, error))
            return true;
        AddError(result, songsRoot,
                 error ? "Unable to inspect the Songs catalog directory: " + error.message()
                       : "The Songs catalog directory does not exist.");
        result.missingRoots.push_back(songsRoot);
        return false;
    }

    std::optional<FileTimes> TimesOf(const std::filesystem::directory_entry &file)
    {
        std::error_code error;
        const auto modified = file.last_write_time(error);
        if (error)
            return std::nullopt;
        const auto size = file.file_size(error);
        if (error)
            return std::nullopt;
        return FileTimes{modified, size};
    }

    void SortPatterns(std::vector<SongCatalogPattern> &patterns)
    {
        std::ranges::stable_sort(patterns, {}, [](const SongCatalogPattern &pattern) -> const std::string &
                                 { return pattern.pattern.name; });
    }

    void SortSongs(std::vector<SongCatalogEntry> &songs)
    {
        // Normalize once per song, rather than allocating strings in every comparison.
        std::vector<std::pair<std::string, std::size_t>> order;
        order.reserve(songs.size());
        for (std::size_t i = 0; i < songs.size(); ++i)
            order.emplace_back(DisplaySortKey(songs[i]), i);
        std::ranges::stable_sort(order, {}, [](const auto &entry) -> const std::string & { return entry.first; });
        std::vector<SongCatalogEntry> sorted;
        sorted.reserve(songs.size());
        for (const auto &[key, index] : order)
            sorted.push_back(std::move(songs[index]));
        songs = std::move(sorted);
    }

    SongCatalogLoadResult CancelledCatalog()
    {
        SongCatalogLoadResult result;
        result.cancelled = true;
        return result;
    }
} // namespace catalog_scan
