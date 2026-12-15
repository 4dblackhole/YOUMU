#pragma once

#include "PhantomCore.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

// One second of the run, as the engine's performance sample and the process
// itself report it.
struct StatisticsSample
{
    std::uint32_t second{}; // since the engine started
    std::uint32_t framesPerSecond{};
    std::uint32_t updatesPerSecond{};
    std::uint32_t drawCalls{};
    std::uint32_t peakDrawCalls{};
    // The longest single pass of the main loop in that second, in microseconds.
    std::uint32_t longestLoopMicroseconds{};
    std::uint32_t graphicsMemoryMb{};
    std::uint32_t graphicsBudgetMb{};
    std::uint32_t processMemoryMb{};
    std::uint32_t handles{};
    // The most descriptor heap changes in one frame of that second, and the texture heap at its end: blocks of 64
    // descriptors and render-target descriptors in use, each against its capacity.
    std::uint32_t peakHeapChanges{};
    std::uint32_t descriptorBlocks{};
    std::uint32_t descriptorBlockCapacity{};
    std::uint32_t renderTargetDescriptors{};
    std::uint32_t renderTargetDescriptorCapacity{};
    // Screen text: glyph atlas pages, and the glyphs rasterized and pages emptied for reuse in that second.
    std::uint32_t textAtlasPages{};
    std::uint32_t textGlyphRasterizations{};
    std::uint32_t textAtlasEvictions{};
    // The Scene on screen, cut to fit and always terminated.
    char scene[24]{};
};

// The last two minutes of samples, kept in memory. A normal run never writes
// them anywhere; when the run ends badly they go to the log, so the file shows
// what led up to the end without costing a disk write per second.
//
// The game loop adds; a crash handler or the stall watch may read from another
// thread at any moment. Nothing here allocates.
class RecentStatistics final
{
  public:
    static constexpr std::size_t Capacity = 120;

    void Add(const StatisticsSample &sample) noexcept;
    // Copies the kept samples, oldest first, and returns how many there are.
    [[nodiscard]] std::size_t Snapshot(std::array<StatisticsSample, Capacity> &samples) const noexcept;
    // One log line per sample, oldest first, under a heading. Safe in a
    // handler that must not allocate.
    void WriteToLog() const noexcept;

  private:
    // Held for a few nanoseconds. A reader that cannot get it (the adding
    // thread died inside Add) reads anyway rather than wait forever.
    [[nodiscard]] bool Enter() const noexcept;
    // Holds busy_ for one scope when Enter got it.
    class Hold;

    mutable std::atomic_flag busy_; // style-allow(mutable): the lock a const reader (crash handler, stall watch) takes.
    std::array<StatisticsSample, Capacity> samples_{};
    // WriteToLog copies the samples here: a handler that runs on a nearly exhausted stack still has room.
    // Two threads ending the run at once would only interleave their lines.
    mutable std::array<StatisticsSample, Capacity> logCopy_{}; // style-allow(mutable): WriteToLog's scratch copy, off the handler's stack.
    std::size_t next_{};
    std::size_t count_{};

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};

// The log line of one sample, ending in "\r\n", written into line without
// allocating. Returns its length, 0 when it does not fit.
[[nodiscard]] std::size_t FormatSample(const StatisticsSample &sample, char *line, std::size_t size) noexcept;

// Copies name into sample.scene, cut to fit.
void SetScene(StatisticsSample &sample, std::string_view name) noexcept;
