#include "GameLog.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <format>
#include <span>
#include <string>
#include <system_error>
#include <vector>

#include "Utf8/Utf8.h"

namespace game_log
{
    namespace
    {
        constexpr std::wstring_view FilePrefix = L"youmu-";
        constexpr std::size_t LineCapacity = 2048;

        // A folder name to keep out of the log, as UTF-8, and what the log shows instead.
        struct HiddenFolder
        {
            std::string path;
            std::string_view shown;
        };
        // The process's one diagnostic log. Every use is in this file.
        struct ProcessLog
        {
            // Opened for appending only, so each WriteFile lands whole at the end: lines from different threads
            // never mix and no lock is needed.
            std::atomic<HANDLE> file{INVALID_HANDLE_VALUE};
            // Set once by the Session before any other thread exists and only read afterwards.
            std::array<HiddenFolder, 2> hiddenFolders;
            // Set and cleared by the Session, on the thread that owns it.
            std::filesystem::path currentFile;
        };
        // style-allow(global-mutable): the process's one diagnostic log; crash handlers write it without context or allocation.
        ProcessLog processLog;

        [[nodiscard]] std::wstring UserProfileFolder()
        {
            std::wstring folder(MAX_PATH, L'\0');
            const DWORD length =
                GetEnvironmentVariableW(L"USERPROFILE", folder.data(), static_cast<DWORD>(folder.size()));
            // Zero is "not set"; a length that does not fit is the size it would need.
            folder.resize(length < folder.size() ? length : 0);
            return folder;
        }

        // The game folder comes first: it is often inside the profile folder, and
        // the shorter name says more.
        void RememberHiddenFolders(const std::filesystem::path &gameFolder)
        {
            processLog.hiddenFolders[0] = {utf8::PathToUtf8Lossy(gameFolder.lexically_normal()), "<game>"};
            processLog.hiddenFolders[1] = {utf8::ToUtf8Lossy(UserProfileFolder()), "%USERPROFILE%"};
        }

        // Whether the text starts with the path, written with either separator (a generic path has '/').
        [[nodiscard]] bool StartsWithPath(const std::string_view text, const std::string_view path) noexcept
        {
            const auto separator = [](const char character) { return character == '/' ? '\\' : character; };
            return text.size() >= path.size() &&
                   std::ranges::equal(text.substr(0, path.size()), path, {}, separator, separator);
        }

        // The hidden folder that starts the text, the game folder first; none when no folder starts it.
        [[nodiscard]] const HiddenFolder *FolderAtStart(const std::string_view text) noexcept
        {
            for (const HiddenFolder &folder : processLog.hiddenFolders)
            {
                // A drive root or an unset variable would replace far too much.
                if (folder.path.size() >= 4 && StartsWithPath(text, folder.path))
                    return &folder;
            }
            return nullptr;
        }

        // Copies the line into the buffer with the hidden folders replaced, and returns how much it wrote. It
        // allocates nothing, so a crash handler's line is hidden too. The end of a line too long for the buffer
        // is cut.
        [[nodiscard]] std::size_t HideFoldersInto(const std::string_view line, const std::span<char> buffer) noexcept
        {
            std::size_t written = 0;
            for (std::size_t at = 0; at < line.size() && written < buffer.size();)
            {
                const HiddenFolder *const folder = FolderAtStart(line.substr(at));
                const std::string_view piece = folder != nullptr ? folder->shown : line.substr(at, 1);
                const std::size_t copied = std::min(piece.size(), buffer.size() - written);
                std::copy_n(piece.data(), copied, buffer.data() + written);
                written += copied;
                at += folder != nullptr ? folder->path.size() : 1;
            }
            return written;
        }

        // "youmu-20261125-061530.log". Names carry their time, so name order is age order.
        [[nodiscard]] std::filesystem::path NewFileName()
        {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            return std::format(L"{}{:04}{:02}{:02}-{:02}{:02}{:02}.log", FilePrefix, now.wYear, now.wMonth, now.wDay,
                               now.wHour, now.wMinute, now.wSecond);
        }

