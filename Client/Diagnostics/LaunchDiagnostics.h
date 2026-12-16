#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// Command-line switches for the records the game leaves. The crash tests make
// it fail on purpose, so the records can be checked: they are for tests and
// for trying the feature by hand. Nothing in the options or the settings file
// sets any of these.
struct DiagnosticsLaunchOptions
{
    // --log-dir=<folder> (quotes allowed): where the log goes instead of
    // <game>/Data/Logs, so a test never writes into a player's folder. Dump
    // files then go to <folder>/Crash instead of <game>/Data/Crash.
    std::filesystem::path logDirectory;
    // --crash-test=<name>: one run fails one way, so a run takes one name.
    enum class CrashTest
    {
        // device: the engine removes the graphics device after a few
        // seconds' worth of frames.
        RemoveGraphicsDevice,
        // gpu-hang: the engine draws one frame the GPU never finishes.
        // Windows resets the graphics driver about two seconds later: the
        // screen goes dark for a moment and other programs may lose their
        // graphics devices. It is the only way to see a real GPU crash dump
        // on purpose, and nothing but a person typing the switch runs it.
        HangGraphicsDevice,
        // stall: one Update sleeps past a shortened stall limit.
        StallMainLoop,
        // exception: one Update throws. The engine catches it and ends the
        // run as a fatal error (log, error dialog, exit code 1).
        ThrowException,
        // crash: one Update reads through a null pointer the way a real bug
        // would. Nothing catches it: the dump service writes its file and
        // Windows ends the process.
        Crash,
        // borrow: one Update destroys an object while a Borrowed still points
        // at it. A build that checks borrows (Debug, QA) stops there: the dump
        // and the log name the object and where it was borrowed. Other builds
        // refuse the switch as a startup error.
        BrokenBorrow,
        // contract: one Update calls FailContract as code that found its
        // precondition broken does. Every build stops there: the dump and the
        // log carry the report with its source file and line.
        BrokenContract,
    };
    std::optional<CrashTest> crashTest;
    // Why the command line's crash test cannot run: --crash-test= given more
    // than once (the same name twice too, most likely a slip) or with a name
    // that is none of the above. crashTest is then empty, and the game reports
    // this as a startup error and ends before any test runs.
    std::optional<std::string> crashTestError;
    // The watch mode, for this run only and without a change to Option.ini.
    // Device removed data is on and every second of statistics goes to the
    // log as it comes. The QA build (YOUMU_QA_BUILD), the one testers start,
    // always runs in it; another build only with --diagnostics=watch.
    bool watch{};
    // Whether the command line asked for the watch mode with --diagnostics=watch.
    bool watchAsked{};
    // --stress=cycle | --stress=editor with --stress-seconds=<n> (default 600): a hidden test route that repeats one
    // routine fast and then quits. cycle goes song select -> play -> result -> song select; editor adds, undoes and
    // redoes notes and re-enters the editor. Pair it with --diagnostics=watch to log every second. A normal run
    // never takes this route, so it has none.
    struct StressRun
    {
        enum class Routine
        {
            Cycle,
            Editor,
        };
        Routine routine{};
        double seconds{600.0};
        // --stress-screenshots: also asks for an F12 screenshot on every Update, past the engine's limit, while the
        // routine runs (gameplay included). Each file it saves in the run's Data/Screenshots is removed once saved.
        bool screenshots{};
    };
    std::optional<StressRun> stress;

    [[nodiscard]] const char *CrashTestName() const noexcept;
    // "watch" or "normal", for the log.
    [[nodiscard]] const char *ModeName() const noexcept { return watch ? "watch" : "normal"; }
    // Why a watch mode run watches, for the log: "--diagnostics=watch" or "QA build".
    [[nodiscard]] const char *WatchReason() const noexcept { return watchAsked ? "--diagnostics=watch" : "QA build"; }
};

[[nodiscard]] DiagnosticsLaunchOptions ParseDiagnosticsLaunchOptions(std::wstring_view commandLine);
