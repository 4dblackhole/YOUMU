#pragma once
#include "OptionsGroup.h"
#include <memory>
#include <vector>

// What the game modes add to the options of the shown chart difficulty: their own groups, in the order they follow the
// common ones under the Difficulty heading. A mode adds its options by its class and one line of the list here; nothing
// else of the drawer names a mode.
[[nodiscard]] std::vector<std::unique_ptr<OptionsGroup>> CreateModeDifficultyOptions(OptionsContext &context);
