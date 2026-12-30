#pragma once
#include "GameFlow/RandomSeeds.h"
#include <cstdint>

// Seeds a test knows beforehand: the first draw gives First, the next one more, and so on. First needs all 64 bits.
class CountedSeeds final : public IRandomSeeds
{
  public:
    static constexpr std::uint64_t First = 0xFEDC'BA98'7654'3210;

    [[nodiscard]] std::uint64_t Draw() override { return First + draws_++; }
    [[nodiscard]] std::uint64_t Draws() const noexcept { return draws_; }

  private:
    std::uint64_t draws_{};
};
