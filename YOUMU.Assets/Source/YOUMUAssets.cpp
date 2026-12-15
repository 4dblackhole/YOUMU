#include "YOUMUAssets.h"

#include "AssetPack.h"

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
    constexpr std::wstring_view DefaultSkinRelative =
        L"assets\\skins\\Default Skin";
    constexpr DWORD PackIdentityResourceId = 102;
    constexpr std::size_t PackIdentityBytes = 16;
    constexpr std::size_t MaximumExecutablePathChars = 32'768;

    // Holds the installation lock from Acquire until it is destroyed. Moving it hands the lock on.
    class ScopedMutex final
    {
    public:
        [[nodiscard]] static AssetResult<ScopedMutex> Acquire(const wchar_t* name)
        {
            using Result = AssetResult<ScopedMutex>;
            HANDLE handle = CreateMutexW(nullptr, FALSE, name);
            if (handle == nullptr)
            {
                return Result::Failure("Unable to create the built-in asset installation lock.");
            }
            const DWORD wait = WaitForSingleObject(handle, INFINITE);
            if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
            {
                CloseHandle(handle);
                return Result::Failure("Unable to acquire the built-in asset installation lock.");
            }
            return Result::Success(ScopedMutex(handle));
        }

        ScopedMutex(ScopedMutex&& other) noexcept
            : handle_(std::exchange(other.handle_, nullptr))
        {
        }

        ~ScopedMutex()
        {
            if (handle_ != nullptr)
            {
                ReleaseMutex(handle_);
                CloseHandle(handle_);
            }
        }

        ScopedMutex(const ScopedMutex&) = delete;
        ScopedMutex& operator=(const ScopedMutex&) = delete;
        ScopedMutex& operator=(ScopedMutex&&) = delete;

    private:
        explicit ScopedMutex(HANDLE ownedHandle) noexcept
            : handle_(ownedHandle)
        {
        }

        HANDLE handle_{}; // Always a mutex this object has acquired.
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
            // Cleanup is best effort; the failure that stopped the installation is the one reported.
            std::error_code ignored;
            std::filesystem::remove_all(path_, ignored);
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

    [[nodiscard]] AssetResult<std::filesystem::path> FindAssetExecutableDirectory()
    {
        using Result = AssetResult<std::filesystem::path>;
        std::wstring buffer(512, L'\0');
        while (true)
        {
            const DWORD length = GetModuleFileNameW(
                nullptr,
                buffer.data(),
                static_cast<DWORD>(buffer.size()));
            if (length == 0)
            {
                return Result::Failure("Unable to determine the executable path.");
            }
            if (static_cast<std::size_t>(length) < buffer.size() - 1)
            {
                buffer.resize(length);
                return Result::Success(std::filesystem::path(buffer).parent_path());
            }
            if (buffer.size() >= MaximumExecutablePathChars)
            {
                return Result::Failure("The executable path is too long.");
            }
            buffer.resize(buffer.size() * 2);
        }
    }

    [[nodiscard]] AssetResult<std::filesystem::path> LocalApplicationDataDirectory()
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
            return AssetResult<std::filesystem::path>::Failure(
                "Unable to locate the local application-data directory.");
        }
        return AssetResult<std::filesystem::path>::Success(std::filesystem::path(owned.get()));
    }

    [[nodiscard]] AssetResult<std::span<const std::byte>> EmbeddedPack()
    {
        using Result = AssetResult<std::span<const std::byte>>;
        HMODULE module = GetModuleHandleW(nullptr);
        HRSRC resource = FindResourceW(
            module,
            MAKEINTRESOURCEW(BuiltInAssetResourceId),
            RT_RCDATA);
        if (resource == nullptr)
        {
            return Result::Failure("The built-in asset RCDATA resource is missing.");
        }
        HGLOBAL loaded = LoadResource(module, resource);
        const DWORD size = SizeofResource(module, resource);
        const void* data = loaded != nullptr ? LockResource(loaded) : nullptr;
        if (data == nullptr || size == 0)
        {
            return Result::Failure("The built-in asset RCDATA resource is empty.");
        }
        return Result::Success(std::span<const std::byte>(
            static_cast<const std::byte*>(data),
            static_cast<std::size_t>(size)));
    }

    [[nodiscard]] bool IsLowerHexDigit(const char c) noexcept
    {
        if (c >= '0' && c <= '9')
        {
            return true;
        }
        return c >= 'a' && c <= 'f';
    }

    [[nodiscard]] AssetResult<std::string> PackHash()
    {
        using Result = AssetResult<std::string>;
        // Cache identity is computed at build time; startup need not scan
        // every font/skin byte. Pack format and existing cache paths stay intact.
        const auto module = GetModuleHandleW(nullptr);
        const auto resource = FindResourceW(module, MAKEINTRESOURCEW(PackIdentityResourceId), RT_RCDATA);
        const auto loaded = resource ? LoadResource(module, resource) : nullptr;
        const auto data = loaded ? LockResource(loaded) : nullptr;
        if (!data || SizeofResource(module, resource) != PackIdentityBytes)
            return Result::Failure("The built-in asset cache identity is missing.");
        std::string hash(static_cast<const char *>(data), PackIdentityBytes);
        if (!std::ranges::all_of(hash, IsLowerHexDigit))
            return Result::Failure("The built-in asset cache identity is invalid.");
        return Result::Success(std::move(hash));
    }

    [[nodiscard]] bool InstallationIsComplete(
        const std::filesystem::path& root,
        const std::string_view hash,
        const std::vector<AssetPackEntry>& entries)
    {
        std::ifstream marker(root / ".complete", std::ios::binary);
        std::string markerHash;
        if (!marker || !std::getline(marker, markerHash) ||
            markerHash != hash)
        {
            return false;
        }
        for (const AssetPackEntry& entry : entries)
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

    // Why a file system call failed, for the message shown with the step that failed.
    [[nodiscard]] std::string FailureWith(const char* step, const std::error_code& error)
    {
        return std::string(step) + ": " + error.message();
    }

    // Nothing when the entry was written; otherwise why not.
    [[nodiscard]] std::optional<std::string> WriteEntry(
        const std::filesystem::path& target,
        const std::span<const std::byte> bytes,
        const AssetPackEntry& entry)
    {
        std::error_code error;
        std::filesystem::create_directories(target.parent_path(), error);
        if (error)
        {
            return FailureWith("Unable to create a built-in asset cache folder", error);
        }
        std::ofstream stream(target, std::ios::binary | std::ios::trunc);
        if (!stream)
        {
            return "Unable to create a built-in asset cache file.";
        }
        if (entry.size >
            static_cast<std::uint64_t>(
                std::numeric_limits<std::streamsize>::max()))
        {
            return "A built-in asset is too large to extract.";
        }
        stream.write(
            reinterpret_cast<const char*>(bytes.data() + entry.offset),
            static_cast<std::streamsize>(entry.size));
        if (!stream)
        {
            return "Unable to write a built-in asset cache file.";
        }
        return std::nullopt;
    }

    // Nothing when the marker was written (the staging folder is then a complete install); otherwise why not.
    [[nodiscard]] std::optional<std::string> WriteCompleteMarker(
        const std::filesystem::path& folder, const std::string& hash)
    {
        std::ofstream marker(
            folder / ".complete",
            std::ios::binary | std::ios::trunc);
        marker << hash << '\n';
        if (!marker)
        {
            return "Unable to finalize the built-in asset cache.";
        }
        return std::nullopt;
    }

    // Writes every entry and the marker into the staging folder, then renames the folder to destination.
    [[nodiscard]] std::optional<std::string> PublishPack(
        StagingDirectory& staging,
        const std::filesystem::path& destination,
        const std::span<const std::byte> bytes,
        const std::vector<AssetPackEntry>& entries,
        const std::string& hash)
    {
        std::error_code error;
        std::filesystem::create_directories(destination.parent_path(), error);
        if (error)
        {
            return FailureWith("Unable to create the built-in asset cache", error);
        }
        std::filesystem::remove_all(staging.Path(), error);
        std::filesystem::create_directories(staging.Path(), error);
        if (error)
        {
            return FailureWith("Unable to create the built-in asset staging folder", error);
        }
        for (const AssetPackEntry& entry : entries)
        {
            if (std::optional<std::string> failure = WriteEntry(staging.Path() / entry.relativePath, bytes, entry))
            {
                return failure;
            }
        }
        if (std::optional<std::string> failure = WriteCompleteMarker(staging.Path(), hash))
        {
            return failure;
        }
        std::filesystem::remove_all(destination, error);
        std::filesystem::rename(staging.Path(), destination, error);
        if (error)
        {
            return FailureWith("Unable to publish the built-in asset cache", error);
        }
        staging.MarkPublished();
        return std::nullopt;
    }

    [[nodiscard]] AssetResult<std::filesystem::path> InstallPack(
        const std::span<const std::byte> bytes,
        const std::vector<AssetPackEntry>& entries,
        const std::string& hash)
    {
        using Result = AssetResult<std::filesystem::path>;
        AssetResult<std::filesystem::path> appData = LocalApplicationDataDirectory();
        if (!appData.value)
        {
            return appData;
        }
        const std::filesystem::path cache = *appData.value / L"YOUMU" / L"BuiltInAssets";
        const std::filesystem::path destination = cache / hash;

        const AssetResult<ScopedMutex> installationMutex = ScopedMutex::Acquire(
            L"Local\\YOUMU.BuiltInAssets.Install");
        if (!installationMutex.value)
        {
            return Result::Failure(installationMutex.error);
        }

        if (InstallationIsComplete(destination, hash, entries))
        {
            return Result::Success(destination);
        }

        StagingDirectory staging(cache /
            (hash + ".tmp." + std::to_string(GetCurrentProcessId())));
        if (std::optional<std::string> failure = PublishPack(staging, destination, bytes, entries, hash))
        {
            return Result::Failure(std::move(*failure));
        }
        return Result::Success(destination);
    }

    void StoreInitializationError(std::string &output, const char *message) noexcept
    {
        try
        {
            output = message;
        }
        catch (...) // style-allow(catch): reporting an allocation failure must not turn a failed initialization into termination.
        {
            output.clear();
        }
    }

    // Install's way out: the reason goes to the caller's string by a move, which cannot throw.
    std::nullopt_t Fail(std::string& error, std::string&& why) noexcept
    {
        error = std::move(why);
        return std::nullopt;
    }

    // The path stays inside its root: a relative path with no "." or ".." part. Callers pass literal paths,
    // so a path that breaks this is a mistake in the calling code, not a condition of the player's data.
    void RequireRelativePath(const std::filesystem::path& path)
    {
        if (const std::optional<std::string_view> problem = FindAssetPathProblem(path))
        {
            throw std::runtime_error(std::string(*problem)); // style-allow(throw): a calling-code mistake (see above), not a runtime condition.
        }
    }

    [[nodiscard]] std::filesystem::path ResolveBuiltInFile(
        const std::filesystem::path& root,
        const std::filesystem::path& relativePath)
    {
        RequireRelativePath(relativePath);
        const std::filesystem::path path = root / relativePath;
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error) || error)
        {
            // style-allow(throw): Install checked the cache complete, so only a cache damaged during the run gets here.
            throw std::runtime_error(
                "A required built-in asset is missing from the cache.");
        }
        return path;
    }
}

