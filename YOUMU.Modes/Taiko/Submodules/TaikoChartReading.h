#pragma once
#include "Mode/PlayGameMode.h"
#include "Model/Submodules/TimedChart.h"
#include <stop_token>
#include <variant>

// Reads a YMP and its YME into the chart a session is built from (TaikoSessionBuilder), for one play's options: the
// global offset moves every time, NSV leaves out the speed effects and the metronome adds its beats. Everything that
// needs a musical position ends here. A chart that cannot be read, or a cancelled read, gives the load's result.
[[nodiscard]] std::variant<TimedChart, ModeLoadResult> ReadTaikoChart(const PatternDocument &pattern,
                                                                      const EffectDocument &effects,
                                                                      const PlaySessionOptions &options,
                                                                      const std::stop_token &stop);
