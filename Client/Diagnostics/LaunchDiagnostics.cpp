#include "Diagnostics/LaunchDiagnostics.h"
#include <charconv>
#include <string>

namespace
{
    constexpr std::wstring_view LogDirectorySwitch = L"--log-dir=";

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

    // --stress-seconds=<n>: a positive number, or the default.
    [[nodiscard]] double ParseStressSeconds(const std::wstring_view commandLine, const double fallback)
    {
        const auto seconds = SwitchValue(commandLine, L"--stress-seconds=");
        double parsed{};
        std::string narrow;
        for (const wchar_t c : seconds)
            narrow.push_back(c < 128 ? static_cast<char>(c) : '?');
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
        return run;
    }
} // namespace

DiagnosticsLaunchOptions ParseDiagnosticsLaunchOptions(const std::wstring_view commandLine)
{
    DiagnosticsLaunchOptions options;
    options.logDirectory = SwitchValue(commandLine, LogDirectorySwitch);
    options.removeGraphicsDevice = commandLine.find(L"--crash-test=device") != std::wstring_view::npos;
    options.hangGraphicsDevice = commandLine.find(L"--crash-test=gpu-hang") != std::wstring_view::npos;
    options.stallMainLoop = commandLine.find(L"--crash-test=stall") != std::wstring_view::npos;
    options.throwException = commandLine.find(L"--crash-test=exception") != std::wstring_view::npos;
    options.crash = commandLine.find(L"--crash-test=crash") != std::wstring_view::npos;
    options.watch = commandLine.find(L"--diagnostics=watch") != std::wstring_view::npos;
    options.stress = ParseStressRun(commandLine);
    return options;
}

const char *DiagnosticsLaunchOptions::CrashTestName() const noexcept
{
    if (removeGraphicsDevice)
        return "device";
    if (hangGraphicsDevice)
        return "gpu-hang";
    if (stallMainLoop)
        return "stall";
    if (throwException)
        return "exception";
    return crash ? "crash" : "none";
}
