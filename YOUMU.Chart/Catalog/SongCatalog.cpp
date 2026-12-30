#include "Catalog/SongCatalog.h"
#include "Catalog/CatalogScan.h"
#include "Catalog/ChartHash.h"
#include "Catalog/OrderedReads.h"
#include "Catalog/OsuChartFile.h"

#include "Catalog/SongLayout.h"
#include "Parsing/ChartParser.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using namespace catalog_scan;

namespace
{
    void AppendDiagnostics(
        std::vector<Diagnostic>& destination,
        const std::vector<Diagnostic>& source)
    {
        destination.insert(
            destination.end(),
            source.begin(), source.end());
    }

    void AddCatalogWarning(
        SongCatalogLoadResult& result,
        const std::filesystem::path& path,
        std::string message)
    {
        result.diagnostics.push_back({
            DiagnosticSeverity::Warning,
            {path, 1, 1},
            std::move(message)});
    }

    struct SongFolderFiles final
    {
        std::filesystem::path folder;
        // Set only when the Music folder holds exactly one YMM.
        std::optional<std::filesystem::directory_entry> music;
        std::vector<std::filesystem::directory_entry> patterns;
    };

    struct CatalogFiles final
    {
        std::vector<SongFolderFiles> songs;
        std::map<std::filesystem::path, std::filesystem::directory_entry> metadata;
        std::size_t musicCount{};
        std::size_t patternCount{};
    };

    // Music holds the song's single YMM; a second YMM would make the song ambiguous.
    void DiscoverMusic(SongFolderFiles& song, CatalogFiles& files, SongCatalogLoadResult& result)
    {
        const auto musicFolder = song.folder / SongLayout::MusicFolder;
        std::size_t count{};
        if (IsDirectory(musicFolder))
            for (const auto& entry : ListDirectory(musicFolder, result))
            {
                if (FileExtension(entry, result) != L".ymm")
                    continue;
                ++count;
                song.music = entry;
                files.metadata.emplace(entry.path(), entry);
            }
        files.musicCount += count;
        if (count == 1)
            return;
        song.music.reset();
        AddError(result, musicFolder, count == 0
            ? "The song folder needs one YMM file in its Music folder."
            : "The song folder's Music folder holds more than one YMM file.");
    }

    // Patterns are read from Chart/<chart set>/ only; the set folder's name carries no meaning.
    void DiscoverCharts(SongFolderFiles& song, CatalogFiles& files, SongCatalogLoadResult& result)
    {
        for (const auto& set : ListDirectory(song.folder / SongLayout::ChartFolder, result))
        {
            if (!IsDirectory(set))
            {
                if (FileExtension(set, result) == L".ymp")
                    result.diagnostics.push_back({DiagnosticSeverity::Warning, {set.path(), 1, 1},
                        "Skipped a YMP outside a chart set folder; it belongs in Chart/<chart set>/."});
                continue;
            }
            for (const auto& entry : ListDirectory(set.path(), result))
            {
                const std::wstring extension = FileExtension(entry, result);
                if (extension == L".ymp")
                    song.patterns.push_back(entry);
                if (extension == L".ymp" || extension == L".yme")
                    files.metadata.emplace(entry.path(), entry);
            }
        }
        files.patternCount += song.patterns.size();
    }

    // Whether the Songs folder has .osu charts where OsuCatalog looks for them. What cannot be read is that one's to say.
    [[nodiscard]] bool HasOsuCharts(const std::vector<std::filesystem::directory_entry>& entries, const std::stop_token& stop)
    {
        const auto isChart = [](const std::filesystem::directory_entry& entry) { return IsOsuChartFile(entry.path()); };
        if (std::ranges::any_of(entries, isChart))
            return true;
        SongCatalogLoadResult unread;
        return std::ranges::any_of(entries, [&](const std::filesystem::directory_entry& entry)
        {
            const bool listed = !ChartLoadStopped(stop) && IsDirectory(entry);
            return listed && std::ranges::any_of(ListDirectory(entry.path(), unread), isChart);
        });
    }

