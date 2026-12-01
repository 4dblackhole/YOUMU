#include "Records/RecordJudgements.h"

std::vector<JudgementCount> RecordJudgementCounts(const PlayRecord &record) noexcept
{
    if (record.detail.empty())
        return {};
    try
    {
        // The record's mode restores its own result and names its own judgements.
        return record.LoadResult()->JudgementCounts();
    }
    catch (...)
    {
        // A damaged detail only loses the counts; the row itself still shows.
        return {};
    }
}
