#pragma once
#include "Gauge/HpGaugeSet.h"

class PlaySession;

// The HP of a play of this session: the gauges its play options chose (HpGaugeSet), counting its notes. The caller
// owns it and lends it to the session (PlaySession::SetHp). The options of a record played before these gauges
// (HpGaugeKind::Legacy) give a set that counts nothing.
[[nodiscard]] HpGaugeSet CreateSessionHp(const PlaySession &session);