std::filesystem::path FindExecutableDirectory() noexcept
{
    // The callers (the log's hidden folders, the log's own folder) carry on without it.
    return FindAssetExecutableDirectory().value.value_or(std::filesystem::path{});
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

// The steps report their failures as values, so what can still throw here is the standard library running out of memory
// (every message is a std::string). Install is noexcept and stays a returned nothing then, which FailureBoundaryTests checks.
std::optional<BuiltInAssets> BuiltInAssets::Install(std::string &error) noexcept
{
    try
    {
        AssetResult<std::span<const std::byte>> pack = EmbeddedPack();
        if (!pack.value)
            return Fail(error, std::move(pack.error));
        const std::span<const std::byte> bytes = *pack.value;
        AssetResult<std::vector<AssetPackEntry>> parsed = ParseAssetPack(bytes);
        if (!parsed.value)
            return Fail(error, std::move(parsed.error));
        const std::vector<AssetPackEntry> &entries = *parsed.value;
        AssetResult<std::string> hash = PackHash();
        if (!hash.value)
            return Fail(error, std::move(hash.error));
        AssetResult<std::filesystem::path> root = InstallPack(bytes, entries, *hash.value);
        if (!root.value)
            return Fail(error, std::move(root.error));
        AssetResult<std::filesystem::path> executableDirectory = FindAssetExecutableDirectory();
        if (!executableDirectory.value)
            return Fail(error, std::move(executableDirectory.error));
        std::filesystem::path userAssetRoot = FindUserAssetRoot(*executableDirectory.value);
        std::vector<EmbeddedFile> embedded;
        embedded.reserve(entries.size());
        // ParseAssetPack checked that every range lies inside the pack.
        for (const AssetPackEntry &entry : entries)
            embedded.push_back({entry.relativePath, bytes.subspan(static_cast<std::size_t>(entry.offset),
                                                                  static_cast<std::size_t>(entry.size))});
        error.clear();
        return BuiltInAssets(std::move(*root.value), std::move(*executableDirectory.value), std::move(userAssetRoot),
                             std::move(embedded));
    }
    catch (const std::exception &exception) // style-allow(catch): out of memory (see above) must not end the process; a nothing with the text if it fits.
    {
        StoreInitializationError(error, exception.what());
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
    RequireRelativePath(relativePath);
    // Paths compare element by element, so either separator finds the pack's forward-slash path.
    const auto found = std::ranges::find(embedded_, relativePath, &EmbeddedFile::relativePath);
    if (found == embedded_.end())
        throw std::runtime_error("A required built-in asset is missing from the pack."); // style-allow(throw): the pack is fixed at build time; a name it lacks is a mistake in the calling code.
    return found->bytes;
}

std::filesystem::path BuiltInAssets::ResolveSkin(const std::filesystem::path &preferredSkinRoot,
                                                 const std::filesystem::path &relativePath) const
{
    RequireRelativePath(relativePath);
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
