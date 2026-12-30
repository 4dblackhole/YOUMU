#include "GameFlow/RandomSeeds.h"

std::uint64_t SystemRandomSeeds::Draw()
{
    return std::uniform_int_distribution<std::uint64_t>{}(device_);
}

PlayOptions OptionsForPlay(const ChosenPlayOptions &chosen, IRandomSeeds &seeds)
{
    PlayOptions played{chosen};
    if (chosen.randomSeed)
        played.randomSeed = *chosen.randomSeed;
    else if (chosen.random.enabled)
        played.randomSeed = seeds.Draw();
    return played;
}