    // Every direct child of Songs is one song folder (SongLayout). Nothing is searched recursively,
    // so a pattern's song is decided by where the file is, not by a reference inside it.
    [[nodiscard]] CatalogFiles DiscoverCatalogFiles(
        const std::filesystem::path& songsRoot,
        SongCatalogLoadResult& result, std::stop_token stop)
    {
        CatalogFiles files;
        const auto entries = ListDirectory(songsRoot, result);
        // Among .osu charts a folder that is no song folder is nothing to tell the player of. Looked up when one is met.
        std::optional<bool> hasOsuCharts;
        for (const auto& entry : entries)
        {
            if (ChartLoadStopped(stop))
                break;
            if (!IsDirectory(entry))
                continue;
            SongFolderFiles song{entry.path()};
            const bool hasChart = IsDirectory(song.folder / SongLayout::ChartFolder);
            if (!hasChart && !IsDirectory(song.folder / SongLayout::MusicFolder))
            {
                if (!hasOsuCharts)
                    hasOsuCharts = HasOsuCharts(entries, stop);
                if (*hasOsuCharts)
                    continue;
                result.diagnostics.push_back({DiagnosticSeverity::Warning, {song.folder, 1, 1},
                    "Skipped a folder that is not a song folder: it has no Music or Chart folder."});
                continue;
            }
            DiscoverMusic(song, files, result);
            if (hasChart)
                DiscoverCharts(song, files, result);
            files.songs.push_back(std::move(song));
        }
        return files;
    }
}

std::size_t SongCatalogLoadResult::PatternCount() const noexcept
{
    std::size_t count{};
    for (const SongCatalogEntry& song : songs)
    {
        count += song.patterns.size();
    }
    return count;
}

bool SongCatalogLoadResult::Succeeded() const noexcept
{
    return std::ranges::none_of(
        diagnostics,
        [](const Diagnostic& diagnostic)
        {
            return diagnostic.severity == DiagnosticSeverity::Error;
        });
}

SongCatalogLoadResult MergeCatalogs(std::vector<SongCatalogLoadResult> folders)
{
    const auto append = [](auto& all, auto& more)
    { all.insert(all.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end())); };
    SongCatalogLoadResult merged;
    for (auto& folder : folders)
    {
        append(merged.songs, folder.songs);
        append(merged.diagnostics, folder.diagnostics);
        append(merged.missingRoots, folder.missingRoots);
        merged.discoveredMusicFiles += folder.discoveredMusicFiles;
        merged.discoveredPatternFiles += folder.discoveredPatternFiles;
        merged.discoveredOsuFiles += folder.discoveredOsuFiles;
        merged.cancelled |= folder.cancelled;
    }
    // One folder is in order already.
    if (folders.size() > 1)
        SortSongs(merged.songs);
    return merged;
}

// Cancellation is checked between the stages (the index, discovery, each song, each pattern, the index write)
// and returns a cancelled result; files parsed before the stop stay valid entries of the cache.
SongCatalogLoadResult SongCatalog::Load(
    const std::filesystem::path& songsRoot, std::stop_token stop,
    ProgressHandler progress)
{
    if (ChartLoadStopped(stop))
        return CancelledCatalog();
    if (metadataOnly_ && cachedRoot_ != songsRoot)
    {
        musicCache_.clear();
        patternCache_.clear();
        effectCache_.clear();
        if (cacheFile_)
            ReadIndex(*cacheFile_, songsRoot);
    }
    cachedRoot_ = songsRoot;
    SongCatalogLoadResult result;
    if (!RootIsThere(songsRoot, result))
        return result;

    const ChartParser parser;
    CatalogFiles files = DiscoverCatalogFiles(songsRoot, result, stop);
    if (ChartLoadStopped(stop))
        return CancelledCatalog();
    PruneDeletedCache(files.metadata);
    result.discoveredMusicFiles = files.musicCount;
    result.discoveredPatternFiles = files.patternCount;

    // Load every song's YMM first so list rows appear before their patterns. A song folder
    // whose YMM is unusable has already reported why, so its patterns are not read.
    std::vector<SongFiles> songs;
    for (const auto &folder : files.songs)
        if (folder.music)
            songs.push_back({*folder.music, folder.patterns});
    std::vector<SongPatterns> patterns;
    if (!LoadSongs(songs, parser, stop, progress, result, patterns) ||
        !LoadPatterns(patterns, files.metadata, parser, stop, progress, result))
        return CancelledCatalog();

    for (auto &song : result.songs)
        SortPatterns(song.patterns);
    SortSongs(result.songs);
    // A cancelled scan leaves the index for the next one to write (it stays dirty).
    if (ChartLoadStopped(stop))
        return CancelledCatalog();
    if (metadataOnly_ && cacheDirty_ && cacheFile_)
        WriteIndex(*cacheFile_, songsRoot);
    return result;
}

// Cached entries whose file is gone (not discovered, and confirmed missing) leave the cache.
void SongCatalog::PruneDeletedCache(const DiscoveredFiles& discovered)
{
    const auto deleted = [&discovered](const auto &entry)
    {
        if (discovered.contains(entry.first)) return false;
        std::error_code error;
        const bool exists = std::filesystem::exists(entry.first, error);
        return !exists && !error;
    };
    cacheDirty_ |= std::erase_if(musicCache_, deleted) != 0;
    cacheDirty_ |= std::erase_if(patternCache_, deleted) != 0;
    cacheDirty_ |= std::erase_if(effectCache_, deleted) != 0;
}

