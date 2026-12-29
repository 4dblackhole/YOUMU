#include "GameFlow/SongDeletion.h"
#include "Catalog/SongLayout.h"
#include <Windows.h>
#include <shellapi.h>
#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#pragma comment(lib, "shell32.lib")

namespace
{
    // The full path, or the path as given when Windows cannot resolve it.
    std::filesystem::path Absolute(const std::filesystem::path &path)
    {
        std::error_code error;
        auto absolute = std::filesystem::absolute(path, error);
        return error ? path : std::move(absolute);
    }

    // Windows compares paths without letter case; so do these checks. Nothing when Windows cannot resolve the path.
    std::optional<std::wstring> Key(const std::filesystem::path &path)
    {
        std::error_code error;
        const auto absolute = std::filesystem::absolute(path, error);
        if (error)
            return std::nullopt;
        std::wstring key = absolute.lexically_normal().generic_wstring();
        while (key.size() > 1 && key.back() == L'/')
            key.pop_back();
        CharLowerBuffW(key.data(), static_cast<DWORD>(key.size()));
        return key;
    }

    // ShellExecute returns a value above 32 when it worked and an error code up to 32 when it did not.
    constexpr INT_PTR ShellExecuteLastError = 32;
    constexpr const char *OutsideSongs = "The files to delete are not inside the Songs folder.";
    constexpr const char *OsuSong = "The game does not delete osu! files.";
    // A path Windows cannot resolve is not known to be inside, so it is refused.
    [[nodiscard]] bool IsInside(const std::filesystem::path &path, const std::filesystem::path &songsRoot)
    {
        const auto root = Key(songsRoot), key = Key(path);
        if (!root || !key)
            return false;
        const bool inside = key->size() > root->size() + 1 && key->starts_with(*root + L"/");
        return !path.empty() && !songsRoot.empty() && inside;
    }

    constexpr std::wstring_view PatternExtension = L".ymp";
    // A file named as a chart, whatever the letter case. An entry whose kind cannot be read counts as one.
    [[nodiscard]] bool IsPatternFile(const std::filesystem::directory_entry &entry)
    {
        std::wstring extension = entry.path().extension().wstring();
        CharLowerBuffW(extension.data(), static_cast<DWORD>(extension.size()));
        std::error_code error;
        return extension == PatternExtension && !entry.is_directory(error);
    }

    // Whether a chart file the catalog does not list sits in folder: a YMP it could not read, so the YME that chart
    // names is not known. A folder that is not there holds none. One that cannot be listed whole otherwise, or an
    // entry that cannot be resolved, counts as one.
    [[nodiscard]] bool HoldsUnlistedChart(const std::filesystem::path &folder, const SongCatalogEntry &song)
    {
        std::set<std::wstring> listed;
        for (const auto &pattern : song.patterns)
            if (const auto key = Key(pattern.patternPath))
                listed.insert(*key);
        std::error_code error;
        std::filesystem::directory_iterator iterator(folder, error);
        if (error == std::errc::no_such_file_or_directory)
            return false;
        for (const std::filesystem::directory_iterator end; !error && iterator != end; iterator.increment(error))
        {
            if (!IsPatternFile(*iterator))
                continue;
            const auto key = Key(iterator->path());
            if (!key || !listed.contains(*key))
                return true;
        }
        return static_cast<bool>(error);
    }

    // The chart set folder replaces its files when nothing else is in it.
    void FoldIntoChartSet(SongDeletion &deletion)
    {
        const auto folder = deletion.paths.front().parent_path();
        std::set<std::optional<std::wstring>> deleted;
        for (const auto &path : deletion.paths)
            deleted.insert(Key(path));
        // A folder that cannot be listed whole, or an entry that cannot be resolved, keeps the files.
        std::error_code error;
        std::filesystem::directory_iterator iterator(folder, error);
        for (const std::filesystem::directory_iterator end; !error && iterator != end; iterator.increment(error))
        {
            const auto key = Key(iterator->path());
            if (!key || !deleted.contains(key))
                return;
        }
        if (error)
            return;
        deletion.paths = {folder};
    }
} // namespace

