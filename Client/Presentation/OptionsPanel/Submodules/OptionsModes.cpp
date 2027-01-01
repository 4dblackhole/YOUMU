#include "OptionsModes.h"
#include "OptionsTaiko.h"

std::vector<std::unique_ptr<OptionsGroup>> CreateModeDifficultyOptions(OptionsContext &context)
{
    std::vector<std::unique_ptr<OptionsGroup>> groups;
    groups.push_back(std::make_unique<OptionsTaiko>(context));
    return groups;
}
