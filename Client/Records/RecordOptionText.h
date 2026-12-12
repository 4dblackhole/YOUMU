#pragma once
#include "Mode/PlayOptions.h"
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

// How play option values read everywhere (the panel, the result tiles and tooltips, the record rows and filter). The
// units are the texts' suffixes, written right after the number (Common multiplierSuffix, bpmSuffix, percentSuffix:
// PlayOptionUnitsOf), so one key changes them all; the rules here only place them.
struct PlayOptionUnits
{
    std::wstring multiplier, bpm, percent;
};
// At most two places, without trailing zeros: 1.5, 1.25, 180.
[[nodiscard]] std::wstring OptionNumber(double value);
// The number then the multiplier unit: 1.5x.
[[nodiscard]] std::wstring FormatMultiplier(double value, const PlayOptionUnits &units);
// A whole BPM (half away from zero) then the BPM unit: 195 BPM.
[[nodiscard]] std::wstring FormatBpm(double bpm, const PlayOptionUnits &units);
// The number then the percent unit: 35%.
[[nodiscard]] std::wstring FormatPercent(double percent, const PlayOptionUnits &units);
// A JudgeLevel with two places, as the song details show it: 30.00.
[[nodiscard]] std::wstring FormatJudgeLevel(double level);
// The Overall Speed as it was chosen: a multiplier (1.5x) or a BPM (195 BPM).
[[nodiscard]] std::wstring FormatOverallSpeed(const PlayOptions &options, const PlayOptionUnits &units);

// The letters a record row writes for each option, and the units it writes numbers in. They are the texts' (the
// [PlayOptions] table owns every option letter, RecordOptionMarksOf), so a renamed option changes everywhere at once.
struct RecordOptionMarks
{
    std::wstring accelerate, judgeLevel, mirror, random, ignoreScroll, scrollSpeed;
    PlayOptionUnits units;
};

// A record row's play options, like osu!'s mod letters (user decision 2026-11-22): only what changes the play
// itself. The Accelerate mark (none today) with its multiplier (records keep a multiplier: 1.5x), the judge level
// mark with the level the player set (J30.00), Mirror, Random, the scroll effects mark (NSV) and the Overall Speed mark with the BPM
// it played at (OS195: a chosen BPM, or the multiplier times baseBpm, the record's chart's base BPM, rounded to a
// whole BPM; OS1.5x without a usable base BPM), in that order. Metronome and pitch keeping do not change the play;
// the stroke count has its own icon on the row.
[[nodiscard]] std::vector<std::wstring> RecordOptionTokens(const PlayOptions &options, const RecordOptionMarks &marks,
                                                           std::optional<double> baseBpm);
// The first `shown` tokens joined with commas; "…" marks options left out for want of room.
[[nodiscard]] std::wstring JoinRecordOptions(const std::vector<std::wstring> &tokens, std::size_t shown);