std::variant<SongDeletion, std::string> PlanDifficultyDeletion(const SongCatalogEntry &song, const std::size_t pattern,
                                                               const std::filesystem::path &songsRoot)
{
    if (song.osu)
        return OsuSong;
    if (pattern >= song.patterns.size())
        return "The difficulty to delete does not exist.";
    const auto &chosen = song.patterns[pattern];
    SongDeletion deletion;
    deletion.paths.push_back(chosen.patternPath);
    if (chosen.effectPath)
    {
        // A YME another chart of this song still names stays.
        const auto effect = Key(*chosen.effectPath);
        const bool shared = std::ranges::any_of(song.patterns, [&](const SongCatalogPattern &other) {
            const bool otherChart = &other != &chosen;
            return otherChart && other.effectPath && Key(*other.effectPath) == effect;
        });
        // A chart beside it that the catalog could not read may name it too.
        if (!shared && !HoldsUnlistedChart(chosen.patternPath.parent_path(), song))
            deletion.paths.push_back(*chosen.effectPath);
    }
    for (const auto &path : deletion.paths)
        if (!IsInside(path, songsRoot))
            return OutsideSongs;
    FoldIntoChartSet(deletion);
    if (!IsInside(deletion.paths.front(), songsRoot))
        return OutsideSongs;
    return deletion;
}

std::variant<SongDeletion, std::string> PlanSongDeletion(const SongCatalogEntry &song,
                                                         const std::filesystem::path &songsRoot)
{
    if (song.osu)
        return OsuSong;
    const auto folder = SongLayout::SongFolderOfMusic(song.metadataPath);
    if (!folder || !IsInside(*folder, songsRoot))
        return OutsideSongs;
    return SongDeletion{{*folder}, true};
}

std::wstring DeletionListing(const SongDeletion &deletion, const std::filesystem::path &songsRoot)
{
    const auto root = Absolute(songsRoot).lexically_normal();
    std::wstring listing;
    for (const auto &path : deletion.paths)
    {
        const auto absolute = Absolute(path).lexically_normal();
        auto line = absolute.lexically_relative(root).generic_wstring();
        if (line.empty())
            line = absolute.generic_wstring();
        std::error_code error;
        if (std::filesystem::is_directory(path, error))
            line += L"/";
        listing += (listing.empty() ? L"" : L"\n") + line;
    }
    return listing;
}

std::optional<std::string> TryRecyclePaths(const std::vector<std::filesystem::path> &paths)
{
    if (paths.empty())
        return std::nullopt;
    // SHFileOperation takes the paths as one list ending in an empty string.
    std::wstring list;
    for (const auto &path : paths)
    {
        list += Absolute(path).lexically_normal().wstring();
        list.push_back(L'\0');
    }
    list.push_back(L'\0');
    SHFILEOPSTRUCTW operation{};
    operation.hwnd = GetActiveWindow();
    operation.wFunc = FO_DELETE;
    operation.pFrom = list.c_str();
    operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOF_WANTNUKEWARNING;
    const int result = SHFileOperationW(&operation);
    if (operation.fAnyOperationsAborted)
        return "Deleting was cancelled; some files may be left.";
    if (result != 0)
        return "Could not move the files to the Recycle Bin (error " + std::to_string(result) + ").";
    return std::nullopt;
}

std::optional<std::string> TryOpenFolderInExplorer(const std::filesystem::path &folder)
{
    const auto result = reinterpret_cast<INT_PTR>(
        ShellExecuteW(GetActiveWindow(), L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (result <= ShellExecuteLastError)
        return "Could not open the folder (ShellExecute error " + std::to_string(result) + ").";
    return std::nullopt;
}
