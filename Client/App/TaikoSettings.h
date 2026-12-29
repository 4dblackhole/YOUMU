#pragma once
#include "App/OptionSettings.h"
#include "DifficultyTable.h"
#include <string_view>

// The Taiko mode's own options in Option.ini ([Mode.Taiko], OptionValues::modeSettings). Only this file knows their
// names and how they are spelled; the options drawer's Taiko category sets them and the screens that show a chart's
// difficulty read them.
inline constexpr std::string_view TaikoModeId = "Taiko";

// DifficultyTool and DifficultyStyle: the way of playing every shown chart difficulty is of (DifficultyBasis). The tool
// is keyboard or drum. The style is the measuring module's own name of a way of playing, not its place in the list,
// so it keeps its meaning when the module's list changes; it is `Easiest` for none. A missing entry reads as the
// keyboard and the easiest, and so does a style the module does not know or one of the other tool.
[[nodiscard]] DifficultyBasis TaikoDifficultyBasis(const OptionValues &values);
void SetTaikoDifficultyBasis(OptionValues &values, const DifficultyBasis &basis);
