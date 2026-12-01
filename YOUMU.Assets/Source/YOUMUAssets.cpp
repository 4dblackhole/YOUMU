#include "YOUMUAssets.h"

#include <Windows.h>
#include <ShlObj.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#pragma comment(lib, "Ole32.lib")
#pragma comment(lib, "Shell32.lib")

namespace
{
    constexpr std::string_view PackMagic = "FDRPAK01";
    constexpr std::uint32_t PackVersion = 1;
    constexpr std::size_t MaximumEntryCount = 16'384;
    constexpr std::size_t MaximumPathBytes = 32'768;
    constexpr std::wstring_view DefaultSkinRelative =
        L"assets\\skins\\Default Skin";

    struct PackEntry
    {
        std::filesystem::path relativePath;
        std::uint64_t offset{};
        std::uint64_t size{};
    };

    class ScopedMutex final
    {
    public:
        explicit ScopedMutex(const wchar_t* name)
        {
            handle_ = CreateMutexW(nullptr, FALSE, name);
            if (handle_ == nullptr)
            {
                throw std::runtime_error(
                    "Unable to create the built-in asset installation lock.");
            }
            const DWORD wait = WaitForSingleObject(handle_, INFINITE);
            if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
            {
                CloseHandle(handle_);
                handle_ = nullptr;
                throw std::runtime_error(
                    "Unable to acquire the built-in asset installation lock.");
            }
            ownsMutex_ = true;
        }

        ~ScopedMutex()
        {
            if (ownsMutex_)
            {
                ReleaseMutex(handle_);
            }
            if (handle_ != nullptr)
            {
                CloseHandle(handle_);
            }
        }

        ScopedMutex(const ScopedMutex&) = delete;
        ScopedMutex& operator=(const ScopedMutex&) = delete;

    private:
        HANDLE handle_{};
        bool ownsMutex_{};
    };

    struct CoTaskMemDeleter
    {
        void operator()(wchar_t* value) const noexcept
        {
            CoTaskMemFree(value);
        }
    };

    // Owns a staging folder until it is renamed into place; removes what is left of it when the
    // installation stops part-way.
    class StagingDirectory final
    {
    public:
        explicit StagingDirectory(std::filesystem::path path) noexcept
            : path_(std::move(path))
        {
        }

        ~StagingDirectory()
        {
            if (published_)
            {
                return;
            }
            try
            {
                std::error_code ignored;
                std::filesystem::remove_all(path_, ignored);
            }
            catch (...)
            {
                // Cleanup is best effort; the failure that stopped the installation is the one reported.
            }
        }

        StagingDirectory(const StagingDirectory&) = delete;
        StagingDirectory& operator=(const StagingDirectory&) = delete;

        [[nodiscard]] const std::filesystem::path& Path() const noexcept
        {
            return path_;
        }

        void MarkPublished() noexcept
        {
            published_ = true;
        }

    private:
        std::filesystem::path path_;
        bool published_{};
    };

