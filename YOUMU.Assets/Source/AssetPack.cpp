#include "AssetPack.h"

#include <Windows.h>

#include <algorithm>
#include <type_traits>

namespace
{
    constexpr std::string_view PackMagic = "FDRPAK01";
    constexpr std::uint32_t PackVersion = 1;
    constexpr std::size_t MaximumEntryCount = 16'384;
    constexpr std::size_t MaximumPathBytes = 32'768;
    constexpr const char *TruncatedHeader = "The built-in asset pack header is truncated.";

    // Reads little-endian integers and byte runs in order; every read says whether the bytes were there.
    class ByteReader final
    {
      public:
        explicit ByteReader(const std::span<const std::byte> bytes, const std::size_t start) noexcept
            : bytes_(bytes), cursor_(start)
        {
        }

        template <typename Integer> [[nodiscard]] std::optional<Integer> Read() noexcept
        {
            static_assert(std::is_unsigned_v<Integer>);
            if (!HasRemaining(sizeof(Integer)))
                return std::nullopt;
            Integer value{};
            for (std::size_t index = 0; index < sizeof(Integer); ++index)
                value |= static_cast<Integer>(std::to_integer<unsigned char>(bytes_[cursor_ + index])) << (index * 8);
            cursor_ += sizeof(Integer);
            return value;
        }

        // The next count bytes as text (the bytes stay the pack's), or nothing when fewer remain.
        [[nodiscard]] std::optional<std::string_view> ReadText(const std::size_t count) noexcept
        {
            if (!HasRemaining(count))
                return std::nullopt;
            const std::string_view text(reinterpret_cast<const char *>(bytes_.data() + cursor_), count);
            cursor_ += count;
            return text;
        }

        [[nodiscard]] bool HasRemaining(const std::size_t count) const noexcept
        {
            return cursor_ <= bytes_.size() && bytes_.size() - cursor_ >= count;
        }

      private:
        std::span<const std::byte> bytes_;
        std::size_t cursor_;
    };

    [[nodiscard]] bool HasSignature(const std::span<const std::byte> bytes) noexcept
    {
        if (bytes.size() < PackMagic.size())
            return false;
        return std::equal(PackMagic.begin(), PackMagic.end(), bytes.begin(),
                          [](const char expected, const std::byte actual)
                          { return static_cast<unsigned char>(expected) == std::to_integer<unsigned char>(actual); });
    }

    // Nothing when the text is not valid UTF-8.
    [[nodiscard]] std::optional<std::wstring> Utf8ToWide(const std::string_view value)
    {
        if (value.empty())
            return std::wstring{};
        const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                               static_cast<int>(value.size()), nullptr, 0);
        if (length <= 0)
            return std::nullopt;
        std::wstring result(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                            result.data(), length);
        return result;
    }

    // One entry after the header; the failure says why the pack is damaged here.
    [[nodiscard]] AssetResult<AssetPackEntry> ReadEntry(ByteReader &reader, const std::size_t packSize)
    {
        using Result = AssetResult<AssetPackEntry>;
        const std::optional<std::uint32_t> pathSize = reader.Read<std::uint32_t>();
        if (!pathSize)
            return Result::Failure(TruncatedHeader);
        const std::optional<std::string_view> utf8Path = reader.ReadText(*pathSize);
        if (*pathSize == 0 || *pathSize > MaximumPathBytes || !utf8Path)
            return Result::Failure("The built-in asset pack path is invalid.");
        std::optional<std::wstring> widePath = Utf8ToWide(*utf8Path);
        if (!widePath)
            return Result::Failure("The built-in asset pack contains an invalid UTF-8 path.");
        AssetPackEntry entry;
        entry.relativePath = std::filesystem::path(std::move(*widePath));
        if (const std::optional<std::string_view> problem = FindAssetPathProblem(entry.relativePath))
            return Result::Failure(std::string(*problem));
        const std::optional<std::uint64_t> offset = reader.Read<std::uint64_t>();
        const std::optional<std::uint64_t> size = offset ? reader.Read<std::uint64_t>() : std::nullopt;
        if (!size)
            return Result::Failure(TruncatedHeader);
        entry.offset = *offset;
        entry.size = *size;
        if (entry.offset > packSize || entry.size > packSize - entry.offset)
            return Result::Failure("The built-in asset pack data range is invalid.");
        return Result::Success(std::move(entry));
    }
}

std::optional<std::string_view> FindAssetPathProblem(const std::filesystem::path &path)
{
    if (path.empty() || path.is_absolute() || path.has_root_path())
        return "A built-in asset path must be relative.";
    for (const std::filesystem::path &component : path)
    {
        if (component.empty() || component == L"." || component == L"..")
            return "A built-in asset path escapes its asset root.";
    }
    return std::nullopt;
}

AssetResult<std::vector<AssetPackEntry>> ParseAssetPack(const std::span<const std::byte> bytes)
{
    using Result = AssetResult<std::vector<AssetPackEntry>>;
    if (!HasSignature(bytes))
        return Result::Failure("The built-in asset pack has an invalid signature.");
    ByteReader reader(bytes, PackMagic.size());
    const std::optional<std::uint32_t> version = reader.Read<std::uint32_t>();
    if (!version)
        return Result::Failure(TruncatedHeader);
    if (*version != PackVersion)
        return Result::Failure("The built-in asset pack version is unsupported.");
    const std::optional<std::uint32_t> count = reader.Read<std::uint32_t>();
    if (!count)
        return Result::Failure(TruncatedHeader);
    if (*count == 0 || *count > MaximumEntryCount)
        return Result::Failure("The built-in asset pack entry count is invalid.");

    std::vector<AssetPackEntry> entries;
    entries.reserve(*count);
    for (std::uint32_t index = 0; index < *count; ++index)
    {
        AssetResult<AssetPackEntry> entry = ReadEntry(reader, bytes.size());
        if (!entry.value)
            return Result::Failure(std::move(entry.error));
        entries.push_back(std::move(*entry.value));
    }
    return Result::Success(std::move(entries));
}
