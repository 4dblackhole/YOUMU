#include "TestSupport.h"
#include "TestCases.h"
#include "Contract/ContractFailure.h"
#include <array>
#include <string>

namespace tests
{
    void TestContractReport()
    {
        const auto where = std::source_location::current();
        std::array<char, ContractReportCapacity> buffer{};
        const auto length = WriteContractReport("a page of 1..100 records", where, buffer);
        const std::string report(buffer.data(), length);
        const std::string expected = "contract failed: a page of 1..100 records at " + std::string(where.file_name()) + "(" +
                                     std::to_string(where.line()) + ") in " + where.function_name();
        Require(report == expected, "The report names the broken precondition, its file, line and function.");

        // A report longer than the buffer keeps its beginning and stops at the buffer's end.
        std::array<char, 24> small{};
        const auto cut = WriteContractReport(std::string(100, 'x'), where, small);
        Require(cut == small.size() && std::string(small.data(), cut) == "contract failed: xxxxxxx",
                "A long report is cut to the buffer.");
        Require(WriteContractReport("what", where, std::span<char>{}) == 0, "An empty buffer takes nothing.");
    }
} // namespace tests
