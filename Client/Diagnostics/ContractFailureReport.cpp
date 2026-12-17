#include "Contract/ContractFailure.h"
#include "PhantomCore.h"

// The game's record of a broken contract: the engine's report for a program with a crash dump service (stderr, the
// debugger and the crash cause, which the dump std::terminate then writes carries as its comment and the log as its
// "crash cause:" line through CrashDumpLog). A broken borrow takes the same path.
void ReportContractFailure(const std::string_view report) noexcept
{
    PhantomCore::ReportContractFailureToCrashDump(report);
}
