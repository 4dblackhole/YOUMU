#include "Diagnostics/LaunchDiagnostics.h"
#include "PhantomCore.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <string>

namespace
{
    constexpr std::wstring_view LogDirectorySwitch = L"--log-dir=";
    constexpr std::wstring_view CrashTestSwitch = L"--crash-test=";

#if defined(YOUMU_QA_BUILD)
    // The testers' build: it always runs in the watch mode, so it needs no launcher.
    constexpr bool QaBuild = true;
#else
    constexpr bool QaBuild = false;
#endif

    using CrashTest = DiagnosticsLaunchOptions::CrashTest;
    // The name after --crash-test=, which is also the log's name for the test. Each name is a literal, so data()
    // ends with a null.
    struct NamedCrashTest
    {
        CrashTest test;
        std::string_view name;
    };
    constexpr auto CrashTests = std::to_array<NamedCrashTest>({
        {CrashTest::RemoveGraphicsDevice, "device"},
        {CrashTest::HangGraphicsDevice, "gpu-hang"},
        {CrashTest::StallMainLoop, "stall"},
        {CrashTest::ThrowException, "exception"},
        {CrashTest::Crash, "crash"},
        {CrashTest::BrokenBorrow, "borrow"},
        {CrashTest::BrokenContract, "contract"},
    });
    constexpr std::string_view CrashTestNames = "device, gpu-hang, stall, exception, crash, borrow or contract";

    // The text after the switch: up to the closing quote when it starts with
    // one, otherwise up to the next space.
    [[nodiscard]] std::wstring_view SwitchValue(const std::wstring_view commandLine, const std::wstring_view name)
    {
        const std::size_t at = commandLine.find(name);
        if (at == std::wstring_view::npos)
            return {};
        std::wstring_view value = commandLine.substr(at + name.size());
        const bool quoted = !value.empty() && value.front() == L'"';
        if (quoted)
            value.remove_prefix(1);
        return value.substr(0, value.find(quoted ? L'"' : L' '));
    }

    // ASCII stays, anything else becomes '?': enough for a number or a name the switches know.
    [[nodiscard]] std::string Narrow(const std::wstring_view text)
    {
        constexpr wchar_t FirstNonAscii = 0x80;
        std::string narrow;
        for (const wchar_t c : text)
            narrow.push_back(c < FirstNonAscii ? static_cast<char>(c) : '?');
        return narrow;
    }

    // --stress-seconds=<n>: a positive number, or the default.
    [[nodiscard]] double ParseStressSeconds(const std::wstring_view commandLine, const double fallback)
    {
        double parsed{};
        const std::string narrow = Narrow(SwitchValue(commandLine, L"--stress-seconds="));
        const auto [end, error] = std::from_chars(narrow.data(), narrow.data() + narrow.size(), parsed);
        const bool valid = error == std::errc{} && end == narrow.data() + narrow.size();
        return valid && parsed > 0 ? parsed : fallback;
    }

    [[nodiscard]] std::optional<DiagnosticsLaunchOptions::StressRun> ParseStressRun(const std::wstring_view commandLine)
    {
        using Routine = DiagnosticsLaunchOptions::StressRun::Routine;
        const auto stress = SwitchValue(commandLine, L"--stress=");
        std::optional<Routine> routine;
        if (stress == L"cycle")
            routine = Routine::Cycle;
        else if (stress == L"editor")
            routine = Routine::Editor;
        if (!routine)
            return std::nullopt;
        DiagnosticsLaunchOptions::StressRun run{*routine};
        run.seconds = ParseStressSeconds(commandLine, run.seconds);
        run.screenshots = commandLine.find(L"--stress-screenshots") != std::wstring_view::npos;
        return run;
    }

    [[nodiscard]] std::size_t SwitchCount(const std::wstring_view commandLine, const std::wstring_view name)
    {
        std::size_t count = 0;
        for (std::size_t at = commandLine.find(name); at != std::wstring_view::npos;
             at = commandLine.find(name, at + name.size()))
            ++count;
        return count;
    }

    // The test --crash-test=<name> asks for; none when the name is no crash test's (or the switch is absent).
    [[nodiscard]] std::optional<CrashTest> CrashTestNamed(const std::wstring_view commandLine)
    {
        const std::string name = Narrow(SwitchValue(commandLine, CrashTestSwitch));
        const auto named = std::ranges::find(CrashTests, std::string_view(name), &NamedCrashTest::name);
        return named == CrashTests.end() ? std::nullopt : std::optional<CrashTest>(named->test);
    }

    // A run fails one way only. Several --crash-test= switches, the same name twice included (most likely a slip
    // on the command line), and an unknown name are errors; the game runs none of the tests then.
    [[nodiscard]] std::optional<std::string> CrashTestError(const std::wstring_view commandLine)
    {
        const std::size_t given = SwitchCount(commandLine, CrashTestSwitch);
        if (given > 1)
            return std::format("--crash-test= was given {} times; a run takes one crash test: {}", given,
                               CrashTestNames);
        const std::optional<CrashTest> named = CrashTestNamed(commandLine);
        // A build without borrow checks runs on past a broken borrow, so the test could only pass unseen.
        if (named == CrashTest::BrokenBorrow && PHANTOMCORE_CHECK_BORROWS == 0)
            return "--crash-test=borrow needs a build that checks borrows (Debug or QA)";
        if (given == 0 || named)
            return std::nullopt;
        return std::format("--crash-test={} is not a crash test; a run takes one of {}",
                           Narrow(SwitchValue(commandLine, CrashTestSwitch)), CrashTestNames);
    }
} // namespace

DiagnosticsLaunchOptions ParseDiagnosticsLaunchOptions(const std::wstring_view commandLine)
{
    DiagnosticsLaunchOptions options;
    options.logDirectory = SwitchValue(commandLine, LogDirectorySwitch);
    options.crashTestError = CrashTestError(commandLine);
    if (!options.crashTestError)
        options.crashTest = CrashTestNamed(commandLine);
    options.watchAsked = commandLine.find(L"--diagnostics=watch") != std::wstring_view::npos;
    options.watch = options.watchAsked || QaBuild;
    options.stress = ParseStressRun(commandLine);
    return options;
}

const char *DiagnosticsLaunchOptions::CrashTestName() const noexcept
{
    if (!crashTest)
        return "none";
    return std::ranges::find(CrashTests, *crashTest, &NamedCrashTest::test)->name.data();
}
