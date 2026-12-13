#include "Catalog/SongCatalog.h"
#include "Catalog/ChartHash.h"

#include "Catalog/SongLayout.h"
#include "Parsing/ChartParser.h"
#include "Timing/MusicalTimeline.h"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace
{
    // The times of the first note and the last note entry, so a trailing long note counts to its end. Notes inside
    // removed timing spans do not play and are skipped. Song filter Length is their span; the song's length is the last.
    [[nodiscard]] std::optional<std::pair<RhythmTime, RhythmTime>> ChartNoteTimes(const MusicalTimeline &timeline,
                                                                                  const PatternDocument &pattern)
    {
        std::optional<RhythmTime> first, last;
        for (const auto &note : pattern.notes)
        {
            if (!timeline.IsPositionActive(note.position))
                continue;
            const auto time = timeline.Compile(note.position);
            first = first ? std::min(*first, time) : time;
            last = last ? std::max(*last, time) : time;
        }
        if (!first)
            return std::nullopt;
        return std::pair{*first, *last};
    }

    [[nodiscard]] std::string PathKey(
        const std::filesystem::path& path)
    {
        const std::u8string utf8 = path.lexically_normal().generic_u8string();
        std::string key(
            reinterpret_cast<const char*>(utf8.data()),
            utf8.size());
        std::ranges::transform(
            key,
            key.begin(),
            [](const unsigned char value)
            {
                return static_cast<char>(std::tolower(value));
            });
        return key;
    }

    [[nodiscard]] std::string DisplaySortKey(
        const SongCatalogEntry& song)
    {
        std::string value = song.music.names.empty()
            ? PathKey(song.metadataPath.stem())
            : song.music.names.front();
        std::ranges::transform(
            value,
            value.begin(),
            [](const unsigned char character)
            {
                return static_cast<char>(std::tolower(character));
            });
        return value;
    }

    void AppendDiagnostics(
        std::vector<Diagnostic>& destination,
        const std::vector<Diagnostic>& source)
    {
        destination.insert(
            destination.end(),
            source.begin(), source.end());
    }

    void AddCatalogError(
        SongCatalogLoadResult& result,
        const std::filesystem::path& path,
        std::string message)
    {
        result.diagnostics.push_back({
            DiagnosticSeverity::Error,
            {path, 1, 1},
            std::move(message)});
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

    [[nodiscard]] std::wstring LowercaseExtension(
        const std::filesystem::path& path)
    {
        std::wstring extension = path.extension().wstring();
        std::ranges::transform(
            extension,
            extension.begin(),
            [](const wchar_t character)
            {
                return static_cast<wchar_t>(std::towlower(character));
            });
        return extension;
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

    template <class Cache, class Parser>
    auto ParseChangedFile(Cache &cache, const std::filesystem::directory_entry &file, Parser parse,
                         bool &dirty, bool metadataOnly = false,
                         const std::function<std::optional<std::size_t>(const PatternDocument&)> &countNotes = {})
    {
        const auto &path = file.path();
        using Parsed = typename Cache::mapped_type::Parsed;
        const auto read = [&](auto modified, auto size)
        {
            auto parsed = parse(path);
            std::optional<std::size_t> noteCount;
            std::optional<std::pair<double, double>> bpmRange;
            std::optional<double> chartLength, chartEnd;
            std::optional<std::string> contentHash;
            if constexpr (requires { parsed.document.notes; })
            {
                try
                {
                    // An unreadable file has already failed parsing; it simply has no identity.
                    contentHash = TryChartFileHash(path);
                }
                catch (const std::exception &)
                {
                    // Hashing itself failed (CNG); the pattern still keeps its entry, without an identity.
                }
                if (parsed.Succeeded() && countNotes)
                    noteCount = countNotes(parsed.document);
                if (parsed.Succeeded())
                    try
                    {
                        const MusicalTimeline timeline(parsed.document, {});
                        bpmRange = timeline.BpmRange();
                        if (const auto times = ChartNoteTimes(timeline, parsed.document))
                        {
                            chartLength = std::chrono::duration<double>(times->second - times->first).count();
                            chartEnd = std::max(0.0, std::chrono::duration<double>(times->second).count());
                        }
                    }
                    catch (const std::exception &)
                    {
                        // Keep the parsed entry available when only its BPM summary fails.
                    }
                if (metadataOnly)
                {
                    decltype(parsed.document.notes){}.swap(parsed.document.notes);
                    decltype(parsed.document.timing){}.swap(parsed.document.timing);
                    decltype(parsed.document.systemBreakMeasures){}.swap(parsed.document.systemBreakMeasures);
                }
            }
            if constexpr (requires { parsed.document.commands; })
                if (metadataOnly) parsed.document = {};
            return typename Cache::mapped_type{modified, size,
                std::make_shared<const Parsed>(std::move(parsed)), noteCount, bpmRange, chartLength, chartEnd,
                std::move(contentHash)};
        };
        std::error_code error;
        const auto modified = file.last_write_time(error);
        if (error)
            return read(std::filesystem::file_time_type{}, std::uintmax_t{});
        const auto size = file.file_size(error);
        if (error)
            return read(std::filesystem::file_time_type{}, std::uintmax_t{});
        if (const auto found = cache.find(path);
            found != cache.end() && found->second.modified == modified && found->second.size == size)
            return found->second;
        auto entry = read(modified, size);
        cache.insert_or_assign(path, entry);
        dirty = true;
        return entry;
    }

    template <class Patterns, class Effects>
    void InvalidateChangedPatternEffect(Patterns& patterns, const Effects& effects,
        const std::filesystem::path& path)
    {
        const auto previous = patterns.find(path);
        if (previous == patterns.end()) return;
        const auto& document = previous->second.parsed->document;
        if (document.effectFile.empty()) return;
        const auto dependency = (path.parent_path() / document.effectFile).lexically_normal();
        const auto cached = effects.find(dependency);
        std::error_code error;
        const std::filesystem::directory_entry file(dependency, error);
        if (error || cached == effects.end()) { patterns.erase(previous); return; }
        const auto modified = file.last_write_time(error);
        if (error || modified != cached->second.modified) { patterns.erase(previous); return; }
        const auto size = file.file_size(error);
        if (error || size != cached->second.size) patterns.erase(previous);
    }

    // One directory level in path order. A folder that cannot be read reports one catalog error.
    [[nodiscard]] std::vector<std::filesystem::directory_entry> ListDirectory(
        const std::filesystem::path& folder, SongCatalogLoadResult& result)
    {
        std::vector<std::filesystem::directory_entry> entries;
        std::error_code error;
        std::filesystem::directory_iterator iterator(
            folder, std::filesystem::directory_options::skip_permission_denied, error);
        for (const std::filesystem::directory_iterator end; !error && iterator != end; iterator.increment(error))
        {
            entries.push_back(*iterator);
        }
        if (error)
            AddCatalogError(result, folder, "Unable to scan a catalog directory: " + error.message());
        std::ranges::sort(entries, {},
            [](const auto& entry) -> const std::filesystem::path& { return entry.path(); });
        return entries;
    }

    // Lowercase extension of a regular file; empty for anything else.
    [[nodiscard]] std::wstring CatalogFileExtension(
        const std::filesystem::directory_entry& entry, SongCatalogLoadResult& result)
    {
        std::error_code error;
        if (entry.is_regular_file(error))
            return LowercaseExtension(entry.path());
        if (error)
            AddCatalogError(result, entry.path(), "Unable to inspect a catalog entry: " + error.message());
        return {};
    }

    [[nodiscard]] bool IsDirectory(const std::filesystem::path& path)
    {
        std::error_code error;
        return std::filesystem::is_directory(path, error);
    }

    // Music holds the song's single YMM; a second YMM would make the song ambiguous.
    void DiscoverMusic(SongFolderFiles& song, CatalogFiles& files, SongCatalogLoadResult& result)
    {
        const auto musicFolder = song.folder / SongLayout::MusicFolder;
        std::size_t count{};
        if (IsDirectory(musicFolder))
            for (const auto& entry : ListDirectory(musicFolder, result))
            {
                if (CatalogFileExtension(entry, result) != L".ymm")
                    continue;
                ++count;
                song.music = entry;
                files.metadata.emplace(entry.path(), entry);
            }
        files.musicCount += count;
        if (count == 1)
            return;
        song.music.reset();
        AddCatalogError(result, musicFolder, count == 0
            ? "The song folder needs one YMM file in its Music folder."
            : "The song folder's Music folder holds more than one YMM file.");
    }

    // Patterns are read from Chart/<chart set>/ only; the set folder's name carries no meaning.
    void DiscoverCharts(SongFolderFiles& song, CatalogFiles& files, SongCatalogLoadResult& result)
    {
        for (const auto& set : ListDirectory(song.folder / SongLayout::ChartFolder, result))
        {
            if (!IsDirectory(set.path()))
            {
                if (CatalogFileExtension(set, result) == L".ymp")
                    result.diagnostics.push_back({DiagnosticSeverity::Warning, {set.path(), 1, 1},
                        "Skipped a YMP outside a chart set folder; it belongs in Chart/<chart set>/."});
                continue;
            }
            for (const auto& entry : ListDirectory(set.path(), result))
            {
                const std::wstring extension = CatalogFileExtension(entry, result);
                if (extension == L".ymp")
                    song.patterns.push_back(entry);
                if (extension == L".ymp" || extension == L".yme")
                    files.metadata.emplace(entry.path(), entry);
            }
        }
        files.patternCount += song.patterns.size();
    }

    // Every direct child of Songs is one song folder (SongLayout). Nothing is searched recursively,
    // so a pattern's song is decided by where the file is, not by a reference inside it.
    [[nodiscard]] CatalogFiles DiscoverCatalogFiles(
        const std::filesystem::path& songsRoot,
        SongCatalogLoadResult& result, std::stop_token stop)
    {
        CatalogFiles files;
        for (const auto& entry : ListDirectory(songsRoot, result))
        {
            if (ChartLoadStopped(stop))
                break;
            if (!IsDirectory(entry.path()))
                continue;
            SongFolderFiles song{entry.path()};
            const bool hasChart = IsDirectory(song.folder / SongLayout::ChartFolder);
            if (!hasChart && !IsDirectory(song.folder / SongLayout::MusicFolder))
            {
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

namespace
{
    [[nodiscard]] SongCatalogLoadResult CancelledCatalog()
    {
        SongCatalogLoadResult result;
        result.cancelled = true;
        return result;
    }

    // Patterns by name within each song, then songs by display name.
    void SortCatalog(std::vector<SongCatalogEntry>& songs)
    {
        for (SongCatalogEntry& song : songs)
        {
            std::ranges::stable_sort(
                song.patterns,
                [](const SongCatalogPattern& left,
                   const SongCatalogPattern& right)
                {
                    return left.pattern.name < right.pattern.name;
                });
        }
        // Normalize once per song, rather than allocating strings in every comparison.
        std::vector<std::pair<std::string, std::size_t>> order;
        order.reserve(songs.size());
        for (std::size_t i = 0; i < songs.size(); ++i)
        {
            order.emplace_back(DisplaySortKey(songs[i]), i);
        }
        std::ranges::stable_sort(order, [](const auto& left, const auto& right)
        {
            return left.first < right.first;
        });
        std::vector<SongCatalogEntry> sorted;
        sorted.reserve(songs.size());
        for (const auto &[key, index] : order)
        {
            sorted.push_back(std::move(songs[index]));
        }
        songs = std::move(sorted);
    }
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
        cachedRoot_ = songsRoot;
    }
    SongCatalogLoadResult result;
    std::error_code rootError;
    if (!std::filesystem::is_directory(songsRoot, rootError))
    {
        AddCatalogError(
            result,
            songsRoot,
            rootError
                ? "Unable to inspect the Songs catalog directory: " +
                    rootError.message()
                : "The Songs catalog directory does not exist.");
        return result;
    }

    const ChartParser parser;
    CatalogFiles files = DiscoverCatalogFiles(songsRoot, result, stop);
    if (ChartLoadStopped(stop))
        return CancelledCatalog();
    PruneDeletedCache(files.metadata);
    result.discoveredMusicFiles = files.musicCount;
    result.discoveredPatternFiles = files.patternCount;

    // Load every song's YMM first so list rows appear before their patterns. A song folder
    // whose YMM is unusable has already reported why, so its patterns are not read.
    std::vector<std::pair<const std::filesystem::directory_entry*, std::size_t>> patterns;
    for (const auto &folder : files.songs)
    {
        if (ChartLoadStopped(stop))
            return CancelledCatalog();
        if (!folder.music)
            continue;
        std::optional<SongCatalogEntry> song = LoadMusicEntry(*folder.music, parser, result);
        if (!song)
            continue;
        for (const auto &pattern : folder.patterns)
            patterns.emplace_back(&pattern, result.songs.size());
        result.songs.push_back(std::move(*song));
        if (progress) progress(result.songs.back());
    }

    for (const auto &[patternFile, songIndex] : patterns)
    {
        if (ChartLoadStopped(stop))
            return CancelledCatalog();
        std::optional<SongCatalogPattern> pattern = LoadPatternEntry(*patternFile, files.metadata, parser, result);
        if (!pattern)
            continue;
        auto& song = result.songs[songIndex];
        song.patterns.push_back(std::move(*pattern));
        if (progress)
        {
            SongCatalogEntry delta;
            delta.metadataPath = song.metadataPath;
            delta.audioPath = song.audioPath;
            delta.music = song.music;
            delta.patterns.push_back(song.patterns.back());
            progress(std::move(delta));
        }
    }

    SortCatalog(result.songs);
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

// The song of one YMM, after its parse diagnostics; empty (with the reason reported) when the YMM is unusable. A song
// without a usable audio file stays, without its background sound.
std::optional<SongCatalogEntry> SongCatalog::LoadMusicEntry(
    const std::filesystem::directory_entry& file, const ChartParser& parser, SongCatalogLoadResult& result)
{
    const auto &path = file.path();
    std::shared_ptr<const ParseResult<MusicDocument>> parsed;
    try
    {
        parsed = ParseChangedFile(musicCache_, file,
                                  [&parser](const auto &source) { return parser.ParseMusicFile(source); }, cacheDirty_, false).parsed;
    }
    catch (const std::exception& exception)
    {
        AddCatalogError(result, path, exception.what());
        return std::nullopt;
    }
    const bool valid = parsed->Succeeded();
    AppendDiagnostics(result.diagnostics, parsed->diagnostics);
    if (!valid)
    {
        return std::nullopt;
    }

    SongCatalogEntry song;
    song.metadataPath = path;
    song.music = parsed->document;
    if (parsed->document.audioFile.empty())
        return song;
    const auto audio = path.parent_path() / parsed->document.audioFile;
    std::error_code error;
    if (std::filesystem::is_regular_file(audio, error))
        song.audioPath = audio;
    else
        AddCatalogWarning(result, audio, "The referenced audio file is not there; the song has no background sound.");
    return song;
}

// One validated pattern with its counts and hash; empty (with the reason reported) when it or its YME is unusable.
std::optional<SongCatalogPattern> SongCatalog::LoadPatternEntry(
    const std::filesystem::directory_entry& file, const DiscoveredFiles& discovered, const ChartParser& parser,
    SongCatalogLoadResult& result)
{
    const auto &path = file.path();
    std::shared_ptr<const ParseResult<PatternDocument>> parsed;
    std::optional<std::size_t> noteCount;
    std::optional<std::pair<double, double>> bpmRange;
    std::optional<double> chartLength, chartEnd;
    std::optional<std::string> chartHash;
    try
    {
        InvalidateChangedPatternEffect(patternCache_, effectCache_, path);
        const auto countNotes = [&](const PatternDocument& document) -> std::optional<std::size_t>
        {
            if (!countNotes_) return std::nullopt;
            EffectDocument effects;
            if (!document.effectFile.empty())
            {
                auto parsedEffects = parser.ParseEffectFile(
                    (path.parent_path() / document.effectFile).lexically_normal());
                if (!parsedEffects.Succeeded()) return std::nullopt;
                effects = std::move(parsedEffects.document);
            }
            return countNotes_(document, effects, {});
        };
        const auto cached = ParseChangedFile(patternCache_, file,
            [&parser](const auto &source) { return parser.ParsePatternFile(source); },
            cacheDirty_, metadataOnly_, countNotes);
        parsed = cached.parsed;
        noteCount = cached.noteCount;
        bpmRange = cached.bpmRange;
        chartLength = cached.chartLengthSeconds;
        chartEnd = cached.chartEndSeconds;
        chartHash = cached.contentHash;
    }
    catch (const std::exception& exception)
    {
        AddCatalogError(result, path, exception.what());
        return std::nullopt;
    }
    const bool valid = parsed->Succeeded();
    AppendDiagnostics(result.diagnostics, parsed->diagnostics);
    if (!valid)
    {
        return std::nullopt;
    }

    SongCatalogPattern pattern;
    pattern.patternPath = path;
    if (!AttachPatternEffect(pattern, parsed->document, discovered, parser, result))
    {
        return std::nullopt;
    }
    pattern.pattern = parsed->document;
    pattern.noteCount = noteCount;
    pattern.bpmRange = bpmRange;
    pattern.chartLengthSeconds = chartLength;
    pattern.chartEndSeconds = chartEnd;
    pattern.chartHash = std::move(chartHash);
    return pattern;
}

// Checks and parses the YME the pattern names, then sets its effectPath. False, with the reason reported, when
// the pattern cannot be used; true for a pattern without an effect file.
bool SongCatalog::AttachPatternEffect(SongCatalogPattern& pattern, const PatternDocument& document,
    const DiscoveredFiles& discovered, const ChartParser& parser, SongCatalogLoadResult& result)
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
        AddCatalogError(
            result,
            effectPath,
            "Unable to inspect the matching effect file: " +
                effectError.message());
        return false;
    }
    if (!effectPath.empty() && !effectExists)
    {
        AddCatalogError(result, effectPath, "Referenced Effect file was not found.");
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
        AddCatalogError(
            result,
            effectPath,
            effectTypeError
                ? "Unable to inspect the matching effect file: " +
                    effectTypeError.message()
                : "The matching effect path is not a regular file.");
        return false;
    }
    std::shared_ptr<const ParseResult<EffectDocument>> effects;
    try
    {
        const auto effectFile = discoveredEffect == discovered.end()
            ? std::filesystem::directory_entry{effectPath} : discoveredEffect->second;
        effects = ParseChangedFile(effectCache_, effectFile,
            [&parser](const auto &source) { return parser.ParseEffectFile(source); }, cacheDirty_, metadataOnly_).parsed;
    }
    catch (const std::exception& exception)
    {
        AddCatalogError(result, effectPath, exception.what());
        return false;
    }
    const bool effectsValid = effects->Succeeded();
    AppendDiagnostics(
        result.diagnostics,
        effects->diagnostics);
    if (!effectsValid)
    {
        return false;
    }
    pattern.effectPath = effectPath;
    return true;
}

std::optional<std::filesystem::path> AudioPathOf(const SongCatalogEntry &song)
{
    if (song.audioPath.empty())
        return std::nullopt;
    return song.audioPath;
}
