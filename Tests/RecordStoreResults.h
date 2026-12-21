#pragma once
#include "Records/PlayRecordStore.h"
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// PlayRecordStore's results for tests that expect a call to work: a failure throws its text, so the test fails with
// it. Tests of failures read the variant themselves (RecordProblem).
namespace record_results
{
    // A chart version for records a test makes by hand; all of one pattern share it, so all of them are read back.
    inline const std::string TestChartVersion(64, 'c');
    // SQL that takes a database back to before schema 8 (no chart versions), for migration fixtures.
    inline constexpr std::string_view WithoutChartVersions = "DROP VIEW VisiblePlays; DROP TABLE PatternVersions; "
                                                             "DROP INDEX PlayVersions; ALTER TABLE Plays DROP COLUMN "
                                                             "ChartVersion;";
    template <class Value> Value Expect(std::variant<Value, std::string> result)
    {
        if (auto *problem = std::get_if<std::string>(&result))
            throw std::runtime_error("Record store failed: " + *problem);
        return std::get<Value>(std::move(result));
    }
    inline void Saved(const PlayRecordStore &store, const PlayRecord &record)
    {
        if (auto problem = store.Save(record))
            throw std::runtime_error("Record store failed: " + *problem);
    }
    inline std::vector<PlayRecord> Records(std::variant<std::vector<PlayRecord>, std::string> result)
    {
        return Expect(std::move(result));
    }
    inline std::string Detail(std::variant<RecordDetail, std::string> result)
    {
        return Expect(std::move(result)).text;
    }
    inline std::optional<RecordedReplay> Replay(std::variant<std::optional<RecordedReplay>, std::string> result)
    {
        return Expect(std::move(result));
    }
    inline bool Deleted(std::variant<bool, std::string> result)
    {
        return Expect(std::move(result));
    }
    // Why the call failed; empty when it worked.
    template <class Value> std::string RecordProblem(const std::variant<Value, std::string> &result)
    {
        const auto *problem = std::get_if<std::string>(&result);
        return problem ? *problem : std::string{};
    }
} // namespace record_results
