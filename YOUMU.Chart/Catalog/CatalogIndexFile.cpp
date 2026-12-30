#include "Catalog/CatalogIndexFile.h"
#include "Catalog/ChartHash.h"
#include "Utf8/Utf8.h"
#include "Utility/SharedFile.h"

#include <algorithm>
#include <system_error>
#include <utility>

namespace
{
    // The kind, the schema, the revision and the checksum.
    constexpr std::size_t HeaderBytes = 2 * sizeof(std::uint64_t) + 2 * sizeof(std::uint32_t);

    [[nodiscard]] std::uint64_t Checksum(const std::string_view bytes)
    {
        std::uint64_t value = 14695981039346656037ULL;
        for (const unsigned char byte : bytes)
            value = (value ^ byte) * 1099511628211ULL;
        return value;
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
    auto read = ReadWholeFile(file, MaximumIndexBytes);
    if (!read || read->size() < HeaderBytes)
        return std::nullopt;
    std::string bytes = std::move(*read);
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
    return !ReplaceWholeFile(file, {header.bytes, payload});
}
