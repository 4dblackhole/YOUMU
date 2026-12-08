#pragma once

// Windows.h must not define min and max over the standard library's (every runner but the logic tests sets this).
#ifndef NOMINMAX
#define NOMINMAX
#endif
// Nor the RPC headers' macros (such as small) over a test's own names.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <crtdbg.h>

#include <cstdlib>

// A failing test reports on stderr and through its exit code; it never waits on a window. Without this an abort (a
// Debug build's broken borrow, std::terminate) asks Windows Error Reporting, a Debug assertion opens a box, and the run
// stops until someone closes it. Every test runner calls it first in main (the engine's tests do the same).
inline void ReportTestFailuresWithoutWindows() noexcept
{
    static_cast<void>(SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX));
    static_cast<void>(_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT));
    // Debug builds only; the macros are empty in Release.
    static_cast<void>(_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE));
    static_cast<void>(_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR));
    static_cast<void>(_CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE));
    static_cast<void>(_CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR));
}
