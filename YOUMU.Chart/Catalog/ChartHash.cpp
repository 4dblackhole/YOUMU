#include "Catalog/ChartHash.h"
#include <Windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <variant>

#pragma comment(lib, "bcrypt.lib")

namespace
{
    constexpr std::size_t DigestBytes = 32;

    void Require(const NTSTATUS status)
    {
        if (!BCRYPT_SUCCESS(status))
            // style-allow(throw): the system SHA-256 provider failing is a broken system, like a lost device.
            throw std::runtime_error("Cannot compute a chart hash.");
    }

    // Closes the CNG handles even when hashing throws.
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

    // One SHA-256 over bytes given in pieces.
    class Sha256 final
    {
      public:
        Sha256()
        {
            Require(BCryptOpenAlgorithmProvider(&handles_.algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0));
            Require(BCryptCreateHash(handles_.algorithm, &handles_.hash, nullptr, 0, nullptr, 0, 0));
        }
        void Add(const std::string_view bytes)
        {
            constexpr std::size_t Chunk = 1U << 30;
            for (std::size_t offset = 0; offset < bytes.size(); offset += Chunk)
            {
                const auto count = static_cast<ULONG>((std::min)(Chunk, bytes.size() - offset));
                // style-allow(const-cast): CNG's BCryptHashData takes a mutable pointer but only reads the input.
                auto *data = reinterpret_cast<PUCHAR>(const_cast<char *>(bytes.data() + offset));
                Require(BCryptHashData(handles_.hash, data, count, 0));
            }
        }
        [[nodiscard]] std::string Finish()
        {
            std::array<UCHAR, DigestBytes> digest{};
            Require(BCryptFinishHash(handles_.hash, digest.data(), static_cast<ULONG>(digest.size()), 0));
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
    };

    // The step ("open" or "read") that kept a file from being hashed. A file may vanish or become unreadable at
    // any time, so this is a value, not a throw.
    struct FileHashFailure
    {
        // style-allow(raw-pointer-member): domain library: no engine dependency
        const char *step;
    };

    // Reads the file a megabyte at a time, so a long song never sits in memory whole. Only CNG failures throw.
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
        return hash.Finish();
    }

    [[nodiscard]] std::variant<std::string, HashFailure> FileHash(const std::filesystem::path &path,
                                                                 const char *what)
    {
        auto result = HashFileBytes(path);
        if (auto *hash = std::get_if<std::string>(&result))
            return std::move(*hash);
        return HashFailure{std::string("Cannot ") + std::get<FileHashFailure>(result).step + " the " + what +
                           " file to hash it."};
    }

    [[nodiscard]] bool IsHexDigit(const char ch) noexcept
    {
        return std::isxdigit(static_cast<unsigned char>(ch)) != 0;
    }
} // namespace

std::string ChartBytesHash(const std::string_view bytes)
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

std::variant<std::string, HashFailure> AudioFileHash(const std::filesystem::path &path)
{
    return FileHash(path, "audio");
}

bool IsChartHash(const std::string_view text) noexcept
{
    return text.size() == DigestBytes * 2 && std::ranges::all_of(text, IsHexDigit);
}
