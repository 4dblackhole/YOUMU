#include "Utility/SharedFile.h"
#include <Windows.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>
#include <vector>

namespace
{
    constexpr DWORD ShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    // A file held by a virus scanner or a folder view is free again soon. The waits together stay near one frame.
    constexpr int Attempts = 3;
    constexpr DWORD RetryMilliseconds = 10;
    constexpr int TemporaryNames = 100; // Each one taken is another writer of the same file at work.

    [[nodiscard]] std::error_code SystemError(const DWORD error) noexcept
    {
        return {static_cast<int>(error), std::system_category()};
    }

    [[nodiscard]] bool IsHeld(const DWORD error) noexcept
    {
        // MoveFileExW and a file on its way to be deleted say "access denied".
        return error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED;
    }

    // The drive (FAT, some network shares) has no POSIX rename.
    [[nodiscard]] bool IsUnsupported(const DWORD error) noexcept
    {
        constexpr DWORD Unsupported[]{ERROR_INVALID_FUNCTION, ERROR_NOT_SUPPORTED, ERROR_INVALID_PARAMETER,
                                      ERROR_INVALID_LEVEL};
        return std::ranges::find(Unsupported, error) != std::end(Unsupported);
    }

    template <class Attempt>
    [[nodiscard]] DWORD WhileHeld(const Attempt &attempt)
    {
        DWORD error = attempt();
        for (int tries = 1; tries < Attempts && IsHeld(error); ++tries)
        {
            Sleep(RetryMilliseconds);
            error = attempt();
        }
        return error;
    }

    // Null when the file cannot be opened or created; GetLastError then says why.
    [[nodiscard]] FileHandle OpenFileHandle(const std::filesystem::path &path, const DWORD access, const DWORD share,
                                            const DWORD creation, const DWORD flags) noexcept
    {
        const HANDLE file =
            CreateFileW(path.c_str(), access, share, nullptr, creation, FILE_ATTRIBUTE_NORMAL | flags, nullptr);
        return FileHandle(file == INVALID_HANDLE_VALUE ? nullptr : file);
    }

    // Gives the open file the name `to`, in one step for everyone else. Its handle has DELETE access.
    [[nodiscard]] DWORD RenameOpenFile(const HANDLE file, const std::filesystem::path &to)
    {
        std::error_code problem;
        const auto name = std::filesystem::absolute(to, problem).wstring(); // Without a folder it would need a handle.
        if (problem)
            return static_cast<DWORD>(problem.value());
        const auto nameBytes = name.size() * sizeof(wchar_t);
        std::vector<std::byte> buffer(sizeof(FILE_RENAME_INFO) + nameBytes); // Its one character is the terminator.
        auto *const rename = std::construct_at(reinterpret_cast<FILE_RENAME_INFO *>(buffer.data()));
        rename->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
        rename->FileNameLength = static_cast<DWORD>(nameBytes);
        std::memcpy(buffer.data() + offsetof(FILE_RENAME_INFO, FileName), name.data(), nameBytes);
        return SetFileInformationByHandle(file, FileRenameInfoEx, rename, static_cast<DWORD>(buffer.size()))
                   ? ERROR_SUCCESS
                   : GetLastError();
    }

    [[nodiscard]] DWORD MoveWithoutPosix(const std::filesystem::path &from, const std::filesystem::path &to)
    {
        return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                   ? ERROR_SUCCESS
                   : GetLastError();
    }

    // The new contents under a temporary name. They keep one handle from the first byte to the rename, so no other
    // writer takes the name in between. Without Publish the file goes.
    class StagedFile final
    {
      public:
        // A temporary file left by a crash is overwritten; one that another writer has open is passed over.
        explicit StagedFile(const std::filesystem::path &target) : target_(target)
        {
            for (int name = 1; name <= TemporaryNames; ++name)
            {
                path_ = target;
                path_ += name == 1 ? L".tmp" : L"." + std::to_wstring(name) + L".tmp";
                // A reader may open the file while it still has this handle, right after the rename.
                file_ = OpenFileHandle(path_, GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                       CREATE_ALWAYS, FILE_FLAG_WRITE_THROUGH);
                error_ = file_ ? ERROR_SUCCESS : GetLastError();
                if (error_ != ERROR_SHARING_VIOLATION)
                    return;
            }
        }
        ~StagedFile()
        {
            if (!file_ || published_)
                return;
            FILE_DISPOSITION_INFO gone{TRUE}; // As its handle closes.
            SetFileInformationByHandle(file_.get(), FileDispositionInfo, &gone, sizeof(gone));
        }
        StagedFile(const StagedFile &) = delete;
        StagedFile &operator=(const StagedFile &) = delete;

