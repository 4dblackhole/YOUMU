#include "Catalog/SongCatalog.h"
#include "Catalog/CatalogIndexFile.h"
#include "Catalog/SongCatalogCacheVersion.h"
#include "Contract/ContractFailure.h"
#include <thread>
#include <utility>

namespace
{
    constexpr CatalogIndexVersion Version{0x315844494d554f59 /* YOUMIDX1 */, SongCatalogCacheSchema,
                                          SongCatalogParserRevision};

    template <class Document> void Write(CatalogIndexWriter &out, const Document &document) { out.Document(document); }
    template <class Document> void Read(CatalogIndexReader &in, Document &document) { in.Document(document); }
    // Effect bodies aren't needed by song selection; their parse diagnostics are.
    void Write(CatalogIndexWriter &, const EffectDocument &) {}
    void Read(CatalogIndexReader &, EffectDocument &) {}

    template <class Cache> void WriteCache(CatalogIndexWriter &out, const Cache &cache)
    {
        out.Count(cache.size());
        for (const auto &[path, entry] : cache)
        {
            if (out.failed)
                return;
            out.Path(path);
            out.Time(entry.modified);
            out.Number(static_cast<std::uint64_t>(entry.size));
            out.Optional(entry.noteCount);
            out.Optional(entry.bpmRange);
            out.Optional(entry.chartLengthSeconds);
            out.Optional(entry.chartEndSeconds);
            out.Hash(entry.contentHash);
            Write(out, entry.parsed.document);
            out.Count(entry.parsed.diagnostics.size());
            for (const auto &d : entry.parsed.diagnostics)
            {
                out.Number(static_cast<std::uint8_t>(d.severity)); out.Path(d.location.file);
                out.Number(static_cast<std::uint64_t>(d.location.line));
                out.Number(static_cast<std::uint64_t>(d.location.column)); out.Text(d.message);
            }
            if (out.bytes.size() > MaximumIndexBytes) out.failed = true;
        }
    }
    template <class Cache> void ReadCache(CatalogIndexReader &in, Cache &cache)
    {
        const auto count = in.Count();
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const auto path = in.Path();
            const auto modified = in.Time();
            const auto size = in.Number<std::uint64_t>();
            const auto noteCount = in.Optional<std::size_t>();
            const auto bpmRange = in.OptionalRange();
            const auto chartLength = in.Optional<double>();
            const auto chartEnd = in.Optional<double>();
            auto contentHash = in.Hash();
            decltype(Cache::mapped_type::parsed) parsed;
            parsed.document.sourcePath = path;
            Read(in, parsed.document);
            const auto diagnostics = in.Count();
            for (std::uint32_t j = 0; j < diagnostics; ++j)
            {
                Diagnostic d;
                const auto severity = in.Number<std::uint8_t>();
                if (severity > static_cast<std::uint8_t>(DiagnosticSeverity::Error))
                    return in.Fail();
                d.severity = static_cast<DiagnosticSeverity>(severity); d.location.file = in.Path();
                d.location.line = static_cast<std::size_t>(in.Number<std::uint64_t>());
                d.location.column = static_cast<std::size_t>(in.Number<std::uint64_t>()); d.message = in.Text();
                parsed.diagnostics.push_back(std::move(d));
            }
            // A record that failed partway is not kept, and a later one would only read empty values.
            if (in.failed)
                return;
            if (!cache.emplace(path, typename Cache::mapped_type{modified, size, std::move(parsed),
                noteCount, bpmRange, chartLength, chartEnd, std::move(contentHash)}).second)
                return in.Fail();
        }
    }
}

SongCatalog SongCatalog::MetadataIndex(
    std::optional<std::filesystem::path> cacheFile, PatternNoteCounter countNotes,
    const std::optional<std::size_t> readThreads)
{
    if (!countNotes) // Every caller passes the game mode's counter.
        FailContract("A catalog index requires a logical note counter.");
    SongCatalog catalog(std::move(countNotes));
    catalog.metadataOnly_ = true;
    catalog.readThreads_ = readThreads.value_or(CatalogReadThreads(std::thread::hardware_concurrency()));
    catalog.cacheFile_ = std::move(cacheFile);
    return catalog;
}

void SongCatalog::ReadIndex(const std::filesystem::path &cacheFile, const std::filesystem::path &root)
{
    // An optional, disposable index never prevents source loading: anything but a whole, consistent file is ignored.
    const auto bytes = ReadCatalogIndex(cacheFile, Version);
    if (!bytes) return;
    CatalogIndexReader in{*bytes};
    if (in.Path() != root) return;
    // Publish only after the entire file has passed validation.
    decltype(musicCache_) music; decltype(patternCache_) patterns; decltype(effectCache_) effects;
    ReadCache(in, music); ReadCache(in, patterns); ReadCache(in, effects);
    if (in.failed || !in.bytes.empty()) return;
    musicCache_ = std::move(music); patternCache_ = std::move(patterns); effectCache_ = std::move(effects);
}

void SongCatalog::WriteIndex(const std::filesystem::path &cacheFile, const std::filesystem::path &root)
{
    // The index is disposable: a payload the format cannot hold, or a file that cannot be written, leaves it dirty for
    // the next scan.
    CatalogIndexWriter payload;
    payload.Path(root);
    WriteCache(payload, musicCache_); WriteCache(payload, patternCache_); WriteCache(payload, effectCache_);
    if (!payload.failed && WriteCatalogIndex(cacheFile, Version, payload.bytes))
        cacheDirty_ = false;
}
