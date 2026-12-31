#pragma once
#include "Gauge/PlayHp.h"

class PlaySession;

// The HP of a play of this session: the gauges its play options chose (PlayHp), counting its notes. The caller
// owns it and lends it to the session (PlaySession::SetHp). The options of a record played before these gauges
// (HpGaugeKind::Legacy) give one that counts nothing.
[[nodiscard]] PlayHp CreateSessionHp(const PlaySession &session);
