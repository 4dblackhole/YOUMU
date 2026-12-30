#include "Catalog/OsuCatalog.h"
#include "Catalog/CatalogIndexFile.h"
#include "Catalog/CatalogScan.h"
#include "Catalog/ChartHash.h"
#include "Catalog/OrderedReads.h"
#include "Catalog/OsuChartFile.h"
#include "Utf8/Utf8.h"

#include <algorithm>
#include <cwctype>
#include <functional>
#include <iterator>
#include <map>
#include <system_error>
#include <thread>
#include <unordered_set>
#include <utility>

using namespace catalog_scan;

namespace
{
    // The schema and the revision are of the list; what a chart plays as is counted apart (ReadIndex).
    constexpr CatalogIndexVersion Version{0x315553554d554f59 /* YOUMUSU1 */, OsuListCacheSchema, OsuListRevision};

    // osu! and Windows find a file in any case.
    [[nodiscard]] std::wstring AudioKey(const std::filesystem::path &audio)
    {
        auto key = audio.lexically_normal().generic_wstring();
        std::ranges::transform(key, key.begin(),
                               [](const wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        return key;
    }

    // What stands for the song in the list: the audio file it names, or the folder for charts that name none.
    [[nodiscard]] std::filesystem::path SongKey(const std::filesystem::path &folder, const std::filesystem::path &audio)
    {
        return audio.empty() ? folder : folder / audio;
    }

    void PlaceChart(SongCatalogPattern &chart, const std::filesystem::path &path)
    {
        chart.patternPath = path;
        chart.pattern.sourcePath = path;
        if (!chart.pattern.backgroundFile.empty())
            chart.backgroundPath = path.parent_path() / chart.pattern.backgroundFile;
    }
} // namespace

OsuCatalog::OsuCatalog(std::optional<std::filesystem::path> cacheFile, std::unique_ptr<const IOsuListReader> reader,
                       const std::optional<std::size_t> readThreads)
    : cacheFile_(std::move(cacheFile)), reader_(std::move(reader)),
      readThreads_(readThreads.value_or(CatalogReadThreads(std::thread::hardware_concurrency())))
{
}

SongCatalogLoadResult OsuCatalog::Load(const std::filesystem::path &songsRoot, std::stop_token stop,
                                       ProgressHandler progress)
{
    SongCatalogLoadResult result;
    if (ChartLoadStopped(stop))
        return CancelledCatalog();
    if (root_ != songsRoot)
    {
        files_.clear();
        dirty_ = false;
        root_ = songsRoot;
        ReadIndex();
    }
    if (!RootIsThere(songsRoot, result))
        return result;
    result.cancelled = !LoadFolders(songsRoot, stop, progress, result);
    if (!result.cancelled)
        SortSongs(result.songs);
    if (dirty_)
        WriteIndex();
    return result;
}

// False after a stop. What was read until then is in the cache.
bool OsuCatalog::LoadFolders(const std::filesystem::path &songsRoot, std::stop_token stop,
                             const ProgressHandler &progress, SongCatalogLoadResult &result)
{
    std::vector<Folder> folders;
    if (!Discover(songsRoot, stop, folders, result))
        return false;
    PruneDeleted(folders);

    // One item is one folder: its files lie together on the disk, and its songs are known once all of them are read.
    std::vector<std::vector<std::reference_wrapper<const std::filesystem::directory_entry>>> changed;
    std::vector<bool> isChanged;
    isChanged.reserve(folders.size());
    for (const auto &folder : folders)
    {
        std::vector<std::reference_wrapper<const std::filesystem::directory_entry>> files;
        std::ranges::copy_if(folder.files, std::back_inserter(files),
                             [this](const auto &file) { return !IsCurrent(file); });
        isChanged.push_back(!files.empty());
        if (!files.empty())
            changed.push_back(std::move(files));
    }
    OrderedReads<std::vector<FileRead>> reads(
        changed.size(), readThreads_,
        [&](const std::size_t item)
        {
            std::vector<FileRead> read;
            read.reserve(changed[item].size());
            for (const auto &file : changed[item])
            {
                // A folder may hold a hundred charts. What a stop leaves unread is dropped with the whole item (Next).
                if (ChartLoadStopped(stop))
                    break;
                read.push_back(ReadFile(file));
            }
            return read;
        },
        stop);
    for (std::size_t index = 0; index < folders.size(); ++index)
    {
        auto read = isChanged[index] ? reads.Next() : std::nullopt;
        if (ChartLoadStopped(stop))
            return false;
        for (auto &file : read.value_or(std::vector<FileRead>{}))
            Keep(std::move(file), result);
        for (auto &song : SongsOf(folders[index]))
        {
            result.songs.push_back(std::move(song));
            if (progress)
                progress(result.songs.back());
        }
    }
    result.discoveredMusicFiles = result.songs.size();
    return true;
}

bool OsuCatalog::Discover(const std::filesystem::path &songsRoot, const std::stop_token &stop,
                          std::vector<Folder> &folders, SongCatalogLoadResult &result)
{
    const auto add = [&](const std::filesystem::path &folder, std::vector<std::filesystem::directory_entry> files)
    {
        std::erase_if(files, [](const auto &file) { return !IsOsuChartFile(file.path()) || IsDirectory(file); });
        if (files.empty())
            return;
        result.discoveredOsuFiles += files.size();
        folders.push_back({folder, std::move(files)});
    };
    const auto entries = ListDirectory(songsRoot, result);
    add(songsRoot, entries); // The Songs folder may be one beatmap's folder itself.
    for (const auto &entry : entries)
    {
        if (ChartLoadStopped(stop))
            return false;
        if (IsDirectory(entry))
            add(entry.path(), ListDirectory(entry.path(), result));
    }
    return true;
}

// Cached entries whose file is gone (not discovered, and confirmed missing) leave the cache.
void OsuCatalog::PruneDeleted(const std::span<const Folder> folders)
{
    std::unordered_set<std::filesystem::path> discovered;
    for (const auto &folder : folders)
        for (const auto &file : folder.files)
            discovered.insert(file.path());
    dirty_ |= std::erase_if(files_,
                            [&discovered](const auto &entry)
                            {
                                if (discovered.contains(entry.first))
                                    return false;
                                std::error_code error;
                                const bool exists = std::filesystem::exists(entry.first, error);
                                return !exists && !error;
                            }) != 0;
}

bool OsuCatalog::IsCurrent(const std::filesystem::directory_entry &file) const
{
    const auto found = files_.find(file.path());
    if (found == files_.end())
        return false;
    return TimesOf(file) == FileTimes{found->second.modified, found->second.size};
}

OsuCatalog::FileRead OsuCatalog::ReadFile(const std::filesystem::directory_entry &file) const
{
    FileRead read{.path = file.path()};
    // The times come first: a file that changes while it is read then looks changed to the next scan.
    const auto times = TimesOf(file);
    auto text = ReadOsuChartFile(read.path);
    if (auto *const unread = std::get_if<Diagnostic>(&text))
    {
        read.refused = std::move(*unread);
        return read;
    }
    if (!times)
        return read;
    auto &[bytes, hash] = std::get<OsuChartText>(text);
    auto [audio, chart] = reader_->Read(bytes, read.path);
    read.file = CachedFile{times->modified, times->size, std::move(audio), {}};
    if (!chart)
        return read;
    if (auto *const refused = std::get_if<Diagnostic>(&*chart))
    {
        read.refused = std::move(*refused);
        return read;
    }
    auto &listed = read.file->listed.emplace(std::get<OsuListedChart>(std::move(*chart)));
    listed.chart.chartHash = std::move(hash);
    return read;
}

void OsuCatalog::Keep(FileRead read, SongCatalogLoadResult &result)
{
    if (read.refused)
        result.diagnostics.push_back(std::move(*read.refused));
    dirty_ = true;
    if (read.file)
        files_.insert_or_assign(read.path, std::move(*read.file));
    else
        files_.erase(read.path);
}

bool OsuCatalog::HasSeveralAudios(const Folder &folder) const
{
    std::optional<std::wstring> first;
    for (const auto &file : folder.files)
    {
        const auto found = files_.find(file.path());
        if (found == files_.end())
            continue;
        auto key = AudioKey(utf8::PathFromUtf8Lossy(found->second.audio));
        if (!first)
            first = std::move(key);
        else if (key != *first)
            return true;
    }
    return false;
}

std::vector<SongCatalogEntry> OsuCatalog::SongsOf(const Folder &folder) const
{
    struct Chart
    {
        std::reference_wrapper<const std::filesystem::path> path;
        std::reference_wrapper<const OsuListedChart> listed;
    };
    std::vector<Chart> listed;
    for (const auto &file : folder.files)
        if (const auto found = files_.find(file.path()); found != files_.end() && found->second.listed)
            listed.push_back({file.path(), *found->second.listed});
    const auto isBlank = [](const Chart &chart) { return chart.listed.get().blank; };
    if (std::ranges::any_of(listed, isBlank) && HasSeveralAudios(folder))
        std::erase_if(listed, isBlank);
    // The charts by the audio file they name; the file order (by path) decides between charts of one name.
    std::map<std::wstring, std::vector<Chart>> songs;
    for (const auto &chart : listed)
        songs[AudioKey(chart.listed.get().music.audioFile)].push_back(chart);
    std::vector<SongCatalogEntry> entries;
    entries.reserve(songs.size());
    for (auto &[key, charts] : songs)
    {
        std::ranges::stable_sort(charts, {}, [](const Chart &chart) -> const std::string &
                                 { return chart.listed.get().chart.pattern.name; });
        // Charts of one song may name it differently; the first one speaks for it.
        SongCatalogEntry song;
        song.music = charts.front().listed.get().music;
        song.metadataPath = SongKey(folder.path, song.music.audioFile);
        song.songsRoot = root_;
        song.folder = folder.path;
        song.osu = true;
        std::error_code error;
        if (!song.music.audioFile.empty() && std::filesystem::is_regular_file(song.metadataPath, error))
            song.audioPath = song.metadataPath;
        song.patterns.reserve(charts.size());
        for (const auto &chart : charts)
        {
            song.patterns.push_back(chart.listed.get().chart);
            PlaceChart(song.patterns.back(), chart.path);
        }
        entries.push_back(std::move(song));
    }
    return entries;
}

void OsuCatalog::ReadIndex()
{
    // An optional, disposable index: anything but a whole, consistent file of this folder is ignored.
    const auto bytes = cacheFile_ ? ReadCatalogIndex(*cacheFile_, Version) : std::nullopt;
    if (!bytes)
        return;
    CatalogIndexReader in{*bytes};
    if (in.Path() != root_ || in.Number<std::uint32_t>() != OsuReadingRevision)
        return;
    Files files;
    const auto count = in.Count();
    files.reserve(count);
    for (std::uint32_t index = 0; index < count && !in.failed; ++index)
    {
        auto path = in.Path();
        CachedFile file{.modified = in.Time(), .size = in.Number<std::uint64_t>()};
        file.audio = in.Text();
        if (in.Flag())
        {
            auto &[music, chart, blank] = file.listed.emplace();
            blank = in.Flag();
            in.Document(music);
            in.Document(chart.pattern);
            chart.noteCount = in.Optional<std::size_t>();
            chart.bpmRange = in.OptionalRange();
            chart.chartLengthSeconds = in.Optional<double>();
            chart.chartEndSeconds = in.Optional<double>();
            chart.chartHash = in.Hash();
        }
        files.emplace(std::move(path), std::move(file));
    }
    if (!in.failed && in.bytes.empty())
        files_ = std::move(files);
}

void OsuCatalog::WriteIndex()
{
    if (!cacheFile_)
        return;
    CatalogIndexWriter out;
    out.Path(root_);
    out.Number(OsuReadingRevision);
    out.Count(files_.size());
    for (const auto &[path, file] : files_)
    {
        out.Path(path);
        out.Time(file.modified);
        out.Number(static_cast<std::uint64_t>(file.size));
        out.Text(file.audio);
        out.Number(static_cast<std::uint8_t>(file.listed.has_value()));
        if (!file.listed)
            continue;
        const auto &[music, chart, blank] = *file.listed;
        out.Number(static_cast<std::uint8_t>(blank));
        out.Document(music);
        out.Document(chart.pattern);
        out.Optional(chart.noteCount);
        out.Optional(chart.bpmRange);
        out.Optional(chart.chartLengthSeconds);
        out.Optional(chart.chartEndSeconds);
        out.Hash(chart.chartHash);
    }
    // A payload the format cannot hold, or a file that cannot be written, is tried again after the next scan.
    if (!out.failed && WriteCatalogIndex(*cacheFile_, Version, out.bytes))
        dirty_ = false;
}
