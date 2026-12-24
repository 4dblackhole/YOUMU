// How SongCatalog reads chart files: what the caches still hold, one file read into a cache entry, and keeping it. The
// Read functions run on the reading threads (OrderedReads) and touch no cache; the others belong to the scan's thread.
#include "Catalog/SongCatalog.h"
#include "Catalog/ChartHash.h"
#include "Parsing/ChartParser.h"
#include "Parsing/Submodules/ParserSupport.h"
#include "Timing/MusicalTimeline.h"

#include <algorithm>
#include <chrono>
#include <system_error>
#include <utility>
#include <variant>

namespace
{
    // What one read of a chart file gives: its document and the hash of the same bytes (TryChartFileHash's value).
    // A file that cannot be read has no hash.
    template <class Document> struct HashedDocument
    {
        ParseResult<Document> parsed;
        std::optional<std::string> contentHash;
    };

    // Opening a small chart file costs more than parsing it, so the file is opened once for both.
    template <class Document, class ParseText>
    HashedDocument<Document> ReadHashed(const std::filesystem::path &path, ParseText parseText)
    {
        HashedDocument<Document> read;
        read.parsed = ParseFile<Document>(path, [&](const std::string &text, const std::filesystem::path &source)
        {
            read.contentHash = ChartBytesHash(text);
            return parseText(text, source);
        });
        return read;
    }

    struct FileTimes
    {
        std::filesystem::file_time_type modified;
        std::uintmax_t size{};
        friend bool operator==(const FileTimes &, const FileTimes &) = default;
    };

    // The write time and size as the scan listed them; nothing for an entry Windows cannot read.
    [[nodiscard]] std::optional<FileTimes> TimesOf(const std::filesystem::directory_entry &file)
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

    // The effect file as the scan listed it, so its times are not asked again; one outside the chart set folders is asked
    // now.
    [[nodiscard]] std::filesystem::directory_entry EffectFileEntry(
        const std::map<std::filesystem::path, std::filesystem::directory_entry> &discovered,
        const std::filesystem::path &path)
    {
        const auto found = discovered.find(path);
        std::error_code error;
        return found == discovered.end() ? std::filesystem::directory_entry{path, error} : found->second;
    }

    [[nodiscard]] std::filesystem::path EffectPathOf(const std::filesystem::path &pattern, const PatternDocument &document)
    {
        return (pattern.parent_path() / document.effectFile).lexically_normal();
    }

    // The cache's entry of `file` while the file is as it was then; none when it has to be read.
    template <class Cache>
    [[nodiscard]] const typename Cache::mapped_type *CurrentEntry(const Cache &cache,
                                                                 const std::filesystem::directory_entry &file)
    {
        const auto found = cache.find(file.path());
        if (found == cache.end())
            return nullptr;
        const auto times = TimesOf(file);
        const bool same = times && *times == FileTimes{found->second.modified, found->second.size};
        return same ? &found->second : nullptr;
    }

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

    // The list's BPM range and lengths. A parsed pattern has dropped the lines its timeline cannot time, so the timeline
    // is there; without one the entry stays, without them.
    template <class Entry> void SummarizeTiming(Entry &entry, const PatternDocument &pattern)
    {
        const auto built = MusicalTimeline::TryCreate(pattern, {});
        const auto *timeline = std::get_if<MusicalTimeline>(&built);
        if (timeline == nullptr)
            return;
        entry.bpmRange = timeline->BpmRange();
        const auto times = ChartNoteTimes(*timeline, pattern);
        if (!times)
            return;
        entry.chartLengthSeconds = std::chrono::duration<double>(times->second - times->first).count();
        entry.chartEndSeconds = std::max(0.0, std::chrono::duration<double>(times->second).count());
    }

    // A list index keeps no notes, timing or measure breaks.
    void DropBodies(PatternDocument &pattern)
    {
        decltype(pattern.notes){}.swap(pattern.notes);
        decltype(pattern.timing){}.swap(pattern.timing);
        decltype(pattern.systemBreakMeasures){}.swap(pattern.systemBreakMeasures);
    }
} // namespace

const SongCatalog::CachedDocument<MusicDocument> *SongCatalog::CurrentMusic(
    const std::filesystem::directory_entry &file) const
{
    return CurrentEntry(musicCache_, file);
}

