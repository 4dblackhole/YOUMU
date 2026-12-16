#include "AssetPack.h"
#include "Contract/ContractFailure.h"
#include "YOUMUAssets.h"
#include "Parsing/Submodules/ParserSupport.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <sal.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include "../TestFailureReporting.h"

// This test never breaks a contract; the program only needs the report function YOUMU.Assets links against.
void ReportContractFailure(const std::string_view report) noexcept
{
    static_cast<void>(std::fprintf(stderr, "%.*s\n", static_cast<int>(report.size()), report.data()));
}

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
    // The reason is built inside Install, so the denied allocation is the failure it reports: its short text fits the
    // string without allocating (nothing to say if even that did not).
    const bool textIsAllowed = error.empty() || error == "bad allocation";
    Require(!installed && deniedAllocations != 0 && textIsAllowed,
            "An allocation failure while reporting an asset error must return nothing, with no text or the allocation failure's.");
}

// Writes a pack the way GenerateAssetPack.ps1 lays it out, so a test can break one field at a time.
class PackWriter final
{
  public:
    PackWriter &Magic(std::string_view text) { return Text(text); }
    PackWriter &U32(std::uint32_t value) { return Integer(value, 4); }
    PackWriter &U64(std::uint64_t value) { return Integer(value, 8); }
    PackWriter &Text(std::string_view text)
    {
        for (const char c : text) bytes_.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
        return *this;
    }
    PackWriter &Entry(std::string_view path, std::uint64_t offset, std::uint64_t size)
    {
        return U32(static_cast<std::uint32_t>(path.size())).Text(path).U64(offset).U64(size);
    }
    PackWriter &Raw(std::uint8_t value)
    {
        bytes_.push_back(static_cast<std::byte>(value));
        return *this;
    }
    [[nodiscard]] const std::vector<std::byte> &Bytes() const { return bytes_; }

  private:
    PackWriter &Integer(std::uint64_t value, int count)
    {
        for (int index = 0; index < count; ++index) bytes_.push_back(static_cast<std::byte>((value >> (index * 8)) & 0xFF));
        return *this;
    }
    std::vector<std::byte> bytes_;
};

constexpr std::string_view PackSignature = "FDRPAK01";

// The error text of a pack that must not parse, or "" when it parsed (the caller's Require then fails).
std::string ParseFailure(const PackWriter &pack)
{
    const AssetResult<std::vector<AssetPackEntry>> parsed = ParseAssetPack(pack.Bytes());
    return parsed.value ? std::string{} : parsed.error;
}

void RequireFailure(const PackWriter &pack, std::string_view expected, const char *message)
{
    Require(ParseFailure(pack) == expected, message);
}

void TestAssetPackParsing()
{
    // The pack's 4 data bytes sit after the header; both entries lie inside it.
    PackWriter good;
    good.Magic(PackSignature).U32(1).U32(2).Entry("assets/a.png", 0, 3).Entry("assets/sub/b.ttf", 3, 1).Raw(1).Raw(2).Raw(3).Raw(4);
    const AssetResult<std::vector<AssetPackEntry>> parsed = ParseAssetPack(good.Bytes());
    Require(parsed.value && parsed.error.empty() && parsed.value->size() == 2, "A well-formed pack must parse into its entries.");
    Require((*parsed.value)[1].relativePath == std::filesystem::path(L"assets/sub/b.ttf") && (*parsed.value)[1].offset == 3 &&
                (*parsed.value)[1].size == 1,
            "A parsed entry must keep its path, offset and size.");

    // Each damaged field is a value, and a good pack parses again right after the damaged ones.
    RequireFailure(PackWriter{}.Magic("FDRPAK02"), "The built-in asset pack has an invalid signature.", "A wrong signature must be reported.");
    RequireFailure(PackWriter{}.Magic("FDR"), "The built-in asset pack has an invalid signature.", "A pack shorter than its signature must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature), "The built-in asset pack header is truncated.", "A pack that ends after its signature must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(2).U32(1), "The built-in asset pack version is unsupported.", "An unknown version must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1), "The built-in asset pack header is truncated.", "A pack that ends before its entry count must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(0), "The built-in asset pack entry count is invalid.", "An empty pack must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(16'385), "The built-in asset pack entry count is invalid.", "Too many entries must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(1), "The built-in asset pack header is truncated.", "A pack that ends before its first entry must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(1).U32(0), "The built-in asset pack path is invalid.", "An empty path must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(1).U32(40).Text("short"), "The built-in asset pack path is invalid.", "A path longer than the pack must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(1).U32(2).Raw(0xC3).Raw(0x28).U64(0).U64(0),
                   "The built-in asset pack contains an invalid UTF-8 path.", "A path that is not UTF-8 must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(1).Entry("C:/x.png", 0, 0), "A built-in asset path must be relative.", "An absolute path must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(1).Entry("assets/../x.png", 0, 0), "A built-in asset path escapes its asset root.", "A path that leaves the root must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(1).U32(1).Text("a").U64(0), "The built-in asset pack header is truncated.", "A pack that ends inside an entry must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(1).Entry("a.png", 0, 1'000), "The built-in asset pack data range is invalid.", "A range past the end of the pack must be reported.");
    RequireFailure(PackWriter{}.Magic(PackSignature).U32(1).U32(1).Entry("a.png", 1'000'000, 0), "The built-in asset pack data range is invalid.", "An offset past the end of the pack must be reported.");
    Require(ParseAssetPack(good.Bytes()).value.has_value(), "A good pack must parse after damaged ones.");

    Require(!FindAssetPathProblem(L"assets/skins/a.png") && !FindAssetPathProblem(L"a.png"), "A relative path inside the root has no problem.");
    for (const wchar_t *bad : {L"", L"/a.png", L"./a.png", L"a/../b"})
        Require(FindAssetPathProblem(bad).has_value(), "Empty, rooted, \".\" and \"..\" paths are problems.");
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
        TestAssetPackParsing();
        std::puts("Failure boundaries passed: numeric parsing and asset error reporting survive allocation failure; a damaged asset pack is reported as a value.");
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
