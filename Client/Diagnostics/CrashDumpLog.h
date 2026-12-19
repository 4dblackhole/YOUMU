#pragma once

#include "Diagnostics/RecentStatistics.h"
#include "PhantomCore.h"

// The folder this build's sources were compiled from, with its trailing separator, as the compiler wrote it in
// source locations (a broken borrow's report names them); empty when it wrote relative paths. Crash cause lines
// show the source files below it relative to it.
[[nodiscard]] std::string_view BuildSourceRoot() noexcept;

// What the game writes when the dump service has written a dump: one line
// with the reason and the dump's file name, and after a crash the last two
// minutes of statistics.
//
// wWinMain owns one and gives it to the dump service, which it must outlive.
// It only reads the statistics (reading takes their lock); they belong to GameDiagnostics.
class CrashDumpLog final : public PhantomCore::ICrashDumpObserver
{
  public:
    explicit CrashDumpLog(RecentStatistics &recent) noexcept : recent_(recent) {}

    // From the dump service's thread, possibly in a process that is about to die: nothing here allocates.
    void OnCrashDump(const PhantomCore::CrashDumpReport &report) noexcept override;

  private:
    PhantomCore::Borrowed<RecentStatistics> recent_;
};
