#ifdef _DEBUG
// Must precede the C runtime headers so Debug CRT allocations retain the
// source location when they originate from malloc/calloc/realloc.
#define _CRTDBG_MAP_ALLOC
#include <cstdlib>
#include <crtdbg.h>
#endif

#include "App/YOUMUGame.h"
#include "App/GameDataPaths.h"
#include "Diagnostics/CrashDumpLog.h"
#include "Diagnostics/GameDiagnostics.h"
#include "GameLog/GameLog.h"
#include "Diagnostics/LaunchDiagnostics.h"
#include "YOUMUAssets.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "Texts/GameIdentity.h"
#include "Texts/TextCatalog.h"

#include <Windows.h>

#include <cstdlib>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <exception>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

using namespace PhantomCore;

namespace
{
    void EnableCrtMemoryLeakChecks() noexcept
    {
#ifdef _DEBUG
        // Preserve the CRT's existing diagnostics and request one automatic
        // leak dump in Visual Studio's Debug Output window at process exit.
        const int flags = _CrtSetDbgFlag(_CRTDBG_REPORT_FLAG);
        _CrtSetDbgFlag(
            flags | _CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
        _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_DEBUG);
#endif
    }

    // The C runtime's abort box and Debug assertion boxes wait for a person. A run a test started must end on its own:
    // the crash dump, the log line and the exit code report it, and the C runtime's own text goes to stderr (where a
    // checked build also reports a broken borrow). A person's run keeps the boxes.
    void ReportAbortsWithoutWindows() noexcept
    {
        static_cast<void>(_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT));
        // assert() in a windowed program opens its own box unless its message goes to stderr (the engine's and the
        // audio decoders' asserts too).
        static_cast<void>(_set_error_mode(_OUT_TO_STDERR));
#ifdef _DEBUG
        static_cast<void>(_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG));
        static_cast<void>(_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR));
        static_cast<void>(_CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG));
        static_cast<void>(_CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR));
