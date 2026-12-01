#pragma once

#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>

using RhythmTime = std::chrono::microseconds;
using RhythmDuration = std::chrono::microseconds;
using NoteId = std::uint64_t;
using NoteAction = std::uint32_t;
using PhysicalKey = std::uint16_t;
using SoundId = std::string;
using AudioBusId = std::string;

// The pressed keys of one moment as a fixed-size value: a PhysicalKey holds a Win32 Virtual-Key (below 256), so
// recording and comparing held keys never allocates. Insert throws std::out_of_range for a key outside that range.
class PhysicalKeySet final
{
  public:
    static constexpr std::size_t Capacity = 256;
    void Insert(PhysicalKey key) { keys_.set(key); }
    void Erase(PhysicalKey key) noexcept
    {
        if (key < Capacity)
            keys_.reset(key);
    }
    [[nodiscard]] bool Contains(PhysicalKey key) const noexcept { return key < Capacity && keys_[key]; }
    [[nodiscard]] bool Empty() const noexcept { return keys_.none(); }
    void Clear() noexcept { keys_.reset(); }
    [[nodiscard]] bool operator==(const PhysicalKeySet &) const noexcept = default;

  private:
    std::bitset<Capacity> keys_;
};
