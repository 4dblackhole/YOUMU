#pragma once
// A broken contract: a caller broke the precondition of the code it called, which only a bug in this program does.
// Such a failure is not reported as a value (an expected failure is) and not thrown: FailContract records it and ends
// the process at once, so the stack at the bug is what the crash dump shows.
//
// This folder is self-contained so that it can become a static library unchanged: it includes the standard library
// only, and everything it declares is here. Include it from .cpp files; a header whose inline body calls FailContract may
// include it too (a test runner then needs /IYOUMU.Diagnostics).
#include <charconv>
#include <cstddef>
#include <exception>
#include <source_location>
#include <span>
#include <string_view>

// The longest report FailContract hands over; a longer one is cut at the end.
inline constexpr std::size_t ContractReportCapacity = 1024;

// Supplied once by every program that links code calling FailContract (a program without one fails to link): records
// the report where that program keeps such records, then returns. FailContract calls it once, right before
// std::terminate, possibly with the program in a bad state: it must not throw and should not allocate.
// The game: Client/Diagnostics/ContractFailureReport.cpp. The logic tests: Tests/Rhythm/Submodules.
void ReportContractFailure(std::string_view report) noexcept;

// "contract failed: <what> at <file>(<line>) in <function>" in `buffer`, cut to its size. Returns how many characters it
// wrote; allocates nothing.
[[nodiscard]] inline std::size_t WriteContractReport(const std::string_view what, const std::source_location &where,
                                                     const std::span<char> buffer) noexcept
{
    std::size_t written = 0;
    const auto append = [&](const std::string_view text) noexcept {
        const std::size_t count = text.size() < buffer.size() - written ? text.size() : buffer.size() - written;
        text.copy(buffer.data() + written, count);
        written += count;
    };
    char line[16]{};
    const auto [end, error] = std::to_chars(line, line + sizeof(line), where.line());
    append("contract failed: ");
    append(what);
    append(" at ");
    append(where.file_name());
    append("(");
    append(error == std::errc{} ? std::string_view(line, static_cast<std::size_t>(end - line)) : "?");
    append(") in ");
    append(where.function_name());
    return written;
}

// Ends the process for a broken contract: `what` says which precondition broke (plain text, no secrets or user paths).
// The report goes to the program's ReportContractFailure, then std::terminate runs the program's terminate handling
// (the game: a crash dump and its log lines).
[[noreturn]] inline void FailContract(const std::string_view what,
                                      const std::source_location where = std::source_location::current()) noexcept
{
    char report[ContractReportCapacity];
    const std::size_t length = WriteContractReport(what, where, report);
    ReportContractFailure(std::string_view(report, length));
    std::terminate();
}
