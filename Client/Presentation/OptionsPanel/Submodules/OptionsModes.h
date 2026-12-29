#pragma once
#include "OptionsCategory.h"
#include <memory>
#include <vector>

// The options categories of the game modes that have options of their own, in the order the rail shows them under the
// common ones. A mode gets a category by its class and one line of the list here; nothing else of the drawer names a
// mode.
[[nodiscard]] std::vector<std::unique_ptr<OptionsCategory>> CreateModeOptions(OptionsContext &context);
