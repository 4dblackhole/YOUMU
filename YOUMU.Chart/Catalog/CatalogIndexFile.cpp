#include "Catalog/CatalogIndexFile.h"
#include "Catalog/ChartHash.h"
#include "Utf8/Utf8.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <functional>
#include <system_error>
#include <thread>
#include <utility>

namespace
{
    constexpr std::size_t ChunkBytes = 64 * 1024; // One read or write of the file.
    // The kind, the schema, the revision and the checksum.
    constexpr std::size_t HeaderBytes = 2 * sizeof(std::uint64_t) + 2 * sizeof(std::uint32_t);

    // Owns a staged index file until it replaces the index; removes it on every other way out of WriteCatalogIndex.
    class TemporaryFile final
    {
      public:
        explicit TemporaryFile(std::filesystem::path path) noexcept : path_(std::move(path)) {}
        ~TemporaryFile()
        {
            if (path_.empty())
                return;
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

    [[nodiscard]] std::uint64_t Checksum(const std::string_view bytes)
    {
        std::uint64_t value = 14695981039346656037ULL;
        for (const unsigned char byte : bytes)
            value = (value ^ byte) * 1099511628211ULL;
        return value;
    }

    // The time and the writing thread keep temporary names apart without a shared counter: one thread writes one index
    // at a time.
    [[nodiscard]] std::filesystem::path TemporaryPathOf(const std::filesystem::path &file)
    {
        auto path = file;
        path += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "." +
                std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id())) + ".tmp";
        return path;
    }
} // namespace

void CatalogIndexWriter::Count(const std::size_t count)
{
    if (count > MaximumIndexItems)
    {
        failed = true;
        return;
    }
    Number(static_cast<std::uint32_t>(count));
}

void CatalogIndexWriter::Text(const std::string_view text)
{
    if (text.size() > MaximumIndexBytes)
    {
        failed = true;
        return;
    }
    Number(static_cast<std::uint32_t>(text.size()));
    bytes.append(text);
}

void CatalogIndexWriter::Path(const std::filesystem::path &path)
{
    const auto utf8 = utf8::GenericPathToUtf8(path);
    if (!utf8)
    {
        failed = true;
        return;
    }
    Text(*utf8);
}

void CatalogIndexWriter::Strings(const std::vector<std::string> &values)
{
    Count(values.size());
    for (const auto &value : values)
        Text(value);
}

void CatalogIndexWriter::Optional(const std::optional<std::pair<double, double>> &range)
{
    Number(static_cast<std::uint8_t>(range.has_value()));
    if (!range)
        return;
    Number(range->first);
    Number(range->second);
}

void CatalogIndexWriter::Hash(const std::optional<std::string> &hash)
{
    Text(hash ? std::string_view{*hash} : std::string_view{});
}

void CatalogIndexWriter::Time(const std::filesystem::file_time_type time)
{
    Number(static_cast<std::int64_t>(time.time_since_epoch().count()));
}

void CatalogIndexWriter::Document(const MusicDocument &document)
{
    Path(document.audioFile);
    Strings(document.names);
    Strings(document.artists);
    Strings(document.tags);
    Text(document.romanizedName);
    Text(document.romanizedArtist);
}

void CatalogIndexWriter::Document(const PatternDocument &document)
{
    Path(document.effectFile);
    Path(document.backgroundFile);
    Number(document.backgroundOffsetX);
    Number(document.backgroundOffsetY);
    Count(document.makers.size());
    for (const auto &maker : document.makers)
    {
        Text(maker.name);
        Text(maker.romanized);
    }
    Strings(document.tags);
    Text(document.name);
    Text(document.mode);
    Number(document.patternOffsetMilliseconds);
    Number(document.baseBpm);
    Number(document.judgementLevel.Value());
    Text(document.romanizedName);
    Optional(document.previewMilliseconds);
}

std::uint32_t CatalogIndexReader::Count()
{
    const auto count = Number<std::uint32_t>();
    if (count > MaximumIndexItems || count > bytes.size())
    {
        Fail();
        return 0;
    }
    return count;
}

std::string CatalogIndexReader::Text()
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

std::filesystem::path CatalogIndexReader::Path()
{
    auto path = utf8::PathFromUtf8(Text());
    if (!path)
    {
        Fail();
        return {};
    }
    return std::move(*path);
}

std::vector<std::string> CatalogIndexReader::Strings()
{
    const auto count = Count();
    std::vector<std::string> values;
    for (std::uint32_t i = 0; i < count; ++i)
        values.push_back(Text());
    return values;
}

bool CatalogIndexReader::Flag()
{
    const auto flag = Number<std::uint8_t>();
    if (flag > 1)
        Fail();
    return flag == 1;
}

