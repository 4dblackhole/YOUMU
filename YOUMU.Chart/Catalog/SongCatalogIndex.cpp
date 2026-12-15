#include "Catalog/SongCatalog.h"
#include "Catalog/ChartHash.h"
#include "Catalog/SongCatalogCacheVersion.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <functional>
#include <limits>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>

namespace
{
    constexpr std::uint64_t Magic = 0x315844494d554f59; // YOUMIDX1
    constexpr std::size_t MaximumBytes = 256 * 1024 * 1024;
    constexpr std::uint32_t MaximumItems = 1'000'000;

    // Owns a staged index file until it replaces the index; removes it on every other way out of WriteIndex.
    class TemporaryFile final
    {
      public:
        explicit TemporaryFile(std::filesystem::path path) noexcept : path_(std::move(path)) {}
        ~TemporaryFile()
        {
            if (path_.empty()) return;
            std::error_code ignored;
            std::filesystem::remove(path_, ignored);
        }
        TemporaryFile(const TemporaryFile &) = delete;
        TemporaryFile &operator=(const TemporaryFile &) = delete;
        [[nodiscard]] const std::filesystem::path &Path() const noexcept { return path_; }
        // The file was renamed into place; nothing is left to remove.
        void Release() noexcept { path_.clear(); }

      private:
        std::filesystem::path path_;
    };

