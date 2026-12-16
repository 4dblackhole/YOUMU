#include "Contract/ContractFailure.h"
#include <cstdio>

// The logic tests' record of a broken contract: one stderr line before FailContract ends the run.
void ReportContractFailure(const std::string_view report) noexcept
{
    static_cast<void>(std::fprintf(stderr, "%.*s\n", static_cast<int>(report.size()), report.data()));
    static_cast<void>(std::fflush(stderr));
}
