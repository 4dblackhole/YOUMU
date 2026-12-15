#include "SongFavorites.h"
#include "SongFavoritesJson.h"
#include "App/FileAccess.h"
#include "Catalog/ChartHash.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cwctype>
#include <limits>
#include <utility>

namespace
{
    // Deletes the temporary file it names unless Keep is called once it took the real file's place.
    class TemporaryFile final
    {
      public:
        explicit TemporaryFile(const std::filesystem::path &path) noexcept : path_(path) {}
        ~TemporaryFile()
        {
            if (!kept_) DeleteFileW(path_.c_str());
        }
        TemporaryFile(const TemporaryFile &) = delete;
        TemporaryFile &operator=(const TemporaryFile &) = delete;
        void Keep() noexcept { kept_ = true; }

      private:
        const std::filesystem::path &path_; // The caller's, declared before this guard.
        bool kept_{};
    };
    // Closes the file it owns, at the latest when it goes out of scope.
    class WrittenFile final
    {
      public:
        explicit WrittenFile(const HANDLE file) noexcept : file_(file) {}
        ~WrittenFile() { Close(); }
        WrittenFile(const WrittenFile &) = delete;
        WrittenFile &operator=(const WrittenFile &) = delete;
        [[nodiscard]] HANDLE Get() const noexcept { return file_; }
        void Close() noexcept
        {
            if (file_ != INVALID_HANDLE_VALUE) CloseHandle(std::exchange(file_, INVALID_HANDLE_VALUE));
        }

      private:
        HANDLE file_;
    };

    // Why the file could not be replaced, or nothing when it was. A failure leaves the old file as it was.
    std::optional<std::string> ReplaceFile(const std::filesystem::path &path, const std::string &source)
    {
        // CREATE_NEW refuses a name another writer holds, so counting attempts is enough to find a free one.
        std::uint64_t attempt = 0;
        std::filesystem::path temporary;
        HANDLE created = INVALID_HANDLE_VALUE;
        do
        {
            temporary = path;
            temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(++attempt) + L".tmp";
            created = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        } while (created == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_EXISTS);
        if (created == INVALID_HANDLE_VALUE) return "Cannot create a temporary collection file.";
        // Declared in this order so a failure closes the file before it is deleted.
        TemporaryFile removal(temporary);
        WrittenFile file(created);
        std::size_t offset{};
        while (offset < source.size())
        {
            const auto count = static_cast<DWORD>((std::min)(source.size() - offset, static_cast<std::size_t>(MAXDWORD)));
            DWORD written{};
            if (!WriteFile(file.Get(), source.data() + offset, count, &written, nullptr) || written == 0)
                return "Cannot write a collection file.";
            offset += written;
        }
        if (!FlushFileBuffers(file.Get())) return "Cannot flush a collection file.";
        file.Close();
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return "Cannot replace a collection file.";
        removal.Keep();
        return std::nullopt;
    }

    std::wstring WidePath(const std::string &utf8)
    {
        if (utf8.empty() || utf8.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return {};
        const auto size = static_cast<int>(utf8.size());
        const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), size, nullptr, 0);
        if (count == 0) return {};
        std::wstring result(static_cast<std::size_t>(count), L'\0');
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), size, result.data(), count)) return {};
        return result;
    }

    // Collections are listed by name, letter case aside and numbers by value ("Folder 2" before "Folder 10").
    bool NameBefore(const SongFavoriteFolder &first, const SongFavoriteFolder &second)
    {
        const int order = CompareStringEx(LOCALE_NAME_INVARIANT, NORM_IGNORECASE | SORT_DIGITSASNUMBERS, first.name.data(),
                                          static_cast<int>(first.name.size()), second.name.data(),
                                          static_cast<int>(second.name.size()), nullptr, nullptr, 0);
        return order == CSTR_LESS_THAN;
    }

    // File names compare without letter case, as Windows does.
    std::wstring FileKey(const std::filesystem::path &path)
    {
        std::wstring key = path.filename().wstring();
        CharLowerBuffW(key.data(), static_cast<DWORD>(key.size()));
        return key;
    }

    bool IsJsonFile(const std::filesystem::directory_entry &entry)
    {
        std::error_code error;
        if (!entry.is_regular_file(error)) return false;
        return FileKey(entry.path().extension()) == L".json";
    }

    bool IsDeviceName(std::wstring_view stem)
    {
        std::wstring base(stem.substr(0, stem.find(L'.')));
        CharUpperBuffW(base.data(), static_cast<DWORD>(base.size()));
        constexpr std::array Fixed{L"CON", L"PRN", L"AUX", L"NUL"};
        if (std::ranges::find(Fixed, base) != Fixed.end()) return true;
        const bool numbered = base.size() == 4 && base[3] >= L'1' && base[3] <= L'9';
        return numbered && (base.starts_with(L"COM") || base.starts_with(L"LPT"));
    }

    void JoinCharts(SongFavoriteFolder &into, const SongFavoriteFolder &from)
    {
        for (const auto &[hash, label] : from.charts)
        {
            auto &kept = into.charts[hash];
            if (kept == SongCollectionChart{}) kept = label;
        }
    }
} // namespace

