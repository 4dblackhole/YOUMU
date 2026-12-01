#pragma once
#include "Records/PlayRecordStore.h"
#include <cstddef>
#include <vector>

// The judgement counts a record's saved detail holds, in its mode's order (IPlayResult::JudgementCounts).
// Empty when the record keeps no detail, the detail cannot be read or its mode has no counts to show.
[[nodiscard]] std::vector<JudgementCount> RecordJudgementCounts(const PlayRecord &record) noexcept;
