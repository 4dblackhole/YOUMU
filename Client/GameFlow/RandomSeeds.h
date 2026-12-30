#pragma once
#include "Mode/PlayOptions.h"
#include <cstdint>
#include <random>

// Where the Random seed of a play comes from when the player chose none. The game client owns the real one; a test
// gives one that hands out known seeds.
class IRandomSeeds
{
  public:
    virtual ~IRandomSeeds() = default;
    // Any uint64, each as likely.
    [[nodiscard]] virtual std::uint64_t Draw() = 0;
};

class SystemRandomSeeds final : public IRandomSeeds
{
  public:
    [[nodiscard]] std::uint64_t Draw() override;

  private:
    std::random_device device_;
};

// The options one play has. This is the only place that draws a seed: the chosen one stays, and without one Random gets
// a seed of its own for this play. A play without Random draws none and keeps 0, the seed its record has.
[[nodiscard]] PlayOptions OptionsForPlay(const ChosenPlayOptions &chosen, IRandomSeeds &seeds);
