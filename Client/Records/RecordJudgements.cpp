#include "Records/RecordJudgements.h"

std::vector<JudgementCount> RecordJudgementCounts(const PlayRecord &record) noexcept
{
    if (record.detail.empty())
        return {};
    try
    {
        // No result (a mode that is not installed) has no counts to show; a result names its own judgements.
        const auto loaded = record.LoadKeptResult();
        if (!loaded.Succeeded())
            return {};
        return loaded.result->JudgementCounts();
    }
    catch (...)
    {
        // A damaged detail only loses the counts; the row itself still shows.
        return {};
    }
}