const SongFavoriteFolder *SongFavoritesValues::Find(std::uint64_t id) const noexcept
{
    const auto found = std::ranges::find(folders, id, &SongFavoriteFolder::id);
    return found == folders.end() ? nullptr : &*found;
}
SongFavoriteFolder *SongFavoritesValues::Find(std::uint64_t id) noexcept
{
    const auto found = std::ranges::find(folders, id, &SongFavoriteFolder::id);
    return found == folders.end() ? nullptr : &*found;
}
const SongFavoriteFolder *SongFavoritesValues::FindName(std::wstring_view name) const noexcept
{
    const auto found = std::ranges::find_if(folders, [name](const auto &folder) { return SameName(folder.name, name); });
    return found == folders.end() ? nullptr : &*found;
}
bool SongFavoritesValues::SameName(std::wstring_view first, std::wstring_view second) noexcept
{
    const bool fits = first.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max()) &&
                      second.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max());
    return fits && CompareStringOrdinal(first.data(), static_cast<int>(first.size()), second.data(),
                                        static_cast<int>(second.size()), TRUE) == CSTR_EQUAL;
}
std::variant<std::wstring, std::string> SongFavoritesValues::CheckFolderName(std::wstring_view name)
{
    while (!name.empty() && std::iswspace(name.front())) name.remove_prefix(1);
    while (!name.empty() && std::iswspace(name.back())) name.remove_suffix(1);
    if (name.empty() || std::ranges::any_of(name, [](wchar_t ch) { return ch < 32; }))
        return "Enter a collection name without control characters.";
    return std::wstring{name};
}
std::optional<std::string> SongFavoritesValues::NameProblem(std::wstring_view name,
                                                            const std::optional<std::uint64_t> except) const
{
    const auto *found = FindName(name);
    if (found && found->id != except) return "Another collection already has this name.";
    return std::nullopt;
}
std::variant<std::uint64_t, std::string> SongFavoritesValues::Create(std::wstring name)
{
    auto checked = CheckFolderName(name);
    if (auto *problem = std::get_if<std::string>(&checked)) return std::move(*problem);
    name = std::move(std::get<std::wstring>(checked));
    if (auto problem = NameProblem(name)) return std::move(*problem);
    if (nextId == 0 || nextId == std::numeric_limits<std::uint64_t>::max())
        return "Collection ID capacity reached.";
    const auto id = nextId;
    folders.push_back({id, std::move(name), {}});
    ++nextId;
    return id;
}
std::optional<std::string> SongFavoritesValues::Rename(std::uint64_t id, std::wstring name)
{
    auto *folder = Find(id);
    if (!folder) return "The collection does not exist.";
    auto checked = CheckFolderName(name);
    if (auto *problem = std::get_if<std::string>(&checked)) return std::move(*problem);
    name = std::move(std::get<std::wstring>(checked));
    if (auto problem = NameProblem(name, id)) return problem;
    folder->name = std::move(name);
    return std::nullopt;
}
void SongFavoritesValues::Remove(std::uint64_t id)
{
    std::erase_if(folders, [id](const auto &folder) { return folder.id == id; });
}
std::optional<std::string> SongFavoritesValues::SetMembership(std::uint64_t id, const std::string &chartHash, bool member,
                                                              SongCollectionChart label)
{
    auto *folder = Find(id);
    if (!folder || !IsChartHash(chartHash)) return "Select a pattern and a collection.";
    if (member) folder->charts.insert_or_assign(chartHash, std::move(label));
    else folder->charts.erase(chartHash);
    return std::nullopt;
}
std::variant<std::uint64_t, std::string> SongFavoritesValues::Merge(SongFavoriteFolder collection)
{
    auto checked = CheckFolderName(collection.name);
    if (auto *problem = std::get_if<std::string>(&checked)) return std::move(*problem);
    collection.name = std::move(std::get<std::wstring>(checked));
    if (const auto *same = FindName(collection.name))
    {
        auto *into = Find(same->id);
        JoinCharts(*into, collection);
        return into->id;
    }
    auto created = Create(collection.name);
    if (const auto *id = std::get_if<std::uint64_t>(&created)) Find(*id)->charts = std::move(collection.charts);
    return created;
}