        // Leaves the newest keep logs in the folder.
        void RemoveOldLogs(const std::filesystem::path &directory, const std::size_t keep)
        {
            std::vector<std::filesystem::path> logs;
            std::error_code error;
            for (std::filesystem::directory_iterator entry(directory, error), end; !error && entry != end;
                 entry.increment(error))
            {
                const std::wstring name = entry->path().filename().wstring();
                if (name.starts_with(FilePrefix) && entry->path().extension() == L".log")
                    logs.push_back(entry->path());
            }
            std::ranges::sort(logs);
            for (std::size_t index = 0; index + keep < logs.size(); ++index)
                std::filesystem::remove(logs[index], error);
        }

        // Allocates nothing: the line is built in a buffer on the stack and
        // goes out in one WriteFile.
        void WriteStamped(const std::string_view prefix, const std::string_view line) noexcept
        {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            char hidden[LineCapacity];
            std::size_t shown = HideFoldersInto(prefix, hidden);
            shown += HideFoldersInto(line, std::span<char>(hidden).subspan(shown));
            char text[LineCapacity];
            // A line longer than the buffer loses its end, never its beginning.
            const int length =
                std::snprintf(text, sizeof(text) - 2, "[%02u:%02u:%02u.%03u] %.*s", now.wHour, now.wMinute, now.wSecond,
                              now.wMilliseconds, static_cast<int>(shown), hidden);
            if (length <= 0)
                return;
            std::size_t size = std::min(static_cast<std::size_t>(length), sizeof(text) - 3);
            text[size] = '\0';
            OutputDebugStringA(text);
            OutputDebugStringA("\n");
            text[size++] = '\r';
            text[size++] = '\n';
            WriteRaw(text, size);
        }

        // Allocates nothing (the caller built the line), so it cannot fail; a line the file does not take is lost.
        void WriteLine(const std::string_view prefix, const std::string_view line, const bool toDisk) noexcept
        {
            WriteStamped(prefix, line);
            if (toDisk)
                Flush();
        }
    } // namespace

    Session::Session(const std::filesystem::path &directory, const std::uint32_t keepNewest,
                     const std::filesystem::path &gameFolder)
    {
        try
        {
            RememberHiddenFolders(gameFolder);
            std::error_code unwritable;
            std::filesystem::create_directories(directory, unwritable);
            if (unwritable)
                return; // No log file. The game runs without one.
            // The new file is one of the logs that stay.
            RemoveOldLogs(directory, keepNewest > 0 ? keepNewest - 1 : 0);
            std::filesystem::path path = directory / NewFileName();
            const HANDLE opened = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                              nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (opened == INVALID_HANDLE_VALUE)
                return;
            processLog.file.store(opened);
            file_ = std::move(path);
            processLog.currentFile = file_;
        }
        catch (...) // style-allow(catch): no memory for the folder names at start; the game runs without a log file.
        {
        }
    }

    Session::~Session()
    {
        const HANDLE opened = processLog.file.exchange(INVALID_HANDLE_VALUE);
        if (opened != INVALID_HANDLE_VALUE)
            CloseHandle(opened);
        processLog.currentFile.clear();
    }

    std::filesystem::path CurrentFile()
    {
        return processLog.currentFile;
    }

    void Write(const std::string_view line) noexcept
    {
        WriteLine({}, line, false);
    }

    void WriteNow(const std::string_view line) noexcept
    {
        WriteLine({}, line, true);
    }

    void Write(const std::string_view prefix, const std::string_view line) noexcept
    {
        WriteLine(prefix, line, false);
    }

    void WriteNow(const std::string_view prefix, const std::string_view line) noexcept
    {
        WriteLine(prefix, line, true);
    }

    void WritePlain(const std::string_view line) noexcept
    {
        WriteStamped({}, line);
    }

    void WriteRaw(const char *text, const std::size_t length) noexcept
    {
        const HANDLE opened = processLog.file.load();
        if (opened == INVALID_HANDLE_VALUE || text == nullptr)
            return;
        DWORD written = 0;
        WriteFile(opened, text, static_cast<DWORD>(length), &written, nullptr);
    }

    void Flush() noexcept
    {
        const HANDLE opened = processLog.file.load();
        if (opened != INVALID_HANDLE_VALUE)
            FlushFileBuffers(opened);
    }
} // namespace game_log