    std::uint64_t Checksum(std::string_view bytes)
    {
        std::uint64_t value = 14695981039346656037ULL;
        for (const unsigned char byte : bytes)
        {
            value = (value ^ byte) * 1099511628211ULL;
        }
        return value;
    }
    // The index keeps paths as generic UTF-8. A name Windows cannot convert (an unpaired surrogate, bytes that are not
    // UTF-8) has no index form; these say so where std::filesystem's conversions would throw.
    [[nodiscard]] std::optional<std::string> GenericUtf8(const std::filesystem::path &path)
    {
        const std::wstring wide = path.generic_wstring();
        if (wide.empty())
            return std::string{};
        if (wide.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            return std::nullopt;
        const int length = static_cast<int>(wide.size());
        const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length, nullptr, 0, nullptr,
                                             nullptr);
        if (size <= 0)
            return std::nullopt;
        std::string text(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length, text.data(), size, nullptr, nullptr);
        return text;
    }
    [[nodiscard]] std::optional<std::filesystem::path> PathOfUtf8(const std::string_view text)
    {
        if (text.empty())
            return std::filesystem::path{};
        // A text is at most MaximumBytes long, which fits in an int.
        const int length = static_cast<int>(text.size());
        const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);
        if (size <= 0)
            return std::nullopt;
        std::wstring wide(static_cast<std::size_t>(size), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, wide.data(), size);
        return std::filesystem::path{std::move(wide)};
    }

    // A collection or a text too large for the index format, or a path without an index form, marks the writer
    // failed; WriteIndex then keeps the old index and leaves the cache dirty for the next scan.
    struct Writer
    {
        std::string bytes;
        bool failed{};
        template <class T> void Number(T value)
        {
            static_assert(std::is_arithmetic_v<T>);
            bytes.append(reinterpret_cast<const char *>(&value), sizeof(value));
        }
        void Count(std::size_t count)
        {
            if (count > MaximumItems)
            {
                failed = true;
                return;
            }
            Number(static_cast<std::uint32_t>(count));
        }
        void Text(std::string_view text)
        {
            if (text.size() > MaximumBytes)
            {
                failed = true;
                return;
            }
            Number(static_cast<std::uint32_t>(text.size()));
            bytes.append(text);
        }
        void Path(const std::filesystem::path &path)
        {
            const auto utf8 = GenericUtf8(path);
            if (!utf8)
            {
                failed = true;
                return;
            }
            Text(*utf8);
        }
        void Strings(const std::vector<std::string> &values)
        {
            Count(values.size());
            for (const auto &value : values) Text(value);
        }
    };
    // An index that is short or does not hold together (an older build, a crash while writing, a changed disk) is
    // expected. The first such read marks the reader failed and empties it, so every later read returns an empty
    // value, and ReadIndex drops the whole index.
    struct Reader
    {
        std::string_view bytes;
        bool failed{};
        void Fail() noexcept
        {
            failed = true;
            bytes = {};
        }
        template <class T> T Number()
        {
            static_assert(std::is_arithmetic_v<T>);
            T value{};
            if (bytes.size() < sizeof(T))
            {
                Fail();
                return value;
            }
            std::memcpy(&value, bytes.data(), sizeof(T));
            bytes.remove_prefix(sizeof(T));
            return value;
        }
        std::uint32_t Count()
        {
            const auto count = Number<std::uint32_t>();
            if (count > MaximumItems || count > bytes.size())
            {
                Fail();
                return 0;
            }
            return count;
        }
        std::string Text()
        {
            const auto size = Number<std::uint32_t>();
            if (size > bytes.size())
            {
                Fail();
                return {};
            }
            std::string result(bytes.substr(0, size));
            bytes.remove_prefix(size);
            return result;
        }
        std::filesystem::path Path()
        {
            auto path = PathOfUtf8(Text());
            if (!path)
            {
                Fail();
                return {};
            }
            return std::move(*path);
        }
        std::vector<std::string> Strings()
        {
            const auto count = Count();
            std::vector<std::string> values;
            for (std::uint32_t i = 0; i < count; ++i) values.push_back(Text());
            return values;
        }
    };
    void Write(Writer &out, const MusicDocument &doc)
    {
        out.Number(doc.version); out.Path(doc.audioFile);
        out.Strings(doc.names); out.Strings(doc.artists); out.Strings(doc.tags);
        out.Text(doc.romanizedName); out.Text(doc.romanizedArtist);
    }
    void Read(Reader &in, MusicDocument &doc)
    {
        doc.version = in.Number<int>(); doc.audioFile = in.Path();
        doc.names = in.Strings(); doc.artists = in.Strings(); doc.tags = in.Strings();
        doc.romanizedName = in.Text(); doc.romanizedArtist = in.Text();
    }
    void Write(Writer &out, const PatternDocument &doc)
    {
        out.Number(doc.version); out.Path(doc.effectFile);
        out.Path(doc.backgroundFile); out.Number(doc.backgroundOffsetX); out.Number(doc.backgroundOffsetY);
        out.Count(doc.makers.size());
        for (const auto &maker : doc.makers) { out.Text(maker.name); out.Text(maker.romanized); }
        out.Strings(doc.tags); out.Text(doc.name); out.Text(doc.mode);
        out.Number(doc.patternOffsetMilliseconds); out.Number(doc.baseBpm); out.Number(doc.judgementLevel.Value());
        out.Number(doc.hpLevel.Value());
        out.Text(doc.romanizedName);
        out.Number(static_cast<std::uint8_t>(doc.previewMilliseconds.has_value()));
        if (doc.previewMilliseconds) out.Number(*doc.previewMilliseconds);
    }
    void Read(Reader &in, PatternDocument &doc)
    {
        doc.version = in.Number<int>(); doc.effectFile = in.Path();
        doc.backgroundFile = in.Path(); doc.backgroundOffsetX = in.Number<double>(); doc.backgroundOffsetY = in.Number<double>();
        const auto makers = in.Count();
        for (std::uint32_t i = 0; i < makers; ++i)
        {
            auto name = in.Text();
            doc.makers.push_back({std::move(name), in.Text()});
        }
        doc.tags = in.Strings(); doc.name = in.Text(); doc.mode = in.Text();
        doc.patternOffsetMilliseconds = in.Number<double>(); doc.baseBpm = in.Number<double>();
        const double judgementLevel = in.Number<double>(), hpLevel = in.Number<double>();
        // The levels were valid when written; an index that says otherwise does not hold together.
        if (!JudgeLevel::IsValid(judgementLevel) || !HpLevel::IsValid(hpLevel))
        {
            in.Fail();
            return;
        }
        doc.judgementLevel = JudgeLevel{judgementLevel};
        doc.hpLevel = HpLevel{hpLevel};
        doc.romanizedName = in.Text();
        if (in.Number<std::uint8_t>() != 0) doc.previewMilliseconds = in.Number<std::int64_t>();
    }
    // Effect bodies aren't needed by song selection; their parse diagnostics are.
    void Write(Writer &, const EffectDocument &) {}
    void Read(Reader &, EffectDocument &) {}

    template <class Cache> void WriteCache(Writer &out, const Cache &cache)
    {
        out.Count(cache.size());
        for (const auto &[path, entry] : cache)
        {
            if (out.failed)
                return;
            out.Path(path);
            out.Number(static_cast<std::int64_t>(entry.modified.time_since_epoch().count()));
            out.Number(static_cast<std::uint64_t>(entry.size));
            out.Number(static_cast<std::uint8_t>(entry.noteCount.has_value()));
            if (entry.noteCount) out.Number(static_cast<std::uint64_t>(*entry.noteCount));
            out.Number(static_cast<std::uint8_t>(entry.bpmRange.has_value()));
            if (entry.bpmRange) { out.Number(entry.bpmRange->first); out.Number(entry.bpmRange->second); }
            out.Number(static_cast<std::uint8_t>(entry.chartLengthSeconds.has_value()));
            if (entry.chartLengthSeconds) out.Number(*entry.chartLengthSeconds);
            out.Number(static_cast<std::uint8_t>(entry.chartEndSeconds.has_value()));
            if (entry.chartEndSeconds) out.Number(*entry.chartEndSeconds);
            // The index stores a missing hash as empty text.
            out.Text(entry.contentHash ? std::string_view{*entry.contentHash} : std::string_view{});
            Write(out, entry.parsed->document);
            out.Count(entry.parsed->diagnostics.size());
            for (const auto &d : entry.parsed->diagnostics)
            {
                out.Number(static_cast<std::uint8_t>(d.severity)); out.Path(d.location.file);
                out.Number(static_cast<std::uint64_t>(d.location.line));
                out.Number(static_cast<std::uint64_t>(d.location.column)); out.Text(d.message);
            }
            if (out.bytes.size() > MaximumBytes) out.failed = true;
        }
    }
    template <class Cache> void ReadCache(Reader &in, Cache &cache)
    {
        const auto count = in.Count();
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const auto path = in.Path();
            const auto modified = std::filesystem::file_time_type{
                std::filesystem::file_time_type::duration{in.Number<std::int64_t>()}};
            const auto size = in.Number<std::uint64_t>();
            const auto hasNoteCount = in.Number<std::uint8_t>();
            if (hasNoteCount > 1) return in.Fail();
            std::optional<std::size_t> noteCount;
            if (hasNoteCount) noteCount = static_cast<std::size_t>(in.Number<std::uint64_t>());
            std::optional<std::pair<double, double>> bpmRange;
            if (in.Number<std::uint8_t>()) bpmRange = {in.Number<double>(), in.Number<double>()};
            std::optional<double> chartLength;
            if (in.Number<std::uint8_t>()) chartLength = in.Number<double>();
            std::optional<double> chartEnd;
            if (in.Number<std::uint8_t>()) chartEnd = in.Number<double>();
            auto hashText = in.Text();
            std::optional<std::string> contentHash;
            if (!hashText.empty())
            {
                if (!IsChartHash(hashText)) return in.Fail();
                contentHash = std::move(hashText);
            }
            auto parsed = std::make_shared<typename Cache::mapped_type::Parsed>();
            parsed->document.sourcePath = path;
            Read(in, parsed->document);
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
                parsed->diagnostics.push_back(std::move(d));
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
    std::optional<std::filesystem::path> cacheFile, PatternNoteCounter countNotes)
{
    if (!countNotes)
        // style-allow(throw): every caller passes the game mode's counter; an empty one is a programming error.
        throw std::invalid_argument("A catalog index requires a logical note counter.");
    SongCatalog catalog(std::move(countNotes));
    catalog.metadataOnly_ = true;
    catalog.cacheFile_ = std::move(cacheFile);
    return catalog;
}