// A pattern is as it was only while its YME is too: the note count and the chart version come from both.
std::optional<SongCatalog::PatternEntries> SongCatalog::CurrentPattern(
    const std::filesystem::directory_entry &file, const DiscoveredFiles &discovered) const
{
    const auto *pattern = CurrentEntry(patternCache_, file);
    if (pattern == nullptr)
        return std::nullopt;
    const auto &parsed = pattern->parsed;
    const bool usesEffect = parsed.Succeeded() && !parsed.document.effectFile.empty();
    if (!usesEffect)
        return PatternEntries{*pattern, std::nullopt};
    const auto *effect =
        CurrentEntry(effectCache_, EffectFileEntry(discovered, EffectPathOf(file.path(), parsed.document)));
    if (effect == nullptr)
        return std::nullopt;
    return PatternEntries{*pattern, *effect};
}

template <class Document>
SongCatalog::FileRead<Document> SongCatalog::MakeRead(const std::filesystem::directory_entry &file,
                                                      ParseResult<Document> parsed, const bool readable)
{
    FileRead<Document> read;
    read.path = file.path();
    const auto times = TimesOf(file);
    if (times)
    {
        read.entry.modified = times->modified;
        read.entry.size = times->size;
    }
    read.cacheable = readable && times;
    read.entry.parsed = std::move(parsed);
    return read;
}

SongCatalog::FileRead<MusicDocument> SongCatalog::ReadMusic(const std::filesystem::directory_entry &file,
                                                            const ChartParser &parser)
{
    bool readable{};
    auto parsed = ParseFile<MusicDocument>(file.path(), [&](const std::string &text, const std::filesystem::path &source)
    {
        readable = true;
        return parser.ParseMusic(text, source);
    });
    return MakeRead(file, std::move(parsed), readable);
}

// The YMP and the YME it names, each opened once: the documents, the note count and the hashes are of the same bytes.
SongCatalog::PatternRead SongCatalog::ReadPattern(const std::filesystem::directory_entry &file,
                                                  const DiscoveredFiles &discovered, const ChartParser &parser) const
{
    auto pattern = ReadHashed<PatternDocument>(file.path(), [&parser](const auto &text, const auto &source)
                                               { return parser.ParsePattern(text, source); });
    PatternRead read;
    CachedDocument<PatternDocument> summary;
    if (pattern.parsed.Succeeded())
    {
        const auto &document = pattern.parsed.document;
        HashedDocument<EffectDocument> effect; // Without a YME an empty document, which the count takes as it is.
        const bool usesEffect = !document.effectFile.empty();
        const auto effectPath = usesEffect ? EffectPathOf(file.path(), document) : std::filesystem::path{};
        if (usesEffect)
            effect = ReadHashed<EffectDocument>(effectPath, [&parser](const auto &text, const auto &source)
                                                { return parser.ParseEffect(text, source); });
        if (countNotes_ && effect.parsed.Succeeded())
            summary.noteCount = countNotes_(document, effect.parsed.document, {});
        SummarizeTiming(summary, document);
        if (usesEffect)
        {
            if (metadataOnly_)
                effect.parsed.document = {};
            read.effect = MakeRead(EffectFileEntry(discovered, effectPath), std::move(effect.parsed),
                                   effect.contentHash.has_value());
            read.effect->entry.contentHash = std::move(effect.contentHash);
        }
    }
    if (metadataOnly_)
        DropBodies(pattern.parsed.document);
    // Without its YME's entry the pattern would look unread anyway (CurrentPattern).
    const bool readable = pattern.contentHash && (!read.effect || read.effect->cacheable);
    read.pattern = MakeRead(file, std::move(pattern.parsed), readable);
    auto &entry = read.pattern.entry;
    entry.contentHash = std::move(pattern.contentHash);
    entry.noteCount = summary.noteCount;
    entry.bpmRange = summary.bpmRange;
    entry.chartLengthSeconds = summary.chartLengthSeconds;
    entry.chartEndSeconds = summary.chartEndSeconds;
    return read;
}

template <class Document>
const SongCatalog::CachedDocument<Document> &SongCatalog::Keep(DocumentCache<Document> &cache, FileRead<Document> &read)
{
    if (!read.cacheable)
        return read.entry;
    cacheDirty_ = true;
    return cache.insert_or_assign(read.path, std::move(read.entry)).first->second;
}

// Named by LoadSongs in SongCatalog.cpp.
template const SongCatalog::CachedDocument<MusicDocument> &SongCatalog::Keep(DocumentCache<MusicDocument> &cache,
                                                                           FileRead<MusicDocument> &read);

SongCatalog::PatternEntries SongCatalog::KeepPattern(PatternRead &read)
{
    PatternEntries entries{Keep(patternCache_, read.pattern), std::nullopt};
    if (read.effect)
        entries.effect = Keep(effectCache_, *read.effect);
    return entries;
}

std::size_t CatalogReadThreads(const std::size_t processors) noexcept
{
    return std::clamp<std::size_t>(processors / ProcessorsPerReadThread, 1, MaximumReadThreads);
}
