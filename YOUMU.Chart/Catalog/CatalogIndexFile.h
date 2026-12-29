#pragma once
#include "Model/Submodules/MusicDocument.h"
#include "Model/Submodules/PatternDocument.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// The binary form of a disk index that a song catalog keeps of its files: the file around it (a header with the index's
// version, and a checksum) and the values inside. What the values are belongs to each catalog. An index is disposable:
// one that cannot be read whole is dropped and made again from the source files.

// The largest index, in bytes, and the most items of one collection in it.
inline constexpr std::size_t MaximumIndexBytes = 256 * 1024 * 1024;
inline constexpr std::uint32_t MaximumIndexItems = 1'000'000;

// Paths are kept as generic UTF-8. A name that is not UTF-8 text (an unpaired surrogate, bytes that are not UTF-8) has
// no index form: utf8::GenericPathToUtf8 and utf8::PathFromUtf8 say so with nothing.

// A collection or a text too large for the format, or a path without an index form, marks the writer failed. The
// catalog then keeps its old index and tries again after the next scan.
struct CatalogIndexWriter
{
    std::string bytes;
    bool failed{};
    template <class T> void Number(const T value)
    {
        static_assert(std::is_arithmetic_v<T>);
        bytes.append(reinterpret_cast<const char *>(&value), sizeof(value));
    }
    void Count(std::size_t count);
    void Text(std::string_view text);
    void Path(const std::filesystem::path &path);
    void Strings(const std::vector<std::string> &values);
    template <class T> void Optional(const std::optional<T> &value)
    {
        Number(static_cast<std::uint8_t>(value.has_value()));
        if (value)
            Number(*value);
    }
    void Optional(const std::optional<std::pair<double, double>> &range);
    // A chart file's hash (ChartHash.h); a missing one is empty text.
    void Hash(const std::optional<std::string> &hash);
    void Time(std::filesystem::file_time_type time);
    void Document(const MusicDocument &document);
    // Without the notes, the timing and the measure breaks, which no list keeps.
    void Document(const PatternDocument &document);
};

// An index that is short or does not hold together (an older build, a crash while writing, a changed disk) is expected.
// The first such read marks the reader failed and empties it, so every later read returns an empty value, and the
// catalog drops the whole index.
struct CatalogIndexReader
{
    std::string_view bytes;
    bool failed{};
    void Fail() noexcept
    {
        failed = true;
        bytes = {};
    }
    template <class T> [[nodiscard]] T Number()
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
    [[nodiscard]] std::uint32_t Count();
    [[nodiscard]] std::string Text();
    [[nodiscard]] std::filesystem::path Path();
    [[nodiscard]] std::vector<std::string> Strings();
    template <class T> [[nodiscard]] std::optional<T> Optional()
    {
        if (!Flag())
            return std::nullopt;
        return Number<T>();
    }
    [[nodiscard]] std::optional<std::pair<double, double>> OptionalRange();
    [[nodiscard]] std::optional<std::string> Hash();
    [[nodiscard]] std::filesystem::file_time_type Time();
    // Written as 0 or 1.
    [[nodiscard]] bool Flag();
    // Into a document that is empty but for its source path.
    void Document(MusicDocument &document);
    void Document(PatternDocument &document);
};

// Which index a file holds. One of another kind, layout or reading is made again.
struct CatalogIndexVersion
{
    std::uint64_t kind{};
    std::uint32_t schema{};
    std::uint32_t revision{};
    friend bool operator==(const CatalogIndexVersion &, const CatalogIndexVersion &) = default;
};

// What WriteCatalogIndex wrote for this version; nothing unless the file is whole and of it.
[[nodiscard]] std::optional<std::string> ReadCatalogIndex(const std::filesystem::path &file,
                                                          const CatalogIndexVersion &version);
// Replaces the file with one that holds `payload`; a reader never sees half of it. False when the payload is too large,
// or a folder, a file or the renaming fails.
[[nodiscard]] bool WriteCatalogIndex(const std::filesystem::path &file, const CatalogIndexVersion &version,
                                     std::string_view payload);
