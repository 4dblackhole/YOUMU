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
#include <memory>
#include <functional>
#include <utility>

class ChartParser;

struct SongCatalogPattern
{
    std::filesystem::path patternPath;
    std::optional<std::filesystem::path> effectPath;
    PatternDocument pattern;
    // Logical note objects produced by the mode; empty when unavailable.
    std::optional<std::size_t> noteCount;
    std::optional<std::pair<double, double>> bpmRange;
    // Seconds from the first note to the last note entry (a long note's end included); empty without notes.
    std::optional<double> chartLengthSeconds;
    // The song's length as this chart has it: seconds from timer 0 to the last note entry (a long note's end
    // included), never negative. Empty without notes.
    std::optional<double> chartEndSeconds;
    // Client-calculated value. Empty until calculation; not stored in YMP or the disk index.
    std::optional<double> calculatedDifficulty;
    // SHA-256 of the pattern file (ChartHash.h); empty when the file could not be read.
    std::optional<std::string> chartHash;
    // SHA-256 of the effect file at effectPath; empty without one or when it could not be read.
    std::optional<std::string> effectHash;
};

// The pattern's chart version (ChartHash.h ChartVersionOf) as the scan read its files; nothing when a file it has
// could not be hashed.
[[nodiscard]] std::optional<std::string> ChartVersionOf(const SongCatalogPattern &pattern);

struct SongCatalogEntry
{
    std::filesystem::path metadataPath;
    // The background sound; empty when the YMM names none or its file is not there. The song is playable either way.
    std::filesystem::path audioPath;
    MusicDocument music;
    std::vector<SongCatalogPattern> patterns;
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
    // The scan stopped early because it was cancelled (Parsing/LoadCancellation.h): the songs so far are
    // incomplete and not a catalog to show. Whoever cancelled it discards it.
    bool cancelled{};

    [[nodiscard]] std::size_t PatternCount() const noexcept;
    [[nodiscard]] bool Succeeded() const noexcept;
};

// Scans the song folders of the runtime Songs root (SongLayout) and attaches each
// YMP to the YMM of the song folder it is stored in. The catalog owns the parsed
// documents, so Scenes can safely retain selections after scanning ends.
class SongCatalog final
{
public:
    using PatternNoteCounter = std::function<
        std::optional<std::size_t>(const PatternDocument&, const EffectDocument&, std::stop_token)>;
    // Metadata first (no patterns), then one validated pattern per delta.
    // Consumers merge by metadataPath/patternPath; Load still returns the full catalog.
    using ProgressHandler = std::function<void(SongCatalogEntry)>;

    SongCatalog() = default;
    explicit SongCatalog(PatternNoteCounter countNotes)
        : countNotes_(std::move(countNotes)) {}
    // List-only projection: validates changed source files in full, then drops
    // note/timing/effect bodies. Gameplay must still load the selected pattern.
    // cacheFile: the disk index read before and written after a scan; none keeps the index in memory only.
    [[nodiscard]] static SongCatalog MetadataIndex(
        std::optional<std::filesystem::path> cacheFile, PatternNoteCounter countNotes);
    // Updates the parse caches and the disk index, so one catalog runs one Load at a time.
    [[nodiscard]] SongCatalogLoadResult Load(
        const std::filesystem::path& songsRoot, std::stop_token stop = {},
        ProgressHandler progress = {});

  private:
    using DiscoveredFiles = std::map<std::filesystem::path, std::filesystem::directory_entry>;
    void ReadIndex(const std::filesystem::path &cacheFile, const std::filesystem::path &root);
    void WriteIndex(const std::filesystem::path &cacheFile, const std::filesystem::path &root);
    void PruneDeletedCache(const DiscoveredFiles &discovered);
    [[nodiscard]] std::optional<SongCatalogEntry> LoadMusicEntry(
        const std::filesystem::directory_entry &file, const ChartParser &parser, SongCatalogLoadResult &result);
    [[nodiscard]] std::optional<SongCatalogPattern> LoadPatternEntry(
        const std::filesystem::directory_entry &file, const DiscoveredFiles &discovered, const ChartParser &parser,
        SongCatalogLoadResult &result);
    [[nodiscard]] std::optional<std::size_t> CountNotesWithEffects(const PatternDocument &document,
        const std::filesystem::path &effectPath, const DiscoveredFiles &discovered, const ChartParser &parser);
    [[nodiscard]] bool AttachPatternEffect(SongCatalogPattern &pattern, const PatternDocument &document,
        const DiscoveredFiles &discovered, const ChartParser &parser, SongCatalogLoadResult &result);
    PatternNoteCounter countNotes_;
    bool metadataOnly_{};
    std::optional<std::filesystem::path> cacheFile_;
    std::filesystem::path cachedRoot_;
    bool cacheDirty_{};
    template <class Document> struct CachedDocument
    {
        using Parsed = ParseResult<Document>;
        std::filesystem::file_time_type modified;
        std::uintmax_t size{};
        // Shared by the cache and the copy ParseChangedFile returns to Load: a hit hands out the document without
        // copying it, and the cache may replace or erase the entry while Load still reads the document.
        std::shared_ptr<const ParseResult<Document>> parsed;
        std::optional<std::size_t> noteCount;
        std::optional<std::pair<double, double>> bpmRange;
        std::optional<double> chartLengthSeconds;
        std::optional<double> chartEndSeconds;
        // Pattern and effect files: ChartBytesHash of the bytes that were parsed; empty when they could not be
        // hashed, and for YMM files. The disk index keeps an empty one as empty text.
        std::optional<std::string> contentHash;
    };
    std::map<std::filesystem::path, CachedDocument<MusicDocument>> musicCache_;
    std::map<std::filesystem::path, CachedDocument<PatternDocument>> patternCache_;
    std::map<std::filesystem::path, CachedDocument<EffectDocument>> effectCache_;
};
