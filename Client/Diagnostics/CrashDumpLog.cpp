#include "Diagnostics/CrashDumpLog.h"

#include "GameLog/GameLog.h"

#include <array>
#include <cstdio>
#include <utility>
#include <source_location>
#include <span>
#include <string_view>

using namespace PhantomCore;

namespace
{
    // The log line that opens each kind of dump report.
    constexpr std::array<std::pair<CrashDumpReason, const char *>, 5> Descriptions{{
        {CrashDumpReason::UnhandledException, "crash: unhandled exception"},
        {CrashDumpReason::Terminate, "crash: std::terminate"},
        {CrashDumpReason::PureVirtualCall, "crash: pure virtual call"},
        {CrashDumpReason::InvalidParameter, "crash: the C runtime rejected an argument"},
        {CrashDumpReason::Requested, "dump requested"},
    }};
    [[nodiscard]] const char *Describe(const CrashDumpReason reason) noexcept
    {
        for (const auto &[kind, text] : Descriptions)
            if (kind == reason)
                return text;
        return "dump";
    }

    // The dump's file name without its folder, as plain characters: the folder may hold the user's name, and
    // nothing here may allocate.
    void CopyFileName(const wchar_t *path, char *name, const std::size_t capacity) noexcept
    {
        const wchar_t *start = path;
        for (const wchar_t *at = path; at != nullptr && *at != 0; ++at)
        {
            if (*at == L'\\' || *at == L'/')
                start = at + 1;
        }
        std::size_t length = 0;
        for (; start != nullptr && start[length] != 0 && length + 1 < capacity; ++length)
            name[length] = start[length] < 128 ? static_cast<char>(start[length]) : '?';
        name[length] = '\0';
    }

    // This file as the build names it, below the folder the sources were compiled from.
    constexpr std::string_view ThisSourceFile = "Client\\Diagnostics\\CrashDumpLog.cpp";

    // Copies the text into the buffer without the build's source folder, so a source file reads relative to the
    // repository (Client\..., Dependencies\PhantomCore\...) and the building PC's folders stay out of the log.
    // Returns how much it wrote; allocates nothing. The end of a text too long for the buffer is cut.
    [[nodiscard]] std::size_t WithoutSourceRoot(const std::string_view text, const std::span<char> buffer) noexcept
    {
        const std::string_view root = BuildSourceRoot();
        std::size_t written = 0;
        for (std::size_t at = 0; at < text.size() && written < buffer.size();)
        {
            if (!root.empty() && text.substr(at).starts_with(root))
            {
                at += root.size();
                continue;
            }
            buffer[written++] = text[at++];
        }
        return written;
    }

    // What ended the process as the code that ended it noted it, one log line per line: a broken borrow names the
    // object and where each borrow was made. Lines past the buffer are cut.
    void WriteCause(const char *cause) noexcept
    {
        std::string_view rest(cause);
        const char *prefix = "crash cause: ";
        while (!rest.empty())
        {
            const std::size_t end = rest.find('\n');
            char relative[512];
            const std::size_t size = WithoutSourceRoot(rest.substr(0, end), relative);
            char line[512];
            const int length =
                std::snprintf(line, sizeof(line), "%s%.*s", prefix, static_cast<int>(size), relative);
            if (length > 0)
                game_log::WritePlain(
                    std::string_view(line, std::min(static_cast<std::size_t>(length), sizeof(line) - 1)));
            prefix = "";
            rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
        }
    }
} // namespace

std::string_view BuildSourceRoot() noexcept
{
    const std::string_view here = std::source_location::current().file_name();
    if (!here.ends_with(ThisSourceFile))
        return {};
    return here.substr(0, here.size() - ThisSourceFile.size());
}

void CrashDumpLog::OnCrashDump(const CrashDumpReport &report) noexcept
{
    char name[96];
    CopyFileName(report.dumpPath, name, sizeof(name));
    char line[256];
    const int length = std::snprintf(line, sizeof(line), "%s, code 0x%08X at 0x%llX, thread %u, dump %s%s",
                                     Describe(report.reason), report.exceptionCode.value_or(0),
                                     static_cast<unsigned long long>(report.exceptionAddress.value_or(0)),
                                     report.threadId,
                                     report.dumpWritten ? "written: " : "not written", report.dumpWritten ? name : "");
    if (length > 0)
        game_log::WritePlain(std::string_view(line, std::min(static_cast<std::size_t>(length), sizeof(line) - 1)));
    if (report.cause != nullptr)
        WriteCause(report.cause);
    // A stall has already written its statistics; a crash has not.
    if (report.reason != CrashDumpReason::Requested)
        recent_->WriteToLog();
    game_log::Flush();
}
