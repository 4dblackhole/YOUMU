#include "ContractCases.h"
#include "../../TestFailureReporting.h"
#include "TestSupport.h"
#include <array>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <utility>

namespace tests
{
    namespace
    {
        constexpr unsigned long AbortExitCode = 3;
        // The program's own path, which the second run starts.
        std::filesystem::path ThisProgram()
        {
            std::wstring path(MAX_PATH, L'\0');
            for (;;)
            {
                const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
                if (length == 0)
                    throw std::runtime_error("The test program's path could not be read.");
                if (length < path.size())
                    return path.substr(0, length);
                path.resize(path.size() * 2);
            }
        }
    } // namespace

    ContractRun RunContractCase(const std::string_view name)
    {
        const auto reportPath =
            std::filesystem::temp_directory_path() /
            ("youmu-contract-" + std::to_string(GetCurrentProcessId()) + "-" + std::string(name) + ".txt");
        SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        const HANDLE report = CreateFileW(reportPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inheritable,
                                          CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (report == INVALID_HANDLE_VALUE)
            throw std::runtime_error("The contract case's report file could not be created.");
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        startup.hStdOutput = report;
        startup.hStdError = report;
        std::wstring command =
            L"\"" + ThisProgram().wstring() + L"\" --contract-test=" + std::wstring(name.begin(), name.end());
        PROCESS_INFORMATION process{};
        const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                            nullptr, &startup, &process);
        CloseHandle(report);
        if (!started)
            throw std::runtime_error("The contract case's run could not start.");
        WaitForSingleObject(process.hProcess, INFINITE);
        ContractRun run;
        GetExitCodeProcess(process.hProcess, &run.exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        {
            std::ifstream file(reportPath, std::ios::binary);
            run.report.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        }
        std::error_code ignored;
        std::filesystem::remove(reportPath, ignored);
        return run;
    }

    void RequireContractFailure(const std::string_view name, const std::string_view what)
    {
        const auto run = RunContractCase(name);
        Require(run.exitCode == AbortExitCode,
                std::string(name) + ": exit code " + std::to_string(run.exitCode) + ", expected 3.");
        Require(run.report.find("contract failed: " + std::string(what)) != std::string::npos,
                std::string(name) + ": no contract report line: " + run.report);
    }

    bool BreakContract(const std::string_view name)
    {
        static const std::array<std::pair<std::string_view, void (*)()>, 3> cases{{
            {"missing-lane", BreakMissingLaneBinding},
            {"split-lane-action", BreakSplitLaneAction},
            {"non-finite-measure-line", BreakNonFiniteMeasureLine},
        }};
        for (const auto &[caseName, run] : cases)
            if (caseName == name)
            {
                run();
                return true;
            }
        return false;
    }
} // namespace tests
