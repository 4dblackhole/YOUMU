#pragma once
#include <string>
#include <string_view>

namespace tests
{
    // A call a caller must not make ends the process through FailContract, so a test checks it in a second run of
    // this program: `--contract-test=<case>` makes that call (BreakContract), and the test reads the run's exit code
    // and its stderr.
    struct ContractRun
    {
        unsigned long exitCode{};
        std::string report;
    };
    [[nodiscard]] ContractRun RunContractCase(std::string_view name);
    // Requires the case to end through FailContract: std::terminate's exit code 3 and the report line naming `what`.
    void RequireContractFailure(std::string_view name, std::string_view what);
    // Makes the call of the named case; returns false for an unknown name. The call does not return.
    bool BreakContract(std::string_view name);

    // The cases, each in the file of the code it calls.
    void BreakMissingLaneBinding();
    void BreakSplitLaneAction();
    void BreakNonFiniteMeasureLine();
} // namespace tests
