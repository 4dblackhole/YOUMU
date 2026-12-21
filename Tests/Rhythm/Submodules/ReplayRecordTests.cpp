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

    // Replays live in their own table (schema 6): 5 -> 6 (and on to 7) keeps every record and leaves schema 5 when it
    // fails.
    void TestReplaySchemaMigration()
    {
        const RecordedChart chart;
        const PlayRecordStore store(chart.Database());
        const auto database = chart.Database();
        const auto record = PlayRecord::From(*chart.Play());
        record_results::Saved(store, record);
        record_results::Saved(store, record);
        Require(Sql(database, "PRAGMA user_version") == "7|", "A new database starts at schema 7.");

        // A schema 5 database is this one without the tables of schemas 6 and 7.
        const std::string everything = "SELECT * FROM Plays ORDER BY Id; SELECT * FROM PlayModeOptions ORDER BY PlayId;"
                                       "SELECT sql FROM sqlite_master WHERE tbl_name NOT IN ('Replays', 'PlayJudgements') "
                                       "ORDER BY name";
        static_cast<void>(Sql(database, "DROP TABLE Replays; DROP TABLE PlayJudgements; PRAGMA user_version=5"));
        const auto before = Sql(database, everything);
        Require(record_results::Records(store.Query(chart.Chart(), "Taiko", "", 0, 10)).size() == 2, "The migrated records are read.");
        Require(Sql(database, "PRAGMA user_version") == "7|" && Sql(database, everything) == before,
                "Schema 5 -> 6 -> 7 changes no record, option row or other table.");
        Require(Sql(database, "SELECT COUNT(*) FROM Replays") == "0|" && !record_results::Replay(store.LoadReplay(1)),
                "Records made before schema 6 have no replay.");
        record_results::Saved(store, record);
        Require(record_results::Replay(store.LoadReplay(3)).has_value(), "A play after the migration keeps its replay.");

        // Another program holds the write lock: the migration gives up and changes nothing.
        static_cast<void>(Sql(database, "DELETE FROM Plays WHERE Id = 3; DELETE FROM PlayModeOptions WHERE PlayId = 3;"
                                        "DELETE FROM PlayJudgements WHERE PlayId = 3; DROP TABLE Replays;"
                                        "DROP TABLE PlayJudgements; PRAGMA user_version=5"));
        {
            const auto busy = OpenDatabase(database);
            Require(sqlite3_exec(busy.get(), "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK,
                    "The other connection takes the write lock.");
            Require(!record_results::RecordProblem(store.Query(chart.Chart(), "Taiko", "", 0, 10)).empty(),
                    "A migration that cannot write reports it.");
        }
        Require(Sql(database, "PRAGMA user_version") == "5|" && Sql(database, everything) == before,
                "A failed migration leaves schema 5 and its records.");
        Require(record_results::Records(store.Query(chart.Chart(), "Taiko", "", 0, 10)).size() == 2, "The next open migrates it.");
    }

    // A play and its replay are written and deleted together, and a reused id never takes an old replay over.
    void TestReplayRecordStore()
    {
        const RecordedChart chart;
        const PlayRecordStore store(chart.Database());
        const auto database = chart.Database();
        const auto record = PlayRecord::From(*chart.Play());
        Require(record.replay && record.replay->chartHash.size() == 64, "A played chart file leaves a replay.");
        record_results::Saved(store, record);
        record_results::Saved(store, record);
        const auto kept = record_results::Replay(store.LoadReplay(2));
        Require(kept && kept->chartHash == record.replay->chartHash && kept->data == record.replay->data,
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
