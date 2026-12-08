#pragma once
#include "Records/RecordOptionText.h"
#include "Texts/TextCatalog.h"
#include <string>

// The texts' [PlayOptions] table owns every play option's name, letters and units: one key per spelling, so the
// panel, the result tiles and tooltips, and the record rows share a key where they read the same (PlayOptions.
// ignoreScroll is NSV in all of them, multiplierUnit is the x of every multiplier). A key a language file lacks
// falls back as any text does.

// The units option values are written in (FormatMultiplier, FormatBpm, FormatPercent).
[[nodiscard]] inline PlayOptionUnits PlayOptionUnitsOf(const TextCatalog &texts)
{
    const auto text = [&texts](const char *key) { return std::wstring(texts.Get(key)); };
    return {text("PlayOptions.multiplierUnit"), text("PlayOptions.bpmUnit"), text("PlayOptions.percentUnit")};
}

// The record row's option letters and units.
[[nodiscard]] inline RecordOptionMarks RecordOptionMarksOf(const TextCatalog &texts)
{
    const auto mark = [&texts](const char *key) { return std::wstring(texts.Get(key)); };
    return {mark("PlayOptions.accelerateMark"), mark("PlayOptions.judgeLevelMark"), mark("PlayOptions.mirrorMark"),
            mark("PlayOptions.randomMark"),     mark("PlayOptions.ignoreScroll"),   mark("PlayOptions.scrollSpeedMark"),
            PlayOptionUnitsOf(texts)};
}
