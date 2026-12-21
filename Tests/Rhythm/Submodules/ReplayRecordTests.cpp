#include "Catalog/ChartHash.h"
#include "Records/PlayRecordStore.h"
#include "Records/RecordReplayCheck.h"
#include "ReplaySupport.h"
#include "../../RecordStoreResults.h"
#include <format>
#include <iterator>
#include <limits>
#include <winsqlite/winsqlite3.h>
#pragma comment(lib, "winsqlite3.lib")

namespace tests
{
    namespace
    {
        using Connection = std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)>;
        [[nodiscard]] Connection OpenDatabase(const std::filesystem::path &file)
        {
            sqlite3 *raw{};
            const int status = sqlite3_open16(file.c_str(), &raw);
            Connection connection(raw, sqlite3_close_v2);
            Require(status == SQLITE_OK, "The record fixture opens.");
            return connection;
        }
        // Runs the statements; every row they give, as text, one value after another.
        std::string Sql(const std::filesystem::path &file, const std::string &sql)
        {
            const auto connection = OpenDatabase(file);
            std::string rows;
            const auto append = [](void *text, const int count, char **values, char **) -> int
            {
                for (int i = 0; i < count; ++i)
                    *static_cast<std::string *>(text) += std::string(values[i] ? values[i] : "NULL") + "|";
                return 0;
            };
            const int status = sqlite3_exec(connection.get(), sql.c_str(), append, &rows, nullptr);
            Require(status == SQLITE_OK, "The record fixture's SQL runs: " + sql);
            return rows;
        }

