#include "OptionsModes.h"
#include "OptionsTaiko.h"

std::vector<std::unique_ptr<OptionsCategory>> CreateModeOptions(OptionsContext &context)
{
    std::vector<std::unique_ptr<OptionsCategory>> categories;
    categories.push_back(std::make_unique<OptionsTaiko>(context));
    return categories;
}
