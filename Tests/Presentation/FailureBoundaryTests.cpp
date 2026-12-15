#include "YOUMUAssets.h"
#include "Parsing/Submodules/ParserSupport.h"

#include <cstdio>
#include <cstdlib>
#include <new>
#include <sal.h>
#include <stdexcept>
#include "../TestFailureReporting.h"

namespace
{
// Only this single-threaded test executable replaces allocation. No asset pack is linked.
// Kept at namespace scope on purpose: the replaced operator new below is a free function the runtime calls, so it
// can reach no object a test owns.
int allocationBudget = -1;
int deniedAllocations = 0;

class FailAllocationsAfter final
{
  public:
    explicit FailAllocationsAfter(int allowed) noexcept
    {
        deniedAllocations = 0;
        allocationBudget = allowed;
    }
    ~FailAllocationsAfter() { allocationBudget = -1; }
    FailAllocationsAfter(const FailAllocationsAfter &) = delete;
    FailAllocationsAfter &operator=(const FailAllocationsAfter &) = delete;
};

void Require(bool condition, const char *message)
{
    if (!condition) throw std::runtime_error(message);
}

void TestNumericParsingAllocatesNothing()
{
    const std::string number = "120." + std::string(64, '0');
    std::optional<double> parsed;
    {
        FailAllocationsAfter failure{0};
        parsed = ParseDouble(number);
    }
    Require(parsed == 120.0 && deniedAllocations == 0,
            "The noexcept numeric parser must read a field without allocating.");

    // The stack copy holds the longest field; one character more is not a number, and the next field still reads.
    const std::string longest = "1." + std::string(MaximumNumberFieldLength - 2, '0');
    const std::string tooLong = longest + "0";
    Require(ParseDouble(longest) == 1.0 && !ParseDouble(tooLong) && ParseDouble(" -2.5 ") == -2.5,
            "A numeric field must read up to its length limit and stop being a number past it.");
}

void TestAssetErrorAllocationFailure()
{
    std::string error;
    Require(!BuiltInAssets::Install(error).has_value() && error.size() > 15,
            "The resource-free test must report missing assets before accessing the user's cache.");
    error.clear();
    error.shrink_to_fit();
    bool installed{};
    {
        // Deny C++ allocations while the missing-resource error is reported.
        FailAllocationsAfter failure{0};
        installed = BuiltInAssets::Install(error).has_value();
    }
    Require(!installed && deniedAllocations != 0 && error.empty(),
            "An allocation failure while storing an asset error must return nothing with empty text.");
}
} // namespace

_Ret_notnull_ _Post_writable_byte_size_(size) void *operator new(std::size_t size)
{
    if (allocationBudget == 0)
    {
        ++deniedAllocations;
        throw std::bad_alloc{};
    }
    if (allocationBudget > 0) --allocationBudget;
    if (void *memory = std::malloc(size == 0 ? 1 : size)) return memory;
    throw std::bad_alloc{};
}
_Ret_notnull_ _Post_writable_byte_size_(size) void *operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete[](void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void *memory, std::size_t) noexcept { std::free(memory); }

int main()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        TestNumericParsingAllocatesNothing();
        TestAssetErrorAllocationFailure();
        std::puts("Failure boundaries passed: numeric parsing and asset error reporting survive allocation failure.");
        return EXIT_SUCCESS;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "Failure boundary test: %s\n", error.what());
        return EXIT_FAILURE;
    }
    catch (...)
    {
        std::fputs("Failure boundary test: unknown exception\n", stderr);
        return EXIT_FAILURE;
    }
}
