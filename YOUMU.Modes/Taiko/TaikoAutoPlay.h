#pragma once
#include "Mode/Replay/AttemptLog.h"

class PlaySession;

// The perfect play of a Taiko session as a replay to run (RunReplay): every note as its rule plans it, pressed with the
// first key of each column of `layout`. The hands take turns from press to press whatever the colour (user decision), so
// the two hits of a big note use two keys and a purple note takes a hand for each colour. A key stays down for a moment,
// or until it is needed again; a Buzz lets every other key go before it starts, since one of the other colour would
// refuse its ticks.
[[nodiscard]] AttemptReplay BuildTaikoAutoPlay(const PlaySession &session, const ModeInputLayout &layout);