std::wstring SongFavorites::CollectionFileStem(std::wstring_view name)
{
    std::wstring stem;
    for (const wchar_t ch : name)
        stem.push_back(ch < 32 || std::wstring_view(L"<>:\"/\\|?*").find(ch) != std::wstring_view::npos ? L'_' : ch);
    constexpr std::size_t MaximumLength = 100;
    if (stem.size() > MaximumLength)
    {
        stem.resize(MaximumLength);
        // Do not leave half of a surrogate pair at the end.
        if (IS_HIGH_SURROGATE(stem.back())) stem.pop_back();
    }
    while (!stem.empty() && (stem.back() == L' ' || stem.back() == L'.')) stem.pop_back();
    while (!stem.empty() && stem.front() == L' ') stem.erase(stem.begin());
    if (stem.empty()) return L"Collection";
    return IsDeviceName(stem) ? L"_" + stem : stem;
}
std::variant<SongFavoriteFolder, std::string> SongFavorites::ReadCollectionFile(const std::filesystem::path &path)
{
    const auto source = ReadWholeFile(path);
    if (!source) return "Cannot open " + Utf8Text(path.filename().wstring()) + ".";
    auto collection = ReadSongCollectionJson(*source);
    if (!collection) return std::string(InvalidCollectionFile);
    return std::move(*collection);
}
std::optional<std::string> SongFavorites::WriteCollectionFile(const std::filesystem::path &path,
                                                              const SongFavoriteFolder &collection)
{
    const auto source = WriteSongCollectionJson(collection);
    if (!source) return std::string(InvalidCollectionFile);
    return ReplaceFile(path, *source);
}

struct SongFavorites::Scan
{
    SongFavoritesValues values;
    std::map<std::uint64_t, std::vector<std::filesystem::path>> files;
    std::set<std::filesystem::path> unreadable;
    std::wstring skipped;
};

std::variant<SongFavorites::Scan, std::string> SongFavorites::ScanDirectory(const std::filesystem::path &directory) const
{
    Scan scan;
    scan.values.nextId = values_.nextId;
    std::error_code error;
    const bool exists = std::filesystem::exists(directory, error);
    if (error) return FileSystemProblem(error, directory);
    if (!exists) return scan;
    std::vector<std::filesystem::path> paths;
    for (std::filesystem::directory_iterator entry(directory, error), end; !error && entry != end; entry.increment(error))
        if (IsJsonFile(*entry)) paths.push_back(entry->path());
    if (error) return FileSystemProblem(error, directory);
    std::ranges::sort(paths, {}, FileKey);
    for (const auto &path : paths)
    {
        auto read = ReadCollectionFile(path);
        auto *readCollection = std::get_if<SongFavoriteFolder>(&read);
        if (!readCollection)
        {
            scan.unreadable.insert(path);
            scan.skipped += (scan.skipped.empty() ? L"" : L", ") + path.filename().wstring();
            continue;
        }
        auto &collection = *readCollection;
        if (const auto *same = scan.values.FindName(collection.name))
        {
            // Two files with one name (a shared copy dropped in, say) are one collection. The file
            // named after its collection leads: saving keeps it and folds the others into it.
            auto &joined = *scan.values.Find(same->id);
            JoinCharts(joined, collection);
            auto &joinedFiles = scan.files[same->id];
            const bool ownFile = FileKey(path) == FileKey(CollectionFileStem(collection.name) + L".json");
            if (!ownFile)
            {
                joinedFiles.push_back(path);
                continue;
            }
            joinedFiles.insert(joinedFiles.begin(), path);
            joined.name = collection.name;
            continue;
        }
        // A collection keeps its id across reloads so the chosen tab stays chosen.
        const auto *known = values_.FindName(collection.name);
        collection.id = known ? known->id : scan.values.nextId++;
        scan.files[collection.id].push_back(path);
        scan.values.folders.push_back(std::move(collection));
    }
    std::ranges::sort(scan.values.folders, NameBefore);
    return scan;
}

