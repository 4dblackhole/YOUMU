#pragma once

#include "Model/Submodules/MusicDocument.h"
#include "Parsing/LoadCancellation.h"
#include "Model/Submodules/PatternDocument.h"
#include "Model/Submodules/EffectDocument.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <map>
#include <functional>
#include <span>
#include <utility>

class ChartParser;

struct SongCatalogPattern
{
    std::filesystem::path patternPath;
    std::optional<std::filesystem::path> effectPath;
    PatternDocument pattern;
    // Where the pattern's background file belongs; none when it names none. The file itself may be missing.
    std::optional<std::filesystem::path> backgroundPath;
    // Logical note objects produced by the mode; empty when unavailable.
    std::optional<std::size_t> noteCount;
    std::optional<std::pair<double, double>> bpmRange;
    // Seconds from the first note to the last note entry (a long note's end included); empty without notes.
    std::optional<double> chartLengthSeconds;
    // The song's length as this chart has it: seconds from timer 0 to the last note entry (a long note's end
    // included), never negative. Empty without notes.
    std::optional<double> chartEndSeconds;
    // Client-calculated values. Empty until calculation; not stored in YMP or the disk index. The first is the number
    // every screen shows; the others are the same for each goal the Client measures, in its order, empty for one that
    // has no number.
    std::optional<double> calculatedDifficulty;
    std::vector<std::optional<double>> difficultyGoals;
    // SHA-256 of the pattern file (ChartHash.h); empty when the file could not be read.
    std::optional<std::string> chartHash;
    // SHA-256 of the effect file at effectPath; empty without one or when it could not be read.
    std::optional<std::string> effectHash;
};

// The pattern's chart version (ChartHash.h ChartVersionOf) as the scan read its files; nothing when a file it has
// could not be hashed. It is the version a session of these files has (PlaySession::ChartVersion), .osu files included.
[[nodiscard]] std::optional<std::string> ChartVersionOf(const SongCatalogPattern &pattern);

struct SongCatalogEntry
{
    // The YMM, which tells the song apart from every other. An osu! song has none; its audio file's name in its folder
    // stands for it, whether the file is there or not.
    std::filesystem::path metadataPath;
    // The background sound; empty when the YMM names none or its file is not there. The song is playable either way.
    std::filesystem::path audioPath;
    MusicDocument music;
    std::vector<SongCatalogPattern> patterns;
    // The Songs folder whose scan listed it, as Load was given it.
    std::filesystem::path songsRoot;
    // The song's own folder in songsRoot, which "Open folder" shows.
    std::filesystem::path folder;
    // Its files are osu!'s (OsuCatalog): the game reads them and never adds to, changes or deletes them.
    bool osu{};
};

// The song's background sound, or none when the YMM names none or its file is not there (audioPath is empty then).
// Everything that hands the song to a play takes the path from here.
[[nodiscard]] std::optional<std::filesystem::path> AudioPathOf(const SongCatalogEntry &song);

struct SongCatalogLoadResult
{
    std::vector<SongCatalogEntry> songs;
    std::vector<Diagnostic> diagnostics;
    std::size_t discoveredMusicFiles{};
    std::size_t discoveredPatternFiles{};
    // .osu files, of any osu! mode.
    std::size_t discoveredOsuFiles{};
    // The Songs folders that are not there (a drive that is away): nothing of them is listed, and their disk index stays.
    std::vector<std::filesystem::path> missingRoots;
    // The scan stopped early because it was cancelled (Parsing/LoadCancellation.h): the songs so far are
    // incomplete and not a catalog to show. Whoever cancelled it discards it.
    bool cancelled{};

    [[nodiscard]] std::size_t PatternCount() const noexcept;
    [[nodiscard]] bool Succeeded() const noexcept;
};

// The songs of several Songs folders as one catalog, in the order one Load lists its songs in. Cancelled when one is.
[[nodiscard]] SongCatalogLoadResult MergeCatalogs(std::vector<SongCatalogLoadResult> folders);

