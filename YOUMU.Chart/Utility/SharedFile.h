#pragma once
// Files that one thread or program replaces while another reads them: charts, the song list's index, local offsets,
// Option.ini, collections. Windows refuses to replace a file someone has open unless every reader shares deletion and
// the replacement is a POSIX rename, so both sides are here: whoever replaces such a file writes it with these, and
// whoever reads one opens it with these. A reader goes on with the file it opened, to its end.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

struct FileCloser
{
    void operator()(void *file) const noexcept;
};
using FileHandle = std::unique_ptr<void, FileCloser>; // Null when there is no file.

// Reads a file piece by piece; it may be replaced, moved or deleted meanwhile.
class SharedFileReader final
{
  public:
    // Nothing when the file cannot be opened: it is missing, a folder, or held by a program that shares nothing.
    [[nodiscard]] static std::optional<SharedFileReader> Open(const std::filesystem::path &path);
    // How many bytes were read, zero at the end; nothing when reading failed.
    [[nodiscard]] std::optional<std::size_t> Read(std::span<char> into);
    [[nodiscard]] std::optional<std::uint64_t> Size() const;

  private:
    explicit SharedFileReader(FileHandle file) noexcept : file_(std::move(file)) {}

    FileHandle file_;
};

// The file's bytes, or nothing when it cannot be opened or read (it may be missing or locked) or is larger than that.
[[nodiscard]] std::optional<std::string> ReadWholeFile(const std::filesystem::path &path,
                                                       std::uint64_t maximumBytes = UINT64_MAX);

// What kept a file from being replaced: the step ("create", "write", "flush" or "replace") and the system's reason.
struct FileReplaceFailure
{
    std::string_view step;
    std::error_code error;
};

// Replaces the file's contents with the pieces in order, or creates the file. They are written beside it (<name>.tmp)
// and reach the disk before that file takes the name, so a reader, a failure or a power cut finds the old contents or
// the new ones. A failure removes the temporary file. A read-only file is refused. A file another program holds is
// tried again for a moment, short enough for the main thread.
[[nodiscard]] std::optional<FileReplaceFailure> ReplaceWholeFile(const std::filesystem::path &path,
                                                                 std::initializer_list<std::string_view> pieces);

// Moves a file on the same drive to a name that is free or whose file it replaces, under the same rules.
[[nodiscard]] std::error_code MoveFileOver(const std::filesystem::path &from, const std::filesystem::path &to);
