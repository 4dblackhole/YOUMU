#pragma once
#include "Mode/PlayGameMode.h"
#include "Model/Submodules/TimedChart.h"
#include <stop_token>

// The play session of a chart whose times are finished, whatever file it was read from: the judgement ranges, Mirror
// and Random, each note's rule, sound and look, the measure lines, the input and the result.
class TaikoSessionBuilder final
{
  public:
    [[nodiscard]] static ModeLoadResult CreateSession(TimedChart chart, const PlaySessionOptions &options,
                                                      ModeInputLayout inputLayout, const std::stop_token &stop = {});
};