namespace
{
    // The first free file name for a collection: its stem, then "stem (2)", "stem (3)"... A file of its own may be
    // reused; a name another collection holds, a file that could not be read and any other file there are never
    // written over. Why no name could be checked, when the folder cannot be read.
    std::variant<std::filesystem::path, std::string> FreeCollectionPath(const std::filesystem::path &directory,
                                                                        const std::wstring &stem,
                                                                        const std::set<std::wstring> &own,
                                                                        const std::set<std::wstring> &taken)
    {
        for (int copy = 1;; ++copy)
        {
            auto path = directory / (copy == 1 ? stem + L".json" : stem + L" (" + std::to_wstring(copy) + L").json");
            const auto key = FileKey(path);
            if (own.contains(key)) return path;
            if (taken.contains(key)) continue;
            std::error_code error;
            const bool exists = std::filesystem::exists(path, error);
            if (error) return FileSystemProblem(error, path);
            if (!exists) return path;
        }
    }
} // namespace

std::optional<std::string> SongFavorites::WriteChanges(const std::filesystem::path &directory,
                                                       SongFavoritesValues &candidate)
{
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) return FileSystemProblem(error, directory);
    // Never write over a file that someone still owns or that could not be read.
    std::set<std::wstring> taken;
    for (const auto &path : unreadable_) taken.insert(FileKey(path));
    for (const auto &[id, paths] : files_)
        for (const auto &path : paths) taken.insert(FileKey(path));
    std::map<std::uint64_t, std::vector<std::filesystem::path>> next;
    std::vector<const SongFavoriteFolder *> changed;
    for (const auto &folder : candidate.folders)
    {
        const auto *old = values_.Find(folder.id);
        const auto owned = files_.find(folder.id);
        const bool hasFile = owned != files_.end() && !owned->second.empty();
        const bool sameName = old && old->name == folder.name;
        if (sameName && hasFile)
        {
            next[folder.id] = {owned->second.front()};
            const bool sameCharts = old->charts == folder.charts;
            if (!sameCharts || owned->second.size() > 1) changed.push_back(&folder);
            continue;
        }
        // A renamed collection may reuse its own file (a change of letter case, say).
        std::set<std::wstring> own;
        if (owned != files_.end())
            for (const auto &path : owned->second) own.insert(FileKey(path));
        auto free = FreeCollectionPath(directory, CollectionFileStem(folder.name), own, taken);
        if (auto *problem = std::get_if<std::string>(&free)) return std::move(*problem);
        const auto &path = std::get<std::filesystem::path>(free);
        taken.insert(FileKey(path));
        next[folder.id] = {path};
        changed.push_back(&folder);
    }
    for (const auto *folder : changed)
        if (auto problem = WriteCollectionFile(next[folder->id].front(), *folder)) return problem;
    // Every collection is on disk now; only then do the files it no longer uses go.
    std::wstring stale;
    for (const auto &[id, paths] : files_)
        for (const auto &path : paths)
        {
            const auto kept = next.find(id);
            if (kept != next.end() && FileKey(kept->second.front()) == FileKey(path)) continue;
            if (!DeleteFileW(path.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND)
                stale += (stale.empty() ? L"" : L", ") + path.filename().wstring();
        }
    std::ranges::sort(candidate.folders, NameBefore);
    values_ = candidate;
    files_ = std::move(next);
    if (!stale.empty()) return "Cannot remove the old collection files: " + Utf8Text(stale);
    return std::nullopt;
}