// The songs of `songs` in that order, each published once it is listed; `patterns` gets the pattern files of the songs that
// were. False after a stop.
bool SongCatalog::LoadSongs(const std::span<const SongFiles> songs, const ChartParser& parser, std::stop_token stop,
    const ProgressHandler& progress, SongCatalogLoadResult& result, std::vector<SongPatterns>& patterns)
{
    std::vector<const CachedDocument<MusicDocument>*> current;
    std::vector<const std::filesystem::directory_entry*> changed;
    current.reserve(songs.size());
    for (const auto &song : songs)
    {
        current.push_back(CurrentMusic(song.music));
        if (!current.back())
            changed.push_back(&song.music.get());
    }
    OrderedReads<FileRead<MusicDocument>> reads(changed.size(), readThreads_,
        [&changed, &parser](const std::size_t item) { return ReadMusic(*changed[item], parser); }, stop);
    for (std::size_t index = 0; index < songs.size(); ++index)
    {
        auto read = current[index] ? std::nullopt : reads.Next();
        if (ChartLoadStopped(stop))
            return false;
        const auto &entry = read ? Keep(musicCache_, *read) : *current[index];
        std::optional<SongCatalogEntry> song = MakeSong(songs[index].music.get().path(), entry, result);
        if (!song)
            continue;
        song->songsRoot = cachedRoot_;
        patterns.push_back({result.songs.size(), songs[index].patterns});
        result.songs.push_back(std::move(*song));
        if (progress) progress(result.songs.back());
    }
    return true;
}

// The patterns of each listed song, in list and file order, each published once it is attached. False after a stop.
bool SongCatalog::LoadPatterns(const std::span<const SongPatterns> songs, const DiscoveredFiles& discovered,
    const ChartParser& parser, std::stop_token stop, const ProgressHandler& progress, SongCatalogLoadResult& result)
{
    // Every pattern is compared with its files before one of them is read again, so patterns that share a changed YME
    // are all read again. A pattern to read leaves the cache at once: a scan that stops early must not leave it there
    // next to a YME that another pattern brought up to date.
    std::vector<std::optional<PatternEntries>> current;
    std::vector<std::vector<const std::filesystem::directory_entry*>> changed;
    for (const auto &song : songs)
    {
        std::vector<const std::filesystem::directory_entry*> files;
        for (const auto &file : song.files.get())
        {
            current.push_back(CurrentPattern(file, discovered));
            if (current.back())
                continue;
            patternCache_.erase(file.path());
            files.push_back(&file);
        }
        if (!files.empty())
            changed.push_back(std::move(files));
    }
    // One item is one song: its files lie together on the disk, and a song's patterns are published together.
    OrderedReads<std::vector<PatternRead>> reads(changed.size(), readThreads_, [&](const std::size_t item)
    {
        std::vector<PatternRead> read;
        read.reserve(changed[item].size());
        for (const auto *file : changed[item])
            read.push_back(ReadPattern(*file, discovered, parser));
        return read;
    }, stop);
    auto entries = current.cbegin();
    for (const auto &song : songs)
    {
        const auto end = entries + static_cast<std::ptrdiff_t>(song.files.get().size());
        const bool unchanged = std::all_of(entries, end, [](const auto &entry) { return entry.has_value(); });
        auto read = unchanged ? std::nullopt : reads.Next();
        std::size_t nextRead{};
        for (const auto &file : song.files.get())
        {
            if (ChartLoadStopped(stop))
                return false;
            const PatternEntries files = *entries ? **entries : KeepPattern((*read)[nextRead++]);
            ++entries;
            auto pattern = MakePattern(file.path(), files, discovered, result);
            if (!pattern)
                continue;
            AddPattern(result.songs[song.song], std::move(*pattern), progress);
        }
    }
    return true;
}

void SongCatalog::AddPattern(SongCatalogEntry& song, SongCatalogPattern pattern, const ProgressHandler& progress)
{
    song.patterns.push_back(std::move(pattern));
    if (!progress)
        return;
    SongCatalogEntry delta;
    delta.metadataPath = song.metadataPath;
    delta.audioPath = song.audioPath;
    delta.music = song.music;
    delta.patterns.push_back(song.patterns.back());
    progress(std::move(delta));
}

