#pragma once
#include "Catalog/ChartHash.h"
#include "Catalog/SongCatalog.h"
#include "Parsing/ChartParser.h"
#include "Records/PlayRecordStore.h"
#include <filesystem>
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
    // A chart version for records a test makes by hand; all of one pattern share it, so all of them are read back. It is
    // the version of a listed pattern whose chartHash is TestChartHash and that has no effect file.
    inline const std::string TestChartHash(64, 'c');
    inline const std::string TestChartVersion = ChartVersionOf(TestChartHash, std::nullopt).value();
    // The chart whose records are asked for.
    inline ChartSighting Chart(const std::filesystem::path &pattern, const std::string &version = TestChartVersion)
    {
        return {pattern, version};
    }
    // The chart as its files are now; without a version when one cannot be read.
    inline ChartSighting ChartOfFiles(const std::filesystem::path &pattern)
    {
        SongCatalogPattern files;
        files.patternPath = pattern;
        files.chartHash = TryChartFileHash(pattern);
        if (const auto effectFile = ChartParser{}.ParsePatternFile(pattern).document.effectFile; !effectFile.empty())
        {
            files.effectPath = pattern.parent_path() / effectFile;
            files.effectHash = TryChartFileHash(*files.effectPath);
        }
        return {pattern, ChartVersionOf(files).value_or(std::string{})};
    }
    template <class Value> Value Expect(std::variant<Value, std::string> result)
    {
        if (auto *problem = std::get_if<std::string>(&result))
            throw std::runtime_error("Record store failed: " + *problem);
        return std::get<Value>(std::move(result));
    }
    // The id the record is stored under.
    inline std::int64_t Saved(const PlayRecordStore &store, const PlayRecord &record)
    {
        return Expect(store.Save(record));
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
