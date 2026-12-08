#pragma once
#include "Mode/PlayOptions.h"
#include <cstddef>
#include <string>
#include <vector>

// The letters a record row writes for each option. They are the texts' (the [PlayOptions] table owns every option
// letter, RecordOptionMarksOf), so a renamed option changes everywhere at once.
struct RecordOptionMarks
{
    std::wstring accelerate, judgeLevel, mirror, random, ignoreScroll, scrollSpeed;
};

// A record row's play options, like osu!'s mod letters (user decision 2026-11-22): only what changes the play
// itself. The Accelerate mark with its multiplier (records keep a multiplier: AC1.5x), the judge level mark when the
// player set one, Mirror, Random, the scroll effects mark (NSV) and the scroll speed mark with the speed (SS2x, or
// SS180 for a BPM), in that order. Metronome and pitch keeping do not change the play; the stroke count has its own
// icon on the row.
[[nodiscard]] std::vector<std::wstring> RecordOptionTokens(const PlayOptions &options, const RecordOptionMarks &marks);
// The first `shown` tokens joined with commas; "…" marks options left out for want of room.
[[nodiscard]] std::wstring JoinRecordOptions(const std::vector<std::wstring> &tokens, std::size_t shown);