// The song of one YMM, after its parse diagnostics; empty (with the reason reported) when the YMM is unusable. A song
// without a usable audio file stays, without its background sound.
std::optional<SongCatalogEntry> SongCatalog::MakeSong(
    const std::filesystem::path& path, const CachedDocument<MusicDocument>& entry, SongCatalogLoadResult& result)
{
    const auto &parsed = entry.parsed;
    AppendDiagnostics(result.diagnostics, parsed.diagnostics);
    if (!parsed.Succeeded())
        return std::nullopt;

    SongCatalogEntry song;
    song.metadataPath = path;
    song.folder = SongLayout::SongFolderOfMusic(path).value_or(std::filesystem::path{});
    song.music = parsed.document;
    if (parsed.document.audioFile.empty())
        return song;
    const auto audio = path.parent_path() / parsed.document.audioFile;
    std::error_code error;
    if (std::filesystem::is_regular_file(audio, error))
        song.audioPath = audio;
    else
        AddCatalogWarning(result, audio, "The referenced audio file is not there; the song has no background sound.");
    return song;
}

// One validated pattern with its counts and hash; empty (with the reason reported) when it or its YME is unusable.
std::optional<SongCatalogPattern> SongCatalog::MakePattern(const std::filesystem::path& path,
    const PatternEntries& entries, const DiscoveredFiles& discovered, SongCatalogLoadResult& result)
{
    const auto &entry = entries.pattern.get();
    const auto &parsed = entry.parsed;
    AppendDiagnostics(result.diagnostics, parsed.diagnostics);
    if (!parsed.Succeeded())
        return std::nullopt;

    SongCatalogPattern pattern;
    pattern.patternPath = path;
    if (!AttachPatternEffect(pattern, parsed.document, entries, discovered, result))
        return std::nullopt;
    pattern.pattern = parsed.document;
    pattern.backgroundPath = SongLayout::BackgroundPathOfPattern(path, parsed.document.backgroundFile);
    pattern.noteCount = entry.noteCount;
    pattern.bpmRange = entry.bpmRange;
    pattern.chartLengthSeconds = entry.chartLengthSeconds;
    pattern.chartEndSeconds = entry.chartEndSeconds;
    pattern.chartHash = entry.contentHash;
    return pattern;
}

// Checks the YME the pattern names (entries.effect is its entry), then sets its effectPath. False, with the reason reported, when
// the pattern cannot be used; true for a pattern without an effect file.
bool SongCatalog::AttachPatternEffect(SongCatalogPattern& pattern, const PatternDocument& document,
    const PatternEntries& entries, const DiscoveredFiles& discovered, SongCatalogLoadResult& result)
{
    const auto &path = pattern.patternPath;
    const std::filesystem::path effectPath =
        document.effectFile.empty() ? std::filesystem::path{} :
        (path.parent_path() / document.effectFile).lexically_normal();
    std::error_code effectError;
    const auto discoveredEffect = discovered.find(effectPath);
    const bool effectExists =
        discoveredEffect != discovered.end() ||
        (!effectPath.empty() && std::filesystem::exists(effectPath, effectError));
    if (effectError)
    {
        AddError(result, effectPath,
            "Unable to inspect the matching effect file: " +
                effectError.message());
        return false;
    }
    if (!effectPath.empty() && !effectExists)
    {
        AddError(result, effectPath, "Referenced Effect file was not found.");
        return false;
    }
    if (!effectExists)
    {
        return true;
    }
    std::error_code effectTypeError;
    if (discoveredEffect == discovered.end() && !std::filesystem::is_regular_file(
            effectPath,
            effectTypeError))
    {
        AddError(result, effectPath,
            effectTypeError
                ? "Unable to inspect the matching effect file: " +
                    effectTypeError.message()
                : "The matching effect path is not a regular file.");
        return false;
    }
    const auto &effect = entries.effect->get(); // A pattern that names a YME comes with its entry.
    AppendDiagnostics(result.diagnostics, effect.parsed.diagnostics);
    if (!effect.parsed.Succeeded())
    {
        return false;
    }
    pattern.effectPath = effectPath;
    pattern.effectHash = effect.contentHash;
    return true;
}

std::optional<std::string> ChartVersionOf(const SongCatalogPattern &pattern)
{
    if (!pattern.chartHash)
        return std::nullopt;
    if (IsOsuChartFile(pattern.patternPath))
        return OsuChartVersionOf(*pattern.chartHash);
    if (!pattern.effectPath)
        return ChartVersionOf(*pattern.chartHash, std::nullopt);
    if (!pattern.effectHash)
        return std::nullopt;
    return ChartVersionOf(*pattern.chartHash, *pattern.effectHash);
}

std::optional<std::filesystem::path> AudioPathOf(const SongCatalogEntry &song)
{
    if (song.audioPath.empty())
        return std::nullopt;
    return song.audioPath;
}