void SongCatalog::ReadIndex(const std::filesystem::path &cacheFile, const std::filesystem::path &root)
{
    // An optional, disposable index never prevents source loading: anything but a whole, consistent file is ignored.
    std::ifstream file(cacheFile, std::ios::binary | std::ios::ate);
    if (!file || file.tellg() < 24 || file.tellg() > static_cast<std::streamoff>(MaximumBytes)) return;
    std::string bytes(static_cast<std::size_t>(file.tellg()), '\0');
    file.seekg(0);
    for (std::size_t offset = 0; offset < bytes.size();)
    {
        const auto size = std::min<std::size_t>(64 * 1024, bytes.size() - offset);
        if (!file.read(bytes.data() + offset, static_cast<std::streamsize>(size))) return;
        offset += size;
    }
    Reader in{bytes};
    if (in.Number<std::uint64_t>() != Magic || in.Number<std::uint32_t>() != SongCatalogCacheSchema ||
        in.Number<std::uint32_t>() != SongCatalogParserRevision) return;
    const auto checksum = in.Number<std::uint64_t>();
    if (Checksum(in.bytes) != checksum || in.Path() != root) return;
    // Publish only after the entire file has passed validation.
    decltype(musicCache_) music; decltype(patternCache_) patterns; decltype(effectCache_) effects;
    ReadCache(in, music); ReadCache(in, patterns); ReadCache(in, effects);
    if (in.failed || !in.bytes.empty()) return;
    musicCache_ = std::move(music); patternCache_ = std::move(patterns); effectCache_ = std::move(effects);
}

