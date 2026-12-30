#pragma once
#include "Mode/ModeOptions.h"
#include "Mode/PlayOptions.h"
#include <string_view>
#include <vector>

// Taiko's own play options (TaikoMode::OptionDefinitions). Gameplay and Taiko views read them through the typed
// helpers below, never by key.
//
// Max strokes: how many of each column's assigned keys play, counted in slot order from the primary key
// (LimitKeysPerBinding). The other assigned keys do nothing during the attempt.
inline constexpr std::string_view TaikoMaxStrokesKey = "maxStrokes";
inline constexpr int TaikoMinimumStrokes = 1, TaikoMaximumStrokes = 4, TaikoDefaultStrokes = 2;

[[nodiscard]] std::vector<ModeOptionDefinition> TaikoOptionDefinitions();
// The max strokes `options` play with: the chosen count, or the default 2 when none was chosen.
[[nodiscard]] int TaikoMaxStrokes(const PlayOptionValues &options);
// Chooses `count` max strokes in `options`; the mode checks the range when it prepares them.
void SetTaikoMaxStrokes(PlayOptionValues &options, int count);
