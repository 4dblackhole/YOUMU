#pragma once
#include "Mode/Replay/AttemptLog.h"
#include "Mode/Replay/ReplayProblem.h"
#include <cstddef>
#include <span>
#include <variant>
#include <vector>

// A replay's bytes, little-endian. It knows nothing of files or databases.
//
//   "YMRP" | version u16 | local offset change i64 | keys u16 | { key u16 | action u32 }... | steps u32 | step...
//   step = kind u8 | time varint | what the kind adds
//
// Times are whole microseconds, stored as the signed difference from the step before (zigzag varint), because the
// clock may go back. A key edge adds its key (u8); a clock step one bit per mapped key in mapping order, set when it
// was held; a pause whether the menu showed (u8); a resume, a skip and a rewind where the clock went (varint, from the
// step's own time).
[[nodiscard]] std::vector<std::byte> EncodeReplay(const AttemptReplay &replay);
// Damaged for bytes no EncodeReplay wrote (cut short, a count beyond the bytes, an unknown step, an unmapped key),
// UnknownVersion for a later format. Never throws for bad bytes or reserves more than they can hold.
[[nodiscard]] std::variant<AttemptReplay, ReplayProblem> DecodeReplay(std::span<const std::byte> bytes);