    [[nodiscard]] std::filesystem::path FindAssetExecutableDirectory()
    {
        std::wstring buffer(512, L'\0');
        while (true)
        {
            const DWORD length = GetModuleFileNameW(
                nullptr,
                buffer.data(),
                static_cast<DWORD>(buffer.size()));
            if (length == 0)
            {
                throw std::runtime_error(
                    "Unable to determine the executable path.");
            }
            if (static_cast<std::size_t>(length) < buffer.size() - 1)
            {
                buffer.resize(length);
                return std::filesystem::path(buffer).parent_path();
            }
            if (buffer.size() >= 32'768)
            {
                throw std::runtime_error("The executable path is too long.");
            }
            buffer.resize(buffer.size() * 2);
        }
    }

    [[nodiscard]] std::filesystem::path LocalApplicationDataDirectory()
    {
        PWSTR value = nullptr;
        const HRESULT result = SHGetKnownFolderPath(
            FOLDERID_LocalAppData,
            KF_FLAG_CREATE,
            nullptr,
            &value);
        // The caller frees the string whether or not the call succeeded.
        const std::unique_ptr<wchar_t, CoTaskMemDeleter> owned(value);
        if (FAILED(result) || owned == nullptr)
        {
            throw std::runtime_error(
                "Unable to locate the local application-data directory.");
        }
        return std::filesystem::path(owned.get());
    }

    [[nodiscard]] std::span<const std::byte> EmbeddedPack()
    {
        HMODULE module = GetModuleHandleW(nullptr);
        HRSRC resource = FindResourceW(
            module,
            MAKEINTRESOURCEW(BuiltInAssetResourceId),
            RT_RCDATA);
        if (resource == nullptr)
        {
            throw std::runtime_error(
                "The built-in asset RCDATA resource is missing.");
        }
        HGLOBAL loaded = LoadResource(module, resource);
        const DWORD size = SizeofResource(module, resource);
        const void* data = loaded != nullptr ? LockResource(loaded) : nullptr;
        if (data == nullptr || size == 0)
        {
            throw std::runtime_error(
                "The built-in asset RCDATA resource is empty.");
        }
        return {
            static_cast<const std::byte*>(data),
            static_cast<std::size_t>(size)};
    }

    [[nodiscard]] bool HasRemainingBytes(
        const std::span<const std::byte> bytes,
        const std::size_t cursor,
        const std::size_t count) noexcept
    {
        return cursor <= bytes.size() && bytes.size() - cursor >= count;
    }

    [[nodiscard]] bool IsLowerHexDigit(const char c) noexcept
    {
        if (c >= '0' && c <= '9')
        {
            return true;
        }
        return c >= 'a' && c <= 'f';
    }

    template <typename Integer>
    [[nodiscard]] Integer ReadUnsigned(
        const std::span<const std::byte> bytes,
        std::size_t& cursor)
    {
        static_assert(std::is_unsigned_v<Integer>);
        if (!HasRemainingBytes(bytes, cursor, sizeof(Integer)))
        {
            throw std::runtime_error(
                "The built-in asset pack header is truncated.");
        }
        Integer value{};
        for (std::size_t index = 0; index < sizeof(Integer); ++index)
        {
            value |= static_cast<Integer>(
                std::to_integer<unsigned char>(bytes[cursor + index]))
                << (index * 8);
        }
        cursor += sizeof(Integer);
        return value;
    }

    [[nodiscard]] std::wstring Utf8ToWide(const std::string_view value)
    {
        if (value.empty())
        {
            return {};
        }
        const int length = MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            value.data(),
            static_cast<int>(value.size()),
            nullptr,
            0);
        if (length <= 0)
        {
            throw std::runtime_error(
                "The built-in asset pack contains an invalid UTF-8 path.");
        }
        std::wstring result(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(
            CP_UTF8,
            MB_ERR_INVALID_CHARS,
            value.data(),
            static_cast<int>(value.size()),
            result.data(),
            length);
        return result;
    }

    void ValidateRelativePath(const std::filesystem::path& path)
    {
        if (path.empty() || path.is_absolute() || path.has_root_path())
        {
            throw std::runtime_error(
                "A built-in asset path must be relative.");
        }
        for (const std::filesystem::path& component : path)
        {
            if (component.empty() || component == L"." ||
                component == L"..")
            {
                throw std::runtime_error(
                    "A built-in asset path escapes its asset root.");
            }
        }
    }

    [[nodiscard]] std::vector<PackEntry> ParsePack(
        const std::span<const std::byte> bytes)
    {
        if (bytes.size() < PackMagic.size() ||
            !std::equal(
                PackMagic.begin(),
                PackMagic.end(),
                bytes.begin(),
                [](const char expected, const std::byte actual)
                {
                    return static_cast<unsigned char>(expected) ==
                        std::to_integer<unsigned char>(actual);
                }))
        {
            throw std::runtime_error(
                "The built-in asset pack has an invalid signature.");
        }
        std::size_t cursor = PackMagic.size();
        if (ReadUnsigned<std::uint32_t>(bytes, cursor) != PackVersion)
        {
            throw std::runtime_error(
                "The built-in asset pack version is unsupported.");
        }
        const std::uint32_t count =
            ReadUnsigned<std::uint32_t>(bytes, cursor);
        if (count == 0 || count > MaximumEntryCount)
        {
            throw std::runtime_error(
                "The built-in asset pack entry count is invalid.");
        }

        std::vector<PackEntry> entries;
        entries.reserve(count);
        for (std::uint32_t index = 0; index < count; ++index)
        {
            const std::uint32_t pathSize =
                ReadUnsigned<std::uint32_t>(bytes, cursor);
            if (pathSize == 0 || pathSize > MaximumPathBytes ||
                !HasRemainingBytes(bytes, cursor, pathSize))
            {
                throw std::runtime_error(
                    "The built-in asset pack path is invalid.");
            }
            const std::string_view utf8Path(
                reinterpret_cast<const char*>(bytes.data() + cursor),
                pathSize);
            cursor += pathSize;
            PackEntry entry;
            entry.relativePath = std::filesystem::path(
                Utf8ToWide(utf8Path));
            ValidateRelativePath(entry.relativePath);
            entry.offset = ReadUnsigned<std::uint64_t>(bytes, cursor);
            entry.size = ReadUnsigned<std::uint64_t>(bytes, cursor);
            if (entry.offset > bytes.size() ||
                entry.size > bytes.size() - entry.offset)
            {
                throw std::runtime_error(
                    "The built-in asset pack data range is invalid.");
            }
            entries.push_back(std::move(entry));
        }
        return entries;
    }

    [[nodiscard]] std::string PackHash()
    {
        // Cache identity is computed at build time; startup need not scan
        // every font/skin byte. Pack format and existing cache paths stay intact.
        const auto module = GetModuleHandleW(nullptr);
        const auto resource = FindResourceW(module, MAKEINTRESOURCEW(102), RT_RCDATA);
        const auto loaded = resource ? LoadResource(module, resource) : nullptr;
        const auto data = loaded ? LockResource(loaded) : nullptr;
        if (!data || SizeofResource(module, resource) != 16)
            throw std::runtime_error("The built-in asset cache identity is missing.");
        const std::string hash(static_cast<const char *>(data), 16);
        if (!std::ranges::all_of(hash, IsLowerHexDigit))
            throw std::runtime_error("The built-in asset cache identity is invalid.");
        return hash;
    }

    [[nodiscard]] bool InstallationIsComplete(
        const std::filesystem::path& root,
        const std::string_view hash,
        const std::vector<PackEntry>& entries)
    {
        std::ifstream marker(root / ".complete", std::ios::binary);
        std::string markerHash;
        if (!marker || !std::getline(marker, markerHash) ||
            markerHash != hash)
        {
            return false;
        }
        for (const PackEntry& entry : entries)
        {
            const std::filesystem::path target = root / entry.relativePath;
            std::error_code error;
            if (!std::filesystem::is_regular_file(target, error) || error)
            {
                return false;
            }
            if (std::filesystem::file_size(target, error) != entry.size || error)
            {
                return false;
            }
        }
        return true;
    }

    void WriteEntry(
        const std::filesystem::path& target,
        const std::span<const std::byte> bytes,
        const PackEntry& entry)
    {
        std::filesystem::create_directories(target.parent_path());
        std::ofstream stream(target, std::ios::binary | std::ios::trunc);
        if (!stream)
        {
            throw std::runtime_error(
                "Unable to create a built-in asset cache file.");
        }
        if (entry.size >
            static_cast<std::uint64_t>(
                std::numeric_limits<std::streamsize>::max()))
        {
            throw std::runtime_error(
                "A built-in asset is too large to extract.");
        }
        stream.write(
            reinterpret_cast<const char*>(bytes.data() + entry.offset),
            static_cast<std::streamsize>(entry.size));
        if (!stream)
        {
            throw std::runtime_error(
                "Unable to write a built-in asset cache file.");
        }
    }

    [[nodiscard]] std::filesystem::path InstallPack(
        const std::span<const std::byte> bytes,
        const std::vector<PackEntry>& entries,
        const std::string& hash)
    {
        const std::filesystem::path cache =
            LocalApplicationDataDirectory() /
            L"YOUMU" / L"BuiltInAssets";
        const std::filesystem::path destination = cache / hash;

        const ScopedMutex installationMutex(
            L"Local\\YOUMU.BuiltInAssets.Install");

        if (InstallationIsComplete(destination, hash, entries))
        {
            return destination;
        }

        StagingDirectory staging(cache /
            (hash + ".tmp." + std::to_string(GetCurrentProcessId())));
        std::filesystem::create_directories(cache);
        std::filesystem::remove_all(staging.Path());
        std::filesystem::create_directories(staging.Path());
        for (const PackEntry& entry : entries)
        {
            WriteEntry(staging.Path() / entry.relativePath, bytes, entry);
        }
        {
            std::ofstream marker(
                staging.Path() / ".complete",
                std::ios::binary | std::ios::trunc);
            marker << hash << '\n';
            if (!marker)
            {
                throw std::runtime_error(
                    "Unable to finalize the built-in asset cache.");
            }
        }
        std::filesystem::remove_all(destination);
        std::filesystem::rename(staging.Path(), destination);
        staging.MarkPublished();
        return destination;
    }

    void StoreInitializationError(std::string &output, const char *message) noexcept
    {
        try
        {
            output = message;
        }
        catch (...)
        {
            // Reporting allocation failure must not turn a failed initialization into termination.
            output.clear();
        }
    }

    [[nodiscard]] std::filesystem::path ResolveBuiltInFile(
        const std::filesystem::path& root,
        const std::filesystem::path& relativePath)
    {
        ValidateRelativePath(relativePath);
        const std::filesystem::path path = root / relativePath;
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error) || error)
        {
            throw std::runtime_error(
                "A required built-in asset is missing from the cache.");
        }
        return path;
    }
}

