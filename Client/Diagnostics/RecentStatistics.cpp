#include "Diagnostics/RecentStatistics.h"

#include "Diagnostics/GameLog.h"

#include <cstdio>
#include <cstring>

namespace
{
    constexpr int EnterAttempts = 4000;
}

// Releases busy_ at the end of the scope that got it; a scope that did not get it reads anyway and releases
// nothing.
class RecentStatistics::Hold final
{
  public:
    explicit Hold(const RecentStatistics &statistics) noexcept
        : busy_(statistics.Enter() ? &statistics.busy_ : nullptr)
    {
    }
    ~Hold()
    {
        if (busy_ != nullptr)
            busy_->clear(std::memory_order_release);
    }
    Hold(const Hold &) = delete;
    Hold &operator=(const Hold &) = delete;

  private:
    std::atomic_flag *const busy_; // Borrowed for one call on the statistics that own it.
};

bool RecentStatistics::Enter() const noexcept
{
    for (int attempt = 0; attempt < EnterAttempts; ++attempt)
    {
        if (!busy_.test_and_set(std::memory_order_acquire))
            return true;
        YieldProcessor();
    }
    return false;
}

void RecentStatistics::Add(const StatisticsSample &sample) noexcept
{
    const Hold hold(*this);
    samples_[next_] = sample;
    next_ = (next_ + 1) % Capacity;
    count_ = std::min(count_ + 1, Capacity);
}

std::size_t RecentStatistics::Snapshot(std::array<StatisticsSample, Capacity> &samples) const noexcept
{
    const Hold hold(*this);
    const std::size_t count = std::min(count_, Capacity);
    const std::size_t oldest = (next_ + Capacity - count) % Capacity;
    for (std::size_t index = 0; index < count; ++index)
        samples[index] = samples_[(oldest + index) % Capacity];
    return count;
}

void RecentStatistics::WriteToLog() const noexcept
{
    // Static: a handler that runs on a nearly exhausted stack still has room.
    // Two threads ending the run at once would only interleave their lines.
    static std::array<StatisticsSample, Capacity> samples;
    const std::size_t count = Snapshot(samples);
    char line[256];
    const int length = std::snprintf(line, sizeof(line), "recent statistics, %u seconds, oldest first:\r\n",
                               static_cast<unsigned>(count));
    if (length > 0)
        game_log::WriteRaw(line, static_cast<std::size_t>(length));
    for (std::size_t index = 0; index < count; ++index)
    {
        const std::size_t written = FormatSample(samples[index], line, sizeof(line));
        if (written > 0)
            game_log::WriteRaw(line, written);
    }
    game_log::Flush();
}

std::size_t FormatSample(const StatisticsSample &sample, char *const line, const std::size_t size) noexcept
{
    const int length = std::snprintf(
        line, size,
        "  %5us fps %4u ups %6u draws %3u/%3u longest %7u us vram %4u/%4u MB memory %5u MB handles %5u "
        "heap %u changes %2u/%2u blocks %3u/%3u targets text %2u pages %4u new %2u evicted %s\r\n",
        sample.second, sample.framesPerSecond, sample.updatesPerSecond, sample.drawCalls, sample.peakDrawCalls,
        sample.longestLoopMicroseconds, sample.graphicsMemoryMb, sample.graphicsBudgetMb, sample.processMemoryMb,
        sample.handles, sample.peakHeapChanges, sample.descriptorBlocks, sample.descriptorBlockCapacity,
        sample.renderTargetDescriptors, sample.renderTargetDescriptorCapacity, sample.textAtlasPages,
        sample.textGlyphRasterizations, sample.textAtlasEvictions, sample.scene);
    const bool fits = length > 0 && static_cast<std::size_t>(length) < size;
    return fits ? static_cast<std::size_t>(length) : 0;
}

void SetScene(StatisticsSample &sample, const std::string_view name) noexcept
{
    const std::size_t length = std::min(name.size(), sizeof(sample.scene) - 1);
    std::memcpy(sample.scene, name.data(), length);
    sample.scene[length] = '\0';
}