#endif
    }

    using VersionFunction = LONG(WINAPI *)(OSVERSIONINFOW *);
    // The newest dump files that stay in <game>/Data/Crash.
    constexpr std::uint32_t KeptCrashDumps = 5;

    // What the run starts on: the build, Windows, the PC. The engine adds the
    // graphics adapter and the window, the game its options.
    void LogStart(const std::string_view initialScene, const bool smokeTest, const DiagnosticsLaunchOptions &launch)
    {
#ifdef _DEBUG
        constexpr const char *configuration = "Debug";
#elif defined(YOUMU_QA_BUILD)
        constexpr const char *configuration = "QA";
#else
        constexpr const char *configuration = "Release";
#endif
        game_log::Write(std::format("YOUMU, built {} {} ({})", __DATE__, __TIME__, configuration));

        // GetVersionEx reports the compatibility version; the kernel's own answer is the real build.
        OSVERSIONINFOW version{};
        version.dwOSVersionInfoSize = sizeof(version);
        const HMODULE kernel = GetModuleHandleW(L"ntdll.dll");
        const auto readVersion =
            kernel ? reinterpret_cast<VersionFunction>(GetProcAddress(kernel, "RtlGetVersion")) : nullptr;
        if (readVersion)
            readVersion(&version);
        MEMORYSTATUSEX memory{};
        memory.dwLength = sizeof(memory);
        GlobalMemoryStatusEx(&memory);
        SYSTEM_INFO system{};
        GetSystemInfo(&system);
        game_log::Write(std::format("windows {}.{}.{}, {} logical processors, {} MB memory", version.dwMajorVersion,
                                    version.dwMinorVersion, version.dwBuildNumber, system.dwNumberOfProcessors,
                                    memory.ullTotalPhys / (1024 * 1024)));

        game_log::Write(std::format("start: scene {}, smoke test {}, crash test {}", initialScene,
                                    smokeTest ? "yes" : "no", launch.CrashTestName()));
        // Whether this run watches, and why: the QA build always does, another build with --diagnostics=watch.
        game_log::Write(launch.watch ? std::format("mode: watch ({}): device removed data on, statistics every second, "
                                                   "main loop watched at 3 s",
                                                   launch.WatchReason())
                                     : std::string("mode: normal"));
    }

    // A normal run throws no C++ exception (Docs/Design/Principles.md); smoke runs check it. A smoke run that
    // threw ends with this code once the log lists the throws.
    constexpr int SmokeThrewExitCode = 3;

    // Smoke routes are watched; a crash test throws on purpose and is not. Normal runs create no watch.
    [[nodiscard]] bool WatchesThrows(const std::wstring_view commandLine) noexcept
    {
        const bool smoke = commandLine.find(L"--smoke-") != std::wstring_view::npos;
        return smoke && commandLine.find(L"--crash-test=") == std::wstring_view::npos;
    }

    // A return address as <module>+0x<offset>; with that build's PDB, cdb's `ln` names the function.
    std::string DescribeFrame(void *address)
    {
        HMODULE module = nullptr;
        const DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
        if (!GetModuleHandleExW(flags, static_cast<LPCWSTR>(address), &module))
            return std::format("{}", address);
        wchar_t path[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
        const std::wstring_view full(path, length);
        const auto name = full.substr(full.find_last_of(L'\\') + 1);
        char narrow[MAX_PATH]{};
        WideCharToMultiByte(CP_UTF8, 0, name.data(), static_cast<int>(name.size()), narrow, MAX_PATH - 1, nullptr,
                            nullptr);
        const auto offset = reinterpret_cast<std::uintptr_t>(address) - reinterpret_cast<std::uintptr_t>(module);
        return std::format("{}+0x{:x}", narrow, offset);
    }

    void ReportThrownExceptions(const ThrownExceptionWatch &watch)
    {
        game_log::Write(std::format("smoke run threw {} C++ exception(s); a normal run must throw none", watch.Count()));
        for (const auto &record : watch.Records())
        {
            game_log::Write(std::format("  thread {} {} what: {}", record.threadId, record.typeName.data(),
                                        record.what.data()));
            std::string frames = "    at";
            for (std::size_t i = 0; i < record.frameCount; ++i)
                frames += ' ' + DescribeFrame(record.frames[i]);
            game_log::Write(frames);
        }
    }

    // assets is null when the error is that they could not be installed.
    void ReportStartupError(const char *error, const bool showWindow, const BuiltInAssets *assets)
    {
        game_log::WriteNow(std::string("startup error: ") + error);
        // Both startup failure paths decode UTF-8 and use the shared game name.
        const int length = MultiByteToWideChar(CP_UTF8, 0, error, -1, nullptr, 0);
        std::wstring message(static_cast<std::size_t>(std::max(length, 1)), L'\0');
        if (length > 0)
            MultiByteToWideChar(CP_UTF8, 0, error, -1, message.data(), length);
        else
        {
            // Without installed assets the folder rule is applied once more; one catalog either way.
            const std::filesystem::path userAssets =
                assets ? assets->UserAssetRoot() : FindUserAssetRoot(FindExecutableDirectory());
            message = TextCatalog(userAssets / L"Languages").Get("Startup.decodeError");
        }
        OutputDebugStringW(message.c_str());
        if (showWindow)
            MessageBoxW(nullptr, message.c_str(), GameName, MB_OK | MB_ICONERROR);
    }

    // What the command line asks the game to start on.
    struct LaunchRoute
    {
        std::string initialScene;
        bool smokeTest{};
        bool rhythmDebugMode{};
    };

    [[nodiscard]] LaunchRoute RouteFor(const std::wstring_view commandLine)
    {
        const auto has = [commandLine](const std::wstring_view option)
        { return commandLine.find(option) != std::wstring_view::npos; };
        const bool basicSmokeTest = has(L"--smoke-test");
        const bool smokeLobby = has(L"--smoke-lobby");
        const bool smokeGameplay = has(L"--smoke-gameplay");
        const bool smokeEditor = has(L"--smoke-editor");
        const bool rhythmDebugMode = has(L"--rhythm-debug");
        const bool smokeRoute = smokeLobby || smokeGameplay || smokeEditor;
        LaunchRoute route{std::string(LogoSceneId), smokeRoute || basicSmokeTest, rhythmDebugMode};
        if (smokeLobby)
            route.initialScene = LobbySceneId;
        else if (smokeGameplay)
            route.initialScene = RhythmTestSceneId;
        else if (smokeEditor)
            route.initialScene = EditorSceneId;
        else if (rhythmDebugMode)
            route.initialScene = RhythmTestSceneId;
        return route;
    }

    // Dump files go to crashDirectory: <game>/Data/Crash, or under --log-dir. Without them the game runs on, like
    // it runs without a log.
    // Lends the crash dump service to the diagnostics for the run and ends that borrow when it goes. Declared after
    // the service, it goes first, so the service never ends while the diagnostics still borrow it.
    class CrashDumpLoan final
    {
      public:
        CrashDumpLoan(std::variant<CrashDumpService, std::string> &dumps, GameDiagnostics &diagnostics,
                      const std::filesystem::path &crashDirectory)
            : diagnostics_(diagnostics)
        {
            if (const std::string *const failure = std::get_if<std::string>(&dumps))
            {
                game_log::Write("crash dumps are off: " + *failure);
                return;
            }
            diagnostics.UseDumps(&std::get<CrashDumpService>(dumps));
            diagnostics.UseGpuDumpDirectory(crashDirectory);
        }
        ~CrashDumpLoan() { diagnostics_->UseDumps(nullptr); }
        CrashDumpLoan(const CrashDumpLoan &) = delete;
        CrashDumpLoan &operator=(const CrashDumpLoan &) = delete;

      private:
        // wWinMain's, declared before the service and this loan, so it outlives both.
        PhantomCore::Borrowed<GameDiagnostics> diagnostics_;
    };
}