std::filesystem::path FindExecutableDirectory() noexcept
{
    try
    {
        return FindAssetExecutableDirectory();
    }
    catch (...)
    {
        // The callers (the log's hidden folders, the log's own folder) carry on without it.
        return {};
    }
}

std::filesystem::path FindUserAssetRoot(const std::filesystem::path &executableDirectory)
{
    const std::filesystem::path development =
        (executableDirectory / L"../../../Client/Assets").lexically_normal();
    std::error_code error;
    if (std::filesystem::is_directory(development, error) && !error)
        return development;
    return executableDirectory / L"Asset";
}

std::optional<BuiltInAssets> BuiltInAssets::Install(std::string &error) noexcept
{
    try
    {
        const std::span<const std::byte> bytes = EmbeddedPack();
        const std::vector<PackEntry> entries = ParsePack(bytes);
        const std::string hash = PackHash();
        std::filesystem::path root = InstallPack(bytes, entries, hash);
        std::filesystem::path executableDirectory = FindAssetExecutableDirectory();
        std::filesystem::path userAssetRoot = FindUserAssetRoot(executableDirectory);
        std::vector<EmbeddedFile> embedded;
        embedded.reserve(entries.size());
        // ParsePack checked that every range lies inside the pack.
        for (const PackEntry &entry : entries)
            embedded.push_back({entry.relativePath, bytes.subspan(static_cast<std::size_t>(entry.offset),
                                                                  static_cast<std::size_t>(entry.size))});
        error.clear();
        return BuiltInAssets(std::move(root), std::move(executableDirectory), std::move(userAssetRoot),
                             std::move(embedded));
    }
    catch (const std::exception &exception)
    {
        StoreInitializationError(error, exception.what());
        return std::nullopt;
    }
    catch (...)
    {
        StoreInitializationError(error, "Unknown built-in asset initialization error.");
        return std::nullopt;
    }
}

