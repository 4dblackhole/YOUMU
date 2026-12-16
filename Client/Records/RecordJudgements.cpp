#include "Records/RecordJudgements.h"

std::vector<JudgementCount> RecordJudgementCounts(const PlayRecord &record) noexcept
{
    if (record.detail.empty())
        return {};
    // No result (a mode that is not installed) has no counts to show, and a damaged detail only loses the counts:
    // the row itself still shows. A result names its own judgements.
    const auto loaded = record.LoadKeptResult();
    if (!loaded.Succeeded())
        return {};
    return loaded.result->JudgementCounts();
}
