#pragma once
#include "Gauge/IHpGauge.h"
#include <memory>

class PlaySession;

// The HP gauge the session's play options chose, filled from its notes. The caller owns it and lends it to the
// session (PlaySession::SetHpGauges). An unknown gauge, which validated options (PlayOptions::Problem) never name,
// breaks the contract.
[[nodiscard]] std::unique_ptr<IHpGauge> CreateSessionHpGauge(const PlaySession &session);