// The most threads a scan reads changed files with. Four read 5000 new songs in about 40% of one thread's time; more would
// only take processors from the game while the first scan runs.
inline constexpr std::size_t MaximumReadThreads = 4;
// One reading thread per this many logical processors, so half of them stay free for the main thread, a play's loading and
// the audio mixer. A PC with two or three reads with one thread, on the scan's own worker.
inline constexpr std::size_t ProcessorsPerReadThread = 2;
// The reading threads for a PC with `processors` logical processors (0: unknown): 1 to MaximumReadThreads.
[[nodiscard]] std::size_t CatalogReadThreads(std::size_t processors) noexcept;

// Reads one kind of song from a Songs folder. A folder may hold several kinds: each reader takes its own files and
// leaves the others alone.
class ISongCatalog
{
  public:
    // One song at a time, to merge by metadataPath and patternPath; Load still returns the full catalog. Called on
    // Load's thread.
    using ProgressHandler = std::function<void(SongCatalogEntry)>;

    virtual ~ISongCatalog() = default;
    // Updates what the reader keeps of the files, so one catalog runs one Load at a time.
    [[nodiscard]] virtual SongCatalogLoadResult Load(const std::filesystem::path &songsRoot, std::stop_token stop = {},
                                                     ProgressHandler progress = {}) = 0;
};

// Scans the song folders of the runtime Songs root (SongLayout) and attaches each
// YMP to the YMM of the song folder it is stored in. The catalog owns the parsed
// documents, so Scenes can safely retain selections after scanning ends.
class SongCatalog final : public ISongCatalog
{
public:
    // Called on the scan's reading threads, on several at once: it must not change what it shares.
    using PatternNoteCounter = std::function<
        std::optional<std::size_t>(const PatternDocument&, const EffectDocument&, std::stop_token)>;
    SongCatalog() = default;
    explicit SongCatalog(PatternNoteCounter countNotes)
        : countNotes_(std::move(countNotes)) {}
    // List-only projection: validates changed source files in full, then drops
    // note/timing/effect bodies. Gameplay must still load the selected pattern.
    // cacheFile: the disk index read before and written after a scan; none keeps the index in memory only.
    // readThreads: how many threads read the changed files; none takes CatalogReadThreads of this PC. The songs, their
    // order, the diagnostics and the disk index do not depend on it.
    [[nodiscard]] static SongCatalog MetadataIndex(
        std::optional<std::filesystem::path> cacheFile, PatternNoteCounter countNotes,
        std::optional<std::size_t> readThreads = std::nullopt);
    // Updates the parse caches and the disk index. Progress is the metadata first (no patterns), then one validated
    // pattern per delta. The reading threads live only during the call.
    [[nodiscard]] SongCatalogLoadResult Load(
        const std::filesystem::path& songsRoot, std::stop_token stop = {},
        ProgressHandler progress = {}) override;

  private:
    using DiscoveredFiles = std::map<std::filesystem::path, std::filesystem::directory_entry>;
    void ReadIndex(const std::filesystem::path &cacheFile, const std::filesystem::path &root);
    void WriteIndex(const std::filesystem::path &cacheFile, const std::filesystem::path &root);
    void PruneDeletedCache(const DiscoveredFiles &discovered);
    // The YMM and the pattern files of one song folder; borrowed from the scan's folder listing.
    struct SongFiles
    {
        std::reference_wrapper<const std::filesystem::directory_entry> music;
        std::reference_wrapper<const std::vector<std::filesystem::directory_entry>> patterns;
    };
    // The pattern files of the listed song at index `song`; borrowed the same way.
    struct SongPatterns
    {
        std::size_t song{};
        std::reference_wrapper<const std::vector<std::filesystem::directory_entry>> files;
    };
    template <class Document> struct CachedDocument
    {
        std::filesystem::file_time_type modified;
        std::uintmax_t size{};
        ParseResult<Document> parsed;
        std::optional<std::size_t> noteCount;
        std::optional<std::pair<double, double>> bpmRange;
        std::optional<double> chartLengthSeconds;
        std::optional<double> chartEndSeconds;
        // Pattern and effect files: ChartBytesHash of the bytes that were parsed; empty when they could not be
        // hashed, and for YMM files. The disk index keeps an empty one as empty text.
        std::optional<std::string> contentHash;
    };
    template <class Document> using DocumentCache = std::map<std::filesystem::path, CachedDocument<Document>>;
    // One file as a reading thread leaves it for the scan's thread.
    template <class Document> struct FileRead
    {
        std::filesystem::path path;
        CachedDocument<Document> entry;
        // The file could be read and its times are known. Otherwise (a file another program holds) the entry serves this
        // scan only and the next one reads the file again.
        bool cacheable{};
    };
    struct PatternRead
    {
        FileRead<PatternDocument> pattern;
        std::optional<FileRead<EffectDocument>> effect; // The YME it names.
    };
    // What a scan lists a pattern from, borrowed from the caches or from a read; `effect` is the YME it names.
    struct PatternEntries
    {
        std::reference_wrapper<const CachedDocument<PatternDocument>> pattern;
        std::optional<std::reference_wrapper<const CachedDocument<EffectDocument>>> effect;
    };

