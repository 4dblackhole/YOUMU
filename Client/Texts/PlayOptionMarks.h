#pragma once
#include "Records/RecordOptionText.h"
#include "Texts/TextCatalog.h"
#include <string>

// The record row's option letters from the texts' [PlayOptions] table, which owns every option's name and letters:
// one key per spelling, so the panel's switch, the result tile and the record row share a key where they read the
// same (PlayOptions.ignoreScroll is NSV in all three). A key a language file lacks falls back as any text does.
[[nodiscard]] inline RecordOptionMarks RecordOptionMarksOf(const TextCatalog &texts)
{
    const auto mark = [&texts](const char *key) { return std::wstring(texts.Get(key)); };
    return {mark("PlayOptions.accelerateMark"), mark("PlayOptions.judgeLevelMark"), mark("PlayOptions.mirrorMark"),
            mark("PlayOptions.randomMark"), mark("PlayOptions.ignoreScroll"), mark("PlayOptions.scrollSpeedMark")};
}
