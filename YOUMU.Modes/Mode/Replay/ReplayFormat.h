#pragma once
#include "Mode/Replay/AttemptLog.h"
#include "Mode/Replay/ReplayProblem.h"
#include <cstddef>
#include <span>
#include <variant>
#include <vector>

// A replay's bytes, little-endian. It knows nothing of files or databases.
//
//   "YMRP" | version u16 | local offset change i64 | columns u8 | column... | steps u32 | step...
//   column = id length u8 | id | slots u8 | key u8...
//   step = kind u8 | time varint | what the kind adds
//
// Columns are sorted by id, and a slot without a key holds 0. The id is stored, not the column's number, so that a mode
// may reorder its columns without moving the keys of older replays.
// Times are whole microseconds, stored as the signed difference from the step before (zigzag varint), because the
// clock may go back. A key edge adds its key (u8); a clock step one bit per assigned key in the order above, set when it
// was held; a pause whether the menu showed (u8); a resume, a skip and a rewind where the clock went (varint, from the
// step's own time).
[[nodiscard]] std::vector<std::byte> EncodeReplay(const AttemptReplay &replay);
// Damaged for bytes no EncodeReplay wrote (cut short, a count beyond the bytes, an unknown step, a key of no column),
// UnknownVersion for a later format. Never throws for bad bytes or reserves more than they can hold.
[[nodiscard]] std::variant<AttemptReplay, ReplayProblem> DecodeReplay(std::span<const std::byte> bytes);
