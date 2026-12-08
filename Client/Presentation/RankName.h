#pragma once
#include "Judgement/AccuracyScore.h"
#include "Texts/TextCatalog.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

// Rank letter for a recorded accuracy. The result screen (its rank image key is
// `Rank.<name>`) and the song-select record rows share this one table.
// The rank of an accuracy as an identifier ("SS", "A", "F"). It names the skin image Rank.<id>; the letters shown
// on screen are RankText's, read from the text table, so changing them breaks no image.
[[nodiscard]] constexpr std::string_view RankId(const AccuracyScore accuracy) noexcept
{
    struct RankThreshold
    {
        std::uint32_t minimumPercent;
        std::string_view id;
    };
    constexpr std::array<RankThreshold, 10> ranks{{
        {100, "Y"},
        {99, "X"},
        {98, "SS"},
        {96, "S"},
        {93, "AA"},
        {90, "A"},
        {85, "B"},
        {80, "C"},
        {75, "D"},
        {70, "E"},
    }};
    // Compare the recorded six-decimal units, never the truncated display text.
    for (const auto &rank : ranks)
        if (accuracy.Units() >= rank.minimumPercent * 1'000'000U)
            return rank.id;
    return "F";
}

// The rank's letters on screen (Ranks.<id>).
[[nodiscard]] inline std::wstring RankText(const AccuracyScore accuracy, const TextCatalog &texts)
{
    return std::wstring(texts.Get(std::string("Ranks.") + std::string(RankId(accuracy))));
}