int WINAPI wWinMain(
    _In_ HINSTANCE,
    _In_opt_ HINSTANCE,
    _In_ PWSTR,
    _In_ int)
{
    EnableCrtMemoryLeakChecks();

    // The log comes first, so every later failure has somewhere to go.
    const std::wstring_view commandLine = GetCommandLineW();
    const DiagnosticsLaunchOptions launch = ParseDiagnosticsLaunchOptions(commandLine);
    // The game folder is asked of Windows here because the log comes before the built-in assets.
    const std::filesystem::path gameFolder = FindExecutableDirectory();
    const game_log::Session log(launch.logDirectory.empty() ? GameLogDirectory(gameFolder) : launch.logDirectory,
                                game_log::KeptLogFiles, gameFolder);
    std::optional<ThrownExceptionWatch> thrown;
    if (WatchesThrows(commandLine))
        thrown.emplace();

    // One per process, owned here instead of a global: the built-in asset pack and the asset folders. Declared
    // before the game client and everything else that borrows it, so it outlives them all.
    std::string assetError;
    const std::optional<BuiltInAssets> assets = BuiltInAssets::Install(assetError);
    if (!assets)
    {
        ReportStartupError(assetError.c_str(), true, nullptr);
        return EXIT_FAILURE;
    }

    // The executable selects the requested Client route. Run owns the Win32,
    // D3D12, input, and audio lifetime around that object.
    LaunchRoute route = RouteFor(commandLine);
    const bool smokeTest = route.smokeTest;

    LogStart(route.initialScene, smokeTest, launch);
    // Tests start the game as a smoke test, a crash test or with a log folder of their own (--log-dir).
    if (smokeTest || launch.crashTest.has_value() || !launch.logDirectory.empty())
        ReportAbortsWithoutWindows();
    // A crash test asked for wrongly (several, or an unknown name) cannot check what was meant: the run reports it
    // like any other startup error and ends before the window, so no test runs.
    if (launch.crashTestError)
    {
        ReportStartupError(launch.crashTestError->c_str(), !smokeTest, &*assets);
        return EXIT_FAILURE;
    }
    // Declared before Run and destroyed after it: the engine keeps a pointer for the whole run.
    // On the heap: it holds two copies of the recent statistics, too large for wWinMain's stack. Still owned here
    // alone, for the whole run.
    const std::unique_ptr<GameDiagnostics> diagnostics = std::make_unique<GameDiagnostics>();
    // From here a crash leaves a dump file. The service tells dumpLog, and the diagnostics ask the service for
    // the dump of a stalled loop: it is declared after both, so it goes first.
    CrashDumpLog dumpLog(diagnostics->Recent());
    const std::filesystem::path crashDirectory = launch.logDirectory.empty()
                                                     ? GameCrashDirectory(assets->ExecutableDirectory())
                                                     : launch.logDirectory / L"Crash";
    std::variant<CrashDumpService, std::string> dumps =
        CrashDumpService::Start(crashDirectory, L"youmu", KeptCrashDumps, &dumpLog);
    const CrashDumpLoan dumpLoan(dumps, *diagnostics, crashDirectory);

    // Specialized hidden routes exercise catalog widgets and layered Taiko
    // assets without changing the normal executable's Logo entry point.
    try
    {
        const int exitCode = Run(std::make_unique<YOUMUGame>(*assets, smokeTest, std::move(route.initialScene),
                                                             route.rhythmDebugMode, diagnostics.get(), launch));
        game_log::WriteNow(std::format("exit code {}", exitCode));
        if (exitCode == EXIT_SUCCESS && thrown && thrown->Count() != 0)
        {
            ReportThrownExceptions(*thrown);
            return SmokeThrewExitCode;
        }
        return exitCode;
    }
    catch (const std::exception &error) // style-allow(catch): an engine start failure is shown in the start error window.
    {
        ReportStartupError(error.what(), !smokeTest, &*assets);
        return EXIT_FAILURE;
    }
}