    [[nodiscard]] bool LoadSongs(std::span<const SongFiles> songs, const ChartParser &parser, std::stop_token stop,
        const ProgressHandler &progress, SongCatalogLoadResult &result, std::vector<SongPatterns> &patterns);
    [[nodiscard]] bool LoadPatterns(std::span<const SongPatterns> songs, const DiscoveredFiles &discovered,
        const ChartParser &parser, std::stop_token stop, const ProgressHandler &progress, SongCatalogLoadResult &result);
    static void AddPattern(SongCatalogEntry &song, SongCatalogPattern pattern, const ProgressHandler &progress);
    [[nodiscard]] static std::optional<SongCatalogEntry> MakeSong(const std::filesystem::path &path,
        const CachedDocument<MusicDocument> &entry, SongCatalogLoadResult &result);
    [[nodiscard]] static std::optional<SongCatalogPattern> MakePattern(const std::filesystem::path &path,
        const PatternEntries &entries, const DiscoveredFiles &discovered, SongCatalogLoadResult &result);
    [[nodiscard]] static bool AttachPatternEffect(SongCatalogPattern &pattern, const PatternDocument &document,
        const PatternEntries &entries, const DiscoveredFiles &discovered, SongCatalogLoadResult &result);

    // SongCatalogReading.cpp. The entries of files that are as the caches hold them; none for one to read.
    [[nodiscard]] const CachedDocument<MusicDocument> *CurrentMusic(const std::filesystem::directory_entry &file) const;
    [[nodiscard]] std::optional<PatternEntries> CurrentPattern(const std::filesystem::directory_entry &file,
                                                               const DiscoveredFiles &discovered) const;
    // On the reading threads: they open files and touch no cache.
    [[nodiscard]] static FileRead<MusicDocument> ReadMusic(const std::filesystem::directory_entry &file,
                                                           const ChartParser &parser);
    [[nodiscard]] PatternRead ReadPattern(const std::filesystem::directory_entry &file,
                                          const DiscoveredFiles &discovered, const ChartParser &parser) const;
    template <class Document>
    [[nodiscard]] static FileRead<Document> MakeRead(const std::filesystem::directory_entry &file,
                                                     ParseResult<Document> parsed, bool readable);
    // Moves a read entry into the cache when it may be kept and lends it from where it is then.
    template <class Document>
    [[nodiscard]] const CachedDocument<Document> &Keep(DocumentCache<Document> &cache, FileRead<Document> &read);
    [[nodiscard]] PatternEntries KeepPattern(PatternRead &read);

    PatternNoteCounter countNotes_;
    std::size_t readThreads_{1};
    bool metadataOnly_{};
    std::optional<std::filesystem::path> cacheFile_;
    std::filesystem::path cachedRoot_;
    bool cacheDirty_{};
    DocumentCache<MusicDocument> musicCache_;
    DocumentCache<PatternDocument> patternCache_;
    DocumentCache<EffectDocument> effectCache_;
};
