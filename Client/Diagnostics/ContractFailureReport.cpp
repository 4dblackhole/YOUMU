#include "Contract/ContractFailure.h"
#include "PhantomCore.h"
#include <Windows.h>
#include <algorithm>
#include <cstdio>

// The game's record of a broken contract, made without allocating: stderr and the debugger now, and the engine's
// crash cause, which the dump that std::terminate then writes carries as its comment and the log as its
// "crash cause:" line (CrashDumpLog, the same path as a broken borrow).
void ReportContractFailure(const std::string_view report) noexcept
{
    char line[ContractReportCapacity + 2];
    const std::size_t length = std::min(report.size(), ContractReportCapacity);
    std::copy_n(report.data(), length, line);
    line[length] = '\n';
    line[length + 1] = '\0';
    static_cast<void>(std::fwrite(line, 1, length + 1, stderr));
    static_cast<void>(std::fflush(stderr));
    OutputDebugStringA(line);
    PhantomCore::NoteCrashCause(report);
}