        // A chart file of eight taps and the database its plays are recorded in.
        class RecordedChart final
        {
          public:
            RecordedChart() : directory_("youmu-record-replay")
            {
                std::string text = "Version: 1\nPattern Name: Oni\nMode: Taiko\nBase BPM: 120\n[Pattern]\n";
                for (int i = 0; i < 8; ++i)
                    text += std::format("{}{}/4,{},0\n", i == 4 ? "--\n" : "", i % 4, i % 2 + 1);
                WriteTextFile(Chart(), text);
            }
            [[nodiscard]] std::filesystem::path Folder() const { return directory_.Path(); }
            [[nodiscard]] std::filesystem::path Chart() const { return directory_.Path() / "chart.ymp"; }
            [[nodiscard]] std::filesystem::path Database() const { return directory_.Path() / "data" / "plays.sqlite3"; }
            // One play with every option that changes the judgement, the notes or the keys.
            [[nodiscard]] std::unique_ptr<IPlayResult> Play(const bool dropReplay = false) const
            {
                PlaySessionOptions options;
                options.globalOffset = RhythmDuration{-12'000};
                options.play.mirror = true;
                options.play.random.enabled = true;
                options.play.random.seed = std::numeric_limits<std::uint64_t>::max();
                options.play.random.attemptProbability = .37;
                options.play.judgeLevel = JudgeLevel{42.5};
                options.play.accelerate = 1.25;
                options.inputKeys["LeftDon"] = {'S', 0, 0, 'A'};
                auto loaded = TaikoMode{options}.LoadSession(Chart());
                Require(loaded.Succeeded(), "The recorded chart must load: " +
                                                (loaded.diagnostics.empty() ? "" : loaded.diagnostics.front().message));
                ScriptedAttempt attempt(std::move(loaded.session));
                attempt.Run(ScriptedAttempt::Start, RhythmTime{-100'000});
                for (int i = 0; i < 8; ++i)
                {
                    const RhythmTime at{i * 500'000 + i * 9'000 - 40'000};
                    attempt.Tap(i % 3 == 0 ? 'S' : 'D', at);
                    attempt.Run(at + RhythmDuration{50'000}, at + RhythmDuration{400'000});
                }
                if (dropReplay)
                    attempt.Session().DropReplay();
                return attempt.End(PlayEndReason::Completed, RhythmTime{6'000'000});
            }
            // The latest record as the game reads it back: the query's columns, then its detail.
            [[nodiscard]] PlayRecord LatestRecord() const
            {
                const PlayRecordStore store(Database());
                auto records = record_results::Records(store.Query(Chart(), "Taiko", "", 0, 1));
                Require(records.size() == 1, "The play must be recorded.");
                records.front().detail = record_results::Detail(store.LoadDetail(records.front().id));
                return std::move(records.front());
            }

          private:
            TemporaryDirectory directory_;
        };

        [[nodiscard]] std::string ReadText(const std::filesystem::path &path)
        {
            std::ifstream file(path, std::ios::binary);
            return {std::istreambuf_iterator<char>(file), {}};
        }
    } // namespace

    // A play saved to the database and read back as the game does must check out, and every way it can stop fitting is
    // named: the chart, the effect file, the mode, the recorded result, the replay's bytes.
    void TestRecordReplayCheck()
    {
        const RecordedChart chart;
        const PlayRecordStore store(chart.Database());
        record_results::Saved(store, PlayRecord::From(*chart.Play()));
        const auto record = chart.LatestRecord();
        const auto replay = record_results::Replay(store.LoadReplay(record.id));
        Require(replay.has_value() && !record.replay, "The replay is read for one record, not by the query.");
        Require(!CheckRecordReplay(record, *replay), "A stored replay gives the stored result, options included.");

        const auto stored = DecodeReplay(replay->data);
        Require(std::get<AttemptReplay>(stored).keys.at("LeftDon") == std::vector<PhysicalKey>{'S', 0, 0, 'A'},
                "The stored replay names the column and slot of the player's own keys.");

        const auto changed = [&](const auto &change)
        {
            auto other = record;
            change(other);
            return CheckRecordReplay(other, *replay);
        };
        Require(changed([](PlayRecord &r) { ++r.score; }) == ReplayProblem::ResultDiffers,
                "Another score is another result.");
        Require(changed([](PlayRecord &r) { ++r.maximumCombo; }) == ReplayProblem::ResultDiffers,
                "Another maximum combo is another result.");
        Require(changed([](PlayRecord &r) { r.options.judgeLevel = r.judgeLevel = JudgeLevel{95}; }) ==
                    ReplayProblem::ResultDiffers,
                "Other judgement ranges give another result.");
        Require(changed([](PlayRecord &r) { r.detail.clear(); }) == ReplayProblem::ResultMissing,
                "A record without a detail is not a different result; there is nothing to compare.");
        Require(changed([](PlayRecord &r) { r.detail.resize(r.detail.size() / 2); }) == ReplayProblem::Damaged,
                "A damaged detail cannot be compared.");
        Require(changed([](PlayRecord &r) { r.mode = "Drum"; }) == ReplayProblem::ChartNotOpened,
                "A mode this build lacks opens no chart.");

        auto bytes = *replay;
        bytes.data.pop_back();
        Require(CheckRecordReplay(record, bytes) == ReplayProblem::Damaged, "Cut bytes are damage.");
        bytes = *replay;
        bytes.data[4] = std::byte{9};
        Require(CheckRecordReplay(record, bytes) == ReplayProblem::UnknownVersion, "A newer replay is named as such.");

        const auto effects = chart.Folder() / "broken.yme";
        WriteTextFile(effects, "Version: nope\n[Speed]\nnot an effect\n");
        Require(CheckRecordReplay(record, *replay, effects) == ReplayProblem::ChartNotOpened,
                "An effect file that does not load is not a changed chart.");
        // The version names the effect file too: one the play did not have is another chart, though the judgement and
        // the pattern bytes are the same.
        const auto speeds = chart.Folder() / "speeds.yme";
        WriteTextFile(speeds, "Version: 1\n[Speed]\n1, 0/4, #OverallSpeed, Value=2\n");
        Require(CheckRecordReplay(record, *replay, speeds) == ReplayProblem::ChartChanged,
                "An effect file the play did not have is another chart.");

        const auto text = ReadText(chart.Chart());
        WriteTextFile(chart.Chart(), text + "\n");
        Require(CheckRecordReplay(record, *replay) == ReplayProblem::ChartChanged,
                "One more byte in the chart file is another chart.");
        WriteTextFile(chart.Chart(), text);
        Require(!CheckRecordReplay(record, *replay), "The same bytes again are the same chart.");
        std::filesystem::remove(chart.Chart());
        Require(CheckRecordReplay(record, *replay) == ReplayProblem::ChartChanged,
                "A chart that is gone cannot be played.");
    }

    // Replays live in their own table (schema 6), judgement counts came with schema 7 and versions with schema 8:
    // 5 -> 6 -> 7 -> 8 keeps every record and a failure leaves schema 5.
    void TestReplaySchemaMigration()
    {
        const RecordedChart chart;
        const PlayRecordStore store(chart.Database());
        const auto database = chart.Database();
        const auto record = PlayRecord::From(*chart.Play());
        record_results::Saved(store, record);
        record_results::Saved(store, record);
        Require(Sql(database, "PRAGMA user_version") == "8|", "A new database starts at schema 8.");

        // A schema 5 database is this one without the versions, the counts and the replays.
        const std::string toFive = std::string(record_results::WithoutChartVersions) +
                                   "DROP TABLE Replays; DROP TABLE PlayJudgements; PRAGMA user_version=5";
        const std::string everything = "SELECT * FROM Plays ORDER BY Id; SELECT * FROM PlayModeOptions ORDER BY PlayId";
        const ChartSighting seen{chart.Chart(), record.chartVersion};
        static_cast<void>(Sql(database, toFive));
        const auto before = Sql(database, everything);
        Require(!store.UpdateChartVersions({&seen, 1}), "The migrated pattern is seen.");
        Require(record_results::Records(store.Query(chart.Chart(), "Taiko", "", 0, 10)).size() == 2, "The migrated records are read.");
        Require(Sql(database, "PRAGMA user_version") == "8|" &&
                    Sql(database, "SELECT Id, PlayedAt, Pattern, Mode, Accuracy, TotalNotes, ProcessedNotes, "
                                  "Completed, Cleared, PauseMenuUsed, JudgeLevel, ScrollSpeed, ScrollUnit, "
                                  "IgnoreScrollEffects, Metronome, Mirror, Random, RandomSeed, RandomProbability, "
                                  "Accelerate, PreserveMusicPitch, PreserveHitSoundPitch, JudgeOverride, GlobalOffset, "
                                  "Score, MaximumCombo, HpGauge, Detail FROM Plays ORDER BY Id; SELECT * FROM "
                                  "PlayModeOptions ORDER BY PlayId") == before,
                "Schema 5 -> 6 -> 7 -> 8 changes no record or option row.");
        Require(Sql(database, "SELECT COUNT(*) FROM Replays") == "0|" && !record_results::Replay(store.LoadReplay(1)),
                "Records made before schema 6 have no replay.");
        record_results::Saved(store, record);
        Require(record_results::Replay(store.LoadReplay(3)).has_value(), "A play after the migration keeps its replay.");

        // Another program holds the write lock: the migration gives up and changes nothing.
        static_cast<void>(
            Sql(database, "DELETE FROM Plays WHERE Id = 3; DELETE FROM PlayModeOptions WHERE PlayId = 3;" + toFive));
        const auto five = Sql(database, everything);
        {
            const auto busy = OpenDatabase(database);
            Require(sqlite3_exec(busy.get(), "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK,
                    "The other connection takes the write lock.");
            Require(!record_results::RecordProblem(store.Query(chart.Chart(), "Taiko", "", 0, 10)).empty(),
                    "A migration that cannot write reports it.");
        }
        Require(Sql(database, "PRAGMA user_version") == "5|" && Sql(database, everything) == five,
                "A failed migration leaves schema 5 and its records.");
        Require(!store.UpdateChartVersions({&seen, 1}) &&
                    record_results::Records(store.Query(chart.Chart(), "Taiko", "", 0, 10)).size() == 2,
                "The next open migrates it.");
    }

    // Plays from before schema 8 get their version when their pattern is first seen: a replay played on the pattern
    // bytes the file still has, or no replay at all, takes the current version; a replay of other bytes stays hidden as
    // the previous version and goes with the next change.
    void TestChartVersionMigration()
    {
        const RecordedChart chart;
        const PlayRecordStore store(chart.Database());
        const auto database = chart.Database();
        const auto record = PlayRecord::From(*chart.Play());
        for (int i = 0; i < 3; ++i)
            record_results::Saved(store, record);
        const auto bytes = TryChartFileHash(chart.Chart()).value();
        const auto other = std::string(64, 'b');
        static_cast<void>(Sql(database, std::string(record_results::WithoutChartVersions) + "PRAGMA user_version=7;"
                                            "UPDATE Replays SET ChartHash = '" + bytes + "' WHERE PlayId = 1;"
                                            "UPDATE Replays SET ChartHash = '" + other + "' WHERE PlayId = 2;"
                                            "DELETE FROM Replays WHERE PlayId = 3"));
        Require(record_results::Records(store.Query(chart.Chart(), "Taiko", "", 0, 10)).empty(),
                "Before their pattern is seen, migrated plays are not read.");
        const ChartSighting seen{chart.Chart(), record.chartVersion};
        Require(!store.UpdateChartVersions({&seen, 1}), "The pattern is seen.");
        const auto shown = record_results::Records(store.Query(chart.Chart(), "Taiko", "", 0, 10));
        Require(shown.size() == 2 && shown[0].id == 3 && shown[1].id == 1,
                "The play on the same bytes and the play without a replay are shown; the other is hidden.");
        Require(!record_results::Replay(store.LoadReplay(2)) && record_results::Detail(store.LoadDetail(2)).empty(),
                "The hidden play's replay and detail are not read.");
        const auto versions =
            "SELECT CurrentVersion = '" + record.chartVersion + "', PreviousVersion FROM PatternVersions";
        Require(Sql(database, versions) == "1|earlier|",
                "The other bytes' play is the previous version, which no file can bring back.");
        Require(!store.UpdateChartVersions({&seen, 1}) && Sql(database, "SELECT COUNT(*) FROM Plays") == "3|",
                "Seeing the same version again changes nothing.");

        // The next version keeps the shown plays hidden and deletes the earlier one with its replay.
        const ChartSighting next{chart.Chart(), std::string(64, 'd')};
        Require(std::get<std::size_t>(store.CountDeletedBy(next)) == 1, "The earlier play is counted before it goes.");
        Require(!store.UpdateChartVersions({&next, 1}), "The pattern is seen changed.");
        Require(Sql(database, "SELECT Id FROM Plays ORDER BY Id; SELECT COUNT(*) FROM Replays") == "1|3|1|",
                "Only the plays of the version before remain, with their replays.");
        Require(record_results::Records(store.Query(chart.Chart(), "Taiko", "", 0, 10)).empty(),
                "None of them is read while the pattern is another version.");
    }

    // A play and its replay are written and deleted together, and a reused id never takes an old replay over.
    void TestReplayRecordStore()
    {
        const RecordedChart chart;
        const PlayRecordStore store(chart.Database());
        const auto database = chart.Database();
        const auto record = PlayRecord::From(*chart.Play());
        Require(record.replay && record.chartVersion.size() == 64,
                "A played chart file leaves a replay and its version.");
        record_results::Saved(store, record);
        record_results::Saved(store, record);
        const auto kept = record_results::Replay(store.LoadReplay(2));
        Require(kept && kept->data == record.replay->data,
                "The replay reads back byte for byte.");
        Require(record_results::Deleted(store.Delete(2)) && !record_results::Replay(store.LoadReplay(2)) && record_results::Replay(store.LoadReplay(1)),
                "Deleting a record deletes its replay and keeps the others.");
        auto without = record;
        without.replay.reset();
        record_results::Saved(store, without);
        Require(Sql(database, "SELECT MAX(Id) FROM Plays") == "2|" && !record_results::Replay(store.LoadReplay(2)),
                "A record that takes a deleted one's id takes no replay over.");
        Require(!record_results::Deleted(store.Delete(99)) && !record_results::Replay(store.LoadReplay(99)), "A missing record has no replay to delete or load.");

        // A replay that cannot be written takes its record back with it.
        static_cast<void>(Sql(database, "CREATE TRIGGER Refuse BEFORE INSERT ON Replays BEGIN SELECT RAISE(ABORT, 'no'); "
                                        "END"));
        const std::string counts = "SELECT COUNT(*) FROM Plays; SELECT COUNT(*) FROM PlayModeOptions";
        const auto before = Sql(database, counts);
        const auto refused = store.Save(record);
        Require(refused == std::string("no") && Sql(database, counts) == before,
                "A play and its replay are saved together or not at all.");

        // Saved and deleted over and over, the table keeps no row behind.
        static_cast<void>(Sql(database, "DROP TRIGGER Refuse"));
        for (int round = 0; round < 50; ++round)
        {
            record_results::Saved(store, record);
            Require(record_results::Deleted(store.Delete(chart.LatestRecord().id)), "Each saved record can be deleted.");
        }
        Require(Sql(database, "SELECT COUNT(*) FROM Replays") == "1|", "Only the first record's replay is left.");

        Require(!PlayRecord::From(*chart.Play(true)).replay,
                "A play that dropped its replay is recorded without one.");
        auto loaded = TaikoMode{}.CreateSession(MakeLongPattern(TaikoNoteType::Roll));
        ScriptedAttempt fromDocument(std::move(loaded.session));
        Require(!PlayRecord::From(*fromDocument.End(PlayEndReason::Interrupted, {})).replay,
                "A session that came from no file leaves no replay to keep.");
    }
} // namespace tests