std::optional<std::pair<double, double>> CatalogIndexReader::OptionalRange()
{
    if (!Flag())
        return std::nullopt;
    const auto low = Number<double>();
    return std::pair{low, Number<double>()};
}

std::optional<std::string> CatalogIndexReader::Hash()
{
    auto text = Text();
    if (text.empty())
        return std::nullopt;
    if (!IsChartHash(text))
    {
        Fail();
        return std::nullopt;
    }
    return text;
}

std::filesystem::file_time_type CatalogIndexReader::Time()
{
    return std::filesystem::file_time_type{std::filesystem::file_time_type::duration{Number<std::int64_t>()}};
}

void CatalogIndexReader::Document(MusicDocument &document)
{
    document.audioFile = Path();
    document.names = Strings();
    document.artists = Strings();
    document.tags = Strings();
    document.romanizedName = Text();
    document.romanizedArtist = Text();
}

void CatalogIndexReader::Document(PatternDocument &document)
{
    document.effectFile = Path();
    document.backgroundFile = Path();
    document.backgroundOffsetX = Number<double>();
    document.backgroundOffsetY = Number<double>();
    const auto makers = Count();
    for (std::uint32_t i = 0; i < makers; ++i)
    {
        auto name = Text();
        document.makers.push_back({std::move(name), Text()});
    }
    document.tags = Strings();
    document.name = Text();
    document.mode = Text();
    document.patternOffsetMilliseconds = Number<double>();
    document.baseBpm = Number<double>();
    // The level was valid when written; an index that says otherwise does not hold together.
    const auto judgementLevel = JudgeLevel::From(Number<double>());
    if (!judgementLevel)
    {
        Fail();
        return;
    }
    document.judgementLevel = *judgementLevel;
    document.romanizedName = Text();
    document.previewMilliseconds = Optional<std::int64_t>();
}

std::optional<std::string> ReadCatalogIndex(const std::filesystem::path &file, const CatalogIndexVersion &version)
{
    std::ifstream stream(file, std::ios::binary | std::ios::ate);
    if (!stream)
        return std::nullopt;
    const auto end = static_cast<std::streamoff>(stream.tellg());
    if (end < static_cast<std::streamoff>(HeaderBytes) || end > static_cast<std::streamoff>(MaximumIndexBytes))
        return std::nullopt;
    std::string bytes(static_cast<std::size_t>(end), '\0');
    stream.seekg(0);
    for (std::size_t offset = 0; offset < bytes.size();)
    {
        const auto size = std::min(ChunkBytes, bytes.size() - offset);
        if (!stream.read(bytes.data() + offset, static_cast<std::streamsize>(size)))
            return std::nullopt;
        offset += size;
    }
    CatalogIndexReader header{bytes};
    const CatalogIndexVersion written{header.Number<std::uint64_t>(), header.Number<std::uint32_t>(),
                                      header.Number<std::uint32_t>()};
    const auto checksum = header.Number<std::uint64_t>();
    if (written != version || Checksum(header.bytes) != checksum)
        return std::nullopt;
    bytes.erase(0, HeaderBytes);
    return bytes;
}

bool WriteCatalogIndex(const std::filesystem::path &file, const CatalogIndexVersion &version,
                       const std::string_view payload)
{
    std::error_code statusError;
    const auto status = std::filesystem::symlink_status(file, statusError);
    if (!statusError && std::filesystem::exists(status) && !std::filesystem::is_regular_file(status))
        return false;
    CatalogIndexWriter header;
    header.Number(version.kind);
    header.Number(version.schema);
    header.Number(version.revision);
    header.Number(Checksum(payload));
    if (payload.size() + header.bytes.size() > MaximumIndexBytes)
        return false;
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    if (error)
        return false;
    TemporaryFile temporary(TemporaryPathOf(file));
    {
        std::ofstream stream(temporary.Path(), std::ios::binary | std::ios::trunc);
        stream.write(header.bytes.data(), static_cast<std::streamsize>(header.bytes.size()));
        for (std::size_t offset = 0; offset < payload.size();)
        {
            const auto size = std::min(ChunkBytes, payload.size() - offset);
            stream.write(payload.data() + offset, static_cast<std::streamsize>(size));
            offset += size;
        }
        stream.close();
        if (!stream)
            return false;
    }
    std::filesystem::rename(temporary.Path(), file, error);
    if (error)
    {
        // Windows rename doesn't replace an existing file. A concurrent
        // reader may rebuild during this gap; it never receives partial data.
        std::filesystem::remove(file, error);
        std::filesystem::rename(temporary.Path(), file, error);
        if (error)
            return false;
    }
    temporary.Release();
    return true;
}