        [[nodiscard]] DWORD Error() const noexcept { return error_; } // Of creating it.
        [[nodiscard]] DWORD Write(std::string_view bytes) const noexcept
        {
            while (!bytes.empty())
            {
                const auto count = static_cast<DWORD>((std::min)(bytes.size(), static_cast<std::size_t>(MAXDWORD)));
                DWORD written{};
                if (!WriteFile(file_.get(), bytes.data(), count, &written, nullptr))
                    return GetLastError();
                if (written == 0)
                    return ERROR_WRITE_FAULT;
                bytes.remove_prefix(written);
            }
            return ERROR_SUCCESS;
        }
        [[nodiscard]] DWORD Flush() const noexcept { return FlushFileBuffers(file_.get()) ? ERROR_SUCCESS : GetLastError(); }
        [[nodiscard]] DWORD Publish()
        {
            const DWORD error = WhileHeld([this] { return RenameOpenFile(file_.get(), target_); });
            if (IsUnsupported(error))
                return PublishWithoutPosix();
            published_ = error == ERROR_SUCCESS;
            return error;
        }

      private:
        [[nodiscard]] DWORD PublishWithoutPosix()
        {
            file_.reset();
            const DWORD error = WhileHeld([this] { return MoveWithoutPosix(path_, target_); });
            if (error != ERROR_SUCCESS)
                DeleteFileW(path_.c_str());
            return error;
        }

        const std::filesystem::path &target_; // style-allow(reference-member): one call: the caller's
        std::filesystem::path path_;
        FileHandle file_;
        DWORD error_{};
        bool published_{};
    };
} // namespace

void FileCloser::operator()(void *const file) const noexcept
{
    CloseHandle(file);
}

std::optional<SharedFileReader> SharedFileReader::Open(const std::filesystem::path &path)
{
    auto file = OpenFileHandle(path, GENERIC_READ, ShareAll, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN);
    if (!file)
        return std::nullopt;
    return SharedFileReader(std::move(file));
}

std::optional<std::size_t> SharedFileReader::Read(const std::span<char> into)
{
    const auto count = static_cast<DWORD>((std::min)(into.size(), static_cast<std::size_t>(MAXDWORD)));
    DWORD read{};
    if (!ReadFile(file_.get(), into.data(), count, &read, nullptr))
        return std::nullopt;
    return read;
}

std::optional<std::uint64_t> SharedFileReader::Size() const
{
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file_.get(), &size))
        return std::nullopt;
    return static_cast<std::uint64_t>(size.QuadPart);
}

std::optional<std::string> ReadWholeFile(const std::filesystem::path &path, const std::uint64_t maximumBytes)
{
    auto file = SharedFileReader::Open(path);
    const auto size = file ? file->Size() : std::nullopt;
    if (!size || *size > maximumBytes)
        return std::nullopt;
    std::string bytes(static_cast<std::size_t>(*size), '\0');
    std::size_t filled = 0;
    while (filled < bytes.size())
    {
        const auto read = file->Read(std::span(bytes).subspan(filled));
        if (!read)
            return std::nullopt;
        if (*read == 0)
            break; // The file became shorter since.
        filled += *read;
    }
    bytes.resize(filled);
    return bytes;
}

std::optional<FileReplaceFailure> ReplaceWholeFile(const std::filesystem::path &path,
                                                   const std::initializer_list<std::string_view> pieces)
{
    StagedFile staged(path);
    if (staged.Error() != ERROR_SUCCESS)
        return FileReplaceFailure{"create", SystemError(staged.Error())};
    for (const auto piece : pieces)
        if (const DWORD error = staged.Write(piece); error != ERROR_SUCCESS)
            return FileReplaceFailure{"write", SystemError(error)};
    if (const DWORD error = staged.Flush(); error != ERROR_SUCCESS)
        return FileReplaceFailure{"flush", SystemError(error)};
    if (const DWORD error = staged.Publish(); error != ERROR_SUCCESS)
        return FileReplaceFailure{"replace", SystemError(error)};
    return std::nullopt;
}

std::error_code MoveFileOver(const std::filesystem::path &from, const std::filesystem::path &to)
{
    const DWORD error = WhileHeld(
        [&]
        {
            auto file = OpenFileHandle(from, DELETE | SYNCHRONIZE, ShareAll, OPEN_EXISTING, FILE_FLAG_WRITE_THROUGH);
            if (!file)
                return GetLastError();
            const DWORD renamed = RenameOpenFile(file.get(), to);
            if (!IsUnsupported(renamed))
                return renamed;
            file.reset();
            return MoveWithoutPosix(from, to);
        });
    return SystemError(error);
}
