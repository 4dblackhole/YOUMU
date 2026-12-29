#include "Catalog/ChartHash.h"
#include <Windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#pragma comment(lib, "bcrypt.lib")

namespace
{
    constexpr std::size_t DigestBytes = 32;

    // Closes the CNG handles on every way out.
    struct HashHandles
    {
        BCRYPT_ALG_HANDLE algorithm{};
        BCRYPT_HASH_HANDLE hash{};
        ~HashHandles()
        {
            if (hash) BCryptDestroyHash(hash);
            if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
        }
    };

    // One SHA-256 over bytes given in pieces. A failing system SHA-256 provider (CNG) leaves no hash: Finish then
    // returns nothing, as for a file that cannot be read.
    class Sha256 final
    {
      public:
        Sha256() noexcept
        {
            working_ = BCRYPT_SUCCESS(
                BCryptOpenAlgorithmProvider(&handles_.algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0));
            if (working_)
                working_ = BCRYPT_SUCCESS(BCryptCreateHash(handles_.algorithm, &handles_.hash, nullptr, 0, nullptr, 0, 0));
        }
        void Add(const std::string_view bytes) noexcept
        {
            constexpr std::size_t Chunk = 1U << 30;
            for (std::size_t offset = 0; working_ && offset < bytes.size(); offset += Chunk)
            {
                const auto count = static_cast<ULONG>((std::min)(Chunk, bytes.size() - offset));
                // style-allow(const-cast): CNG's BCryptHashData takes a mutable pointer but only reads the input.
                auto *data = reinterpret_cast<PUCHAR>(const_cast<char *>(bytes.data() + offset));
                working_ = BCRYPT_SUCCESS(BCryptHashData(handles_.hash, data, count, 0));
            }
        }
        [[nodiscard]] std::optional<std::string> Finish()
        {
            std::array<UCHAR, DigestBytes> digest{};
            if (!working_)
                return std::nullopt;
            if (!BCRYPT_SUCCESS(BCryptFinishHash(handles_.hash, digest.data(), static_cast<ULONG>(digest.size()), 0)))
                return std::nullopt;
            constexpr char Hex[] = "0123456789abcdef";
            std::string text;
            text.reserve(DigestBytes * 2);
            for (const auto byte : digest)
            {
                text.push_back(Hex[byte >> 4]);
                text.push_back(Hex[byte & 15]);
            }
            return text;
        }

      private:
        HashHandles handles_;
        bool working_{};
    };

    // The step ("open", "read" or "hash") that kept a file from being hashed. A file may vanish or become unreadable
    // at any time, so this is a value, not a throw.
    struct FileHashFailure
    {
        std::string_view step;
    };

    // Reads the file a megabyte at a time, so a long song never sits in memory whole.
    [[nodiscard]] std::variant<std::string, FileHashFailure> HashFileBytes(const std::filesystem::path &path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
            return FileHashFailure{"open"};
        Sha256 hash;
        std::string buffer(1U << 20, '\0');
        while (file)
        {
            file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            hash.Add(std::string_view(buffer.data(), static_cast<std::size_t>(file.gcount())));
        }
        if (file.bad())
            return FileHashFailure{"read"};
        auto finished = hash.Finish();
        if (!finished)
            return FileHashFailure{"hash"};
        return std::move(*finished);
    }

    [[nodiscard]] std::variant<std::string, HashFailure> FileHash(const std::filesystem::path &path,
                                                                 const char *what)
    {
        auto result = HashFileBytes(path);
        if (auto *hash = std::get_if<std::string>(&result))
            return std::move(*hash);
        const std::string_view step = std::get<FileHashFailure>(result).step;
        if (step == "hash")
            return HashFailure{std::string("Cannot hash the ") + what + " file."};
        return HashFailure{std::string("Cannot ") + std::string(step) + " the " + what + " file to hash it."};
    }

    [[nodiscard]] bool IsHexDigit(const char ch) noexcept
    {
        return std::isxdigit(static_cast<unsigned char>(ch)) != 0;
    }
} // namespace

std::optional<std::string> ChartBytesHash(const std::string_view bytes)
{
    Sha256 hash;
    hash.Add(bytes);
    return hash.Finish();
}

std::optional<std::string> TryChartFileHash(const std::filesystem::path &path)
{
    auto result = HashFileBytes(path);
    if (auto *hash = std::get_if<std::string>(&result))
        return std::move(*hash);
    return std::nullopt;
}

std::optional<std::string> ChartVersionOf(const std::string_view patternHash,
                                          const std::optional<std::string_view> effectHash)
{
    // A line per file; a pattern without an effect file has an empty second line, which no file hash is.
    std::string identity(patternHash);
    identity += '\n';
    if (effectHash)
        identity += *effectHash;
    return ChartBytesHash(identity);
}

std::optional<std::string> OsuChartVersionOf(const std::string_view osuHash)
{
    // The first line is no file hash, so no YMP has the same version.
    return ChartBytesHash("osu " + std::to_string(OsuReadingRevision) + '\n' + std::string(osuHash));
}

std::variant<std::string, HashFailure> AudioFileHash(const std::filesystem::path &path)
{
    return FileHash(path, "audio");
}

bool IsChartHash(const std::string_view text) noexcept
{
    return text.size() == DigestBytes * 2 && std::ranges::all_of(text, IsHexDigit);
}
