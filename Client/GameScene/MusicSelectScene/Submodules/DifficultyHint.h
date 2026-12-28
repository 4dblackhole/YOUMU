#pragma once
#include "App/DifficultyDisplay.h"
#include "Catalog/SongCatalog.h"
#include "PhantomCore.h"
#include "Presentation/DisplayText.h"
#include "Texts/TextCatalog.h"
#include <string>

namespace song_select
{
    // What a chart's difficulty shows under the pointer: the number of every goal, one line each. Empty for a chart
    // without a difficulty.
    [[nodiscard]] inline PhantomCore::TooltipContent DifficultyHint(const SongCatalogPattern &pattern,
                                                                    const TextCatalog &texts)
    {
        std::wstring lines;
        for (const auto &goal : DifficultyGoalChoices)
        {
            const auto index = static_cast<std::size_t>(goal.value);
            if (index >= pattern.difficultyGoals.size())
                return {};
            if (!lines.empty())
                lines += L'\n';
            lines += texts.Format("Difficulty.hintFormat", texts.Get(goal.textKey),
                                  display_text::Difficulty(pattern.difficultyGoals[index]));
        }
        return {std::move(lines)};
    }
} // namespace song_select