void SongCatalog::WriteIndex(const std::filesystem::path &cacheFile, const std::filesystem::path &root)
{
    // The index is disposable: a payload the format cannot hold, or a folder, file or rename that fails, returns
    // early and leaves it dirty for the next scan.
    std::error_code statusError;
    const auto status = std::filesystem::symlink_status(cacheFile, statusError);
    if (!statusError && std::filesystem::exists(status) && !std::filesystem::is_regular_file(status)) return;
    Writer payload;
    payload.Path(root);
    WriteCache(payload, musicCache_); WriteCache(payload, patternCache_); WriteCache(payload, effectCache_);
    if (payload.failed) return;
    Writer header;
    header.Number(Magic); header.Number(SongCatalogCacheSchema); header.Number(SongCatalogParserRevision);
    header.Number(Checksum(payload.bytes));
    if (payload.bytes.size() + header.bytes.size() > MaximumBytes) return;
    std::error_code error;
    std::filesystem::create_directories(cacheFile.parent_path(), error);
    if (error) return;
    // The time, the writing thread and this catalog keep temporary names apart without a shared counter:
    // one thread writes one index at a time, and catalogs alive at once have different addresses.
    auto temporaryPath = cacheFile;
    temporaryPath += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "." +
                     std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id())) + "." +
                     std::to_string(reinterpret_cast<std::uintptr_t>(this)) + ".tmp";
    TemporaryFile temporary(std::move(temporaryPath));
    {
        std::ofstream file(temporary.Path(), std::ios::binary | std::ios::trunc);
        file.write(header.bytes.data(), static_cast<std::streamsize>(header.bytes.size()));
        for (std::size_t offset = 0; offset < payload.bytes.size();)
        {
            const auto size = std::min<std::size_t>(64 * 1024, payload.bytes.size() - offset);
            file.write(payload.bytes.data() + offset, static_cast<std::streamsize>(size));
            offset += size;
        }
        file.close();
        if (!file) return;
    }
    std::filesystem::rename(temporary.Path(), cacheFile, error);
    if (error)
    {
        // Windows rename doesn't replace an existing file. A concurrent
        // reader may rebuild during this gap; it never receives partial data.
        std::filesystem::remove(cacheFile, error);
        std::filesystem::rename(temporary.Path(), cacheFile, error);
        if (error) return;
    }
    temporary.Release();
    cacheDirty_ = false;
}