BuiltInAssets::BuiltInAssets(std::filesystem::path root, std::filesystem::path executableDirectory,
                             std::filesystem::path userAssetRoot, std::vector<EmbeddedFile> embedded) noexcept
    : root_(std::move(root)), executableDirectory_(std::move(executableDirectory)),
      userAssetRoot_(std::move(userAssetRoot)), embedded_(std::move(embedded))
{
}

std::filesystem::path BuiltInAssets::UserSongsRoot() const
{
    return userAssetRoot_ / L"Songs";
}

std::filesystem::path BuiltInAssets::Resolve(const std::filesystem::path &relativePath) const
{
    return ResolveBuiltInFile(root_, relativePath);
}

std::span<const std::byte> BuiltInAssets::Embedded(const std::filesystem::path &relativePath) const
{
    ValidateRelativePath(relativePath);
    // Paths compare element by element, so either separator finds the pack's forward-slash path.
    const auto found = std::ranges::find(embedded_, relativePath, &EmbeddedFile::relativePath);
    if (found == embedded_.end())
        throw std::runtime_error("A required built-in asset is missing from the pack.");
    return found->bytes;
}

std::filesystem::path BuiltInAssets::ResolveSkin(const std::filesystem::path &preferredSkinRoot,
                                                 const std::filesystem::path &relativePath) const
{
    ValidateRelativePath(relativePath);
    if (!preferredSkinRoot.empty())
    {
        const std::filesystem::path preferred =
            preferredSkinRoot / relativePath;
        std::error_code error;
        if (std::filesystem::is_regular_file(preferred, error) && !error)
        {
            return preferred;
        }
    }
    return ResolveBuiltInFile(
        root_, std::filesystem::path(DefaultSkinRelative) / relativePath);
}

std::filesystem::path BuiltInAssets::ResolveDefaultSkin(const std::filesystem::path &relativePath) const
{
    const std::filesystem::path looseDefaultSkin =
        userAssetRoot_ / L"Skins" / L"Default Skin";
    return ResolveSkin(looseDefaultSkin, relativePath);
}