std::optional<std::string> SongFavorites::MoveLegacyFile(const std::filesystem::path &legacyFile)
{
    const auto source = ReadWholeFile(legacyFile);
    if (!source) return "Cannot open " + Utf8Text(legacyFile.filename().wstring()) + ".";
    const auto folders = ReadLegacyFavoritesJson(*source);
    if (!folders) return std::string(InvalidCollectionFile);
    auto candidate = values_;
    for (const auto &legacy : *folders)
    {
        SongFavoriteFolder collection{0, legacy.name, {}};
        for (const auto &key : legacy.patternPaths)
        {
            // A chart that is gone has no hash; favorites.v1.json still lists it.
            const auto chart = WidePath(key);
            std::error_code unreadable;
            if (!std::filesystem::exists(chart, unreadable))
                continue;
            // Removed or unreadable after the check: skipped like a missing chart.
            if (auto hash = TryChartFileHash(chart))
                collection.charts.emplace(std::move(*hash), SongCollectionChart{});
        }
        auto merged = candidate.Merge(std::move(collection));
        if (auto *problem = std::get_if<std::string>(&merged)) return std::move(*problem);
    }
    if (auto problem = WriteChanges(*directory_, candidate)) return problem; // Load moves it only with a folder.
    const auto folder = legacyFile.parent_path();
    auto kept = folder / L"favorites.v1.json";
    std::error_code error;
    for (int copy = 2; std::filesystem::exists(kept, error); ++copy)
        kept = folder / (L"favorites.v1 (" + std::to_wstring(copy) + L").json");
    if (error) return FileSystemProblem(error, kept);
    if (!MoveFileExW(legacyFile.c_str(), kept.c_str(), MOVEFILE_WRITE_THROUGH))
        return "The collections were moved, but favorites.json could not be renamed.";
    return std::nullopt;
}

std::optional<std::string> SongFavorites::Load()
{
    ++revision_;
    blocked_.reset();
    if (!directory_)
    {
        loadWarning_.reset();
        return std::nullopt;
    }
    auto scanned = ScanDirectory(*directory_);
    if (auto *problem = std::get_if<std::string>(&scanned))
    {
        blocked_ = std::move(*problem);
        return blocked_;
    }
    auto &scan = std::get<Scan>(scanned);
    values_ = std::move(scan.values);
    files_ = std::move(scan.files);
    unreadable_ = std::move(scan.unreadable);
    loadWarning_.reset();
    if (!scan.skipped.empty())
        loadWarning_ = "Skipped unreadable collection files: " + Utf8Text(scan.skipped);
    // A favorites.json that cannot even be looked at is tried again next time, like one that did not move.
    std::error_code unknown;
    if (!legacyFile_ || !std::filesystem::exists(*legacyFile_, unknown))
        return loadWarning_;
    if (auto moved = MoveLegacyFile(*legacyFile_))
    {
        // favorites.json stays where it is and is tried again next time.
        const auto problem = "favorites.json was not moved: " + *moved;
        loadWarning_ = loadWarning_ ? *loadWarning_ + " " + problem : problem;
    }
    return loadWarning_;
}

std::optional<std::string> SongFavorites::Save(SongFavoritesValues candidate)
{
    // Collections that did not load are never overwritten; the load warning says why.
    if (blocked_)
        return blocked_;
    std::optional<std::string> problem;
    if (!AreValidSongFavorites(candidate))
        problem = std::string(InvalidCollectionFile);
    else if (directory_)
        problem = WriteChanges(*directory_, candidate);
    else
    {
        std::ranges::sort(candidate.folders, NameBefore);
        values_ = std::move(candidate);
    }
    if (!problem)
    {
        ++revision_;
        return std::nullopt;
    }
    // Some files may already be written: show what is on disk now.
    if (directory_)
        static_cast<void>(Load());
    return problem;
}
