#pragma once

// Why a kept replay cannot be played. The record itself stays usable.
enum class ReplayProblem
{
    // The pattern or effect file was edited, or the pattern moved or deleted, since the play (the record's chart
    // version, ChartVersionOf).
    ChartChanged,
    // The chart file is the same but no session can be made from it: its mode, options or effect file do not load.
    ChartNotOpened,
    // Judging the log again gives another result than the record, such as after a change of the judgement rules.
    ResultDiffers,
    // The record has no result detail to compare with: not a difference, but nothing says the replay is right either.
    ResultMissing,
    // The replay's bytes or the record's result detail cannot be read.
    Damaged,
    // The replay was written by a newer build.
    UnknownVersion
};
