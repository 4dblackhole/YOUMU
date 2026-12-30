#include "Catalog/ChartHash.h"
#include "Catalog/SongCatalog.h"
#include "Editing/ChartEditor.h"
#include "Mode/PlayGameModeFactory.h"
#include "Parsing/ChartParser.h"
#include "Records/PlayRecordStore.h"
#include "TestCases.h"
#include "TestSupport.h"
#include "Utility/SharedFile.h"
#include "../../RecordStoreResults.h"
#include <array>
#include <cctype>
#include <chrono>
#include <format>
#include <iostream>
#include <memory>
#include <thread>
#include <winsqlite/winsqlite3.h>
#pragma comment(lib, "winsqlite3.lib")

// Records belong to a chart version (DATA-01.15): a chart's are those of the version its files have, in any folder; one
// previous version's stay hidden, and older ones are deleted once no path keeps them.
namespace tests
{
    namespace
    {
        [[nodiscard]] std::string Version(const char letter)
        {
            return std::string(64, letter);
        }
        // The first value of the first row `sql` gives, as text ("" without a row).
        std::string Scalar(const std::filesystem::path &database, const std::string &sql)
        {
            sqlite3 *raw{};
            const int opened = sqlite3_open16(database.c_str(), &raw);
            const std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)> db(raw, sqlite3_close_v2);
            Require(opened == SQLITE_OK, "The record database opens.");
            sqlite3_stmt *statement{};
            Require(sqlite3_prepare_v2(raw, sql.c_str(), -1, &statement, nullptr) == SQLITE_OK, "The SQL runs: " + sql);
            const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> owned(statement, sqlite3_finalize);
            if (sqlite3_step(statement) != SQLITE_ROW)
                return {};
            const auto *text = sqlite3_column_text(statement, 0);
            return text ? reinterpret_cast<const char *>(text) : "NULL";
        }

        void Run(const std::filesystem::path &database, const std::string &sql)
        {
            sqlite3 *raw{};
            const int opened = sqlite3_open16(database.c_str(), &raw);
            const std::unique_ptr<sqlite3, decltype(&sqlite3_close_v2)> db(raw, sqlite3_close_v2);
            Require(opened == SQLITE_OK && sqlite3_exec(raw, sql.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK,
                    "The fixture SQL runs.");
        }
        // How the store keys a pattern path: canonical, lower case (ASCII here).
        std::string KeyOf(const std::filesystem::path &path)
        {
            auto key = std::filesystem::weakly_canonical(path).lexically_normal().generic_string();
            for (auto &ch : key)
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return key;
        }

        // One pattern file and its own record database, with records made by hand.
        class VersionedPattern final
        {
          public:
            explicit VersionedPattern(std::string_view name) : folder_(name)
            {
                WriteTextFile(Chart(), "Version: 1\nMode: Taiko\n[Pattern]\n0/1,1,0\n");
            }
            [[nodiscard]] std::filesystem::path Chart() const { return folder_.Path() / "chart.ymp"; }
            [[nodiscard]] std::filesystem::path Database() const { return folder_.Path() / "plays.sqlite3"; }
            [[nodiscard]] PlayRecordStore Store() const { return PlayRecordStore(Database()); }
            // A finished play of `version` with a detail, judgement counts, a replay and its mode's option rows.
            void Save(const std::string &version, std::string mode = "Taiko") const
            {
                PlayRecord record;
                record.patternPath = Chart();
                record.mode = std::move(mode);
                record.chartVersion = version;
                record.totalNotes = record.processedNotes = 1;
                record.completed = record.cleared = true;
                record.detail = "detail";
                record.judgements = {{"Judgements.MAX", 1}};
                record.replay = RecordedReplay{std::vector<std::byte>(16, std::byte{3})};
                record_results::Saved(Store(), record);
            }
            void See(const std::string &version) const
            {
                const ChartSighting sighting{Chart(), version};
                Require(!Store().UpdateChartVersions({&sighting, 1}), "The pattern's version is applied.");
            }
            [[nodiscard]] std::size_t Shown(std::string_view mode = "Taiko") const
            {
                const auto current = Scalar(Database(), "SELECT CurrentVersion FROM PatternVersions");
                return record_results::Records(Store().Query({Chart(), current}, mode, "", 0, 100)).size();
            }
            [[nodiscard]] std::string Count(const std::string &table) const
            {
                return Scalar(Database(), "SELECT COUNT(*) FROM " + table);
            }
            // The first letter of the current version and of the previous one ('-' for none).
            [[nodiscard]] std::string Versions() const
            {
                return Scalar(Database(), "SELECT substr(CurrentVersion, 1, 1) || "
                                          "IFNULL(substr(PreviousVersion, 1, 1), '-') FROM PatternVersions");
            }
            [[nodiscard]] std::size_t DeletedBy(const std::string &version) const
            {
                return record_results::Expect(Store().CountDeletedBy({Chart(), version}));
            }

          private:
            TemporaryDirectory folder_;
        };
    } // namespace

    // The version sequences of the design (A* = A was played): what is shown, kept hidden and deleted at each step, and
    // that a hidden record's detail and replay are hidden with it.
    void TestChartVersionTransitions()
    {
        const auto a = Version('a'), b = Version('b'), c = Version('c');
        {
            const VersionedPattern pattern("youmu-versions-back");
            pattern.Save(a);
            pattern.Save(a);
            Require(pattern.Shown() == 2 && pattern.Versions() == "a-", "The first records make the pattern's row.");
            pattern.See(a);
            Require(pattern.Shown() == 2 && pattern.Count("Plays") == "2", "The same version changes nothing.");
            pattern.See(b);
            Require(pattern.Shown() == 0 && pattern.Count("Plays") == "2" && pattern.Versions() == "ba",
                    "A* -> B: A's records are hidden, not deleted.");
            Require(record_results::Detail(pattern.Store().LoadDetail(1)).empty(),
                    "A hidden record's detail is not read either.");
            Require(!record_results::Replay(pattern.Store().LoadReplay(1)), "Nor its replay.");
            Require(pattern.DeletedBy(c) == 0, "B was not played, so going on to C would delete nothing.");
            pattern.See(a);
            Require(pattern.Shown() == 2 && pattern.Versions() == "a-",
                    "A* -> B -> A: A's records come back and nothing is the previous version.");
            Require(record_results::Detail(pattern.Store().LoadDetail(1)) == "detail" &&
                        record_results::Replay(pattern.Store().LoadReplay(1)).has_value(),
                    "Shown again, a record's detail and replay are read again.");

            pattern.See(b);
            pattern.Save(b);
            Require(pattern.Shown() == 1 && pattern.Versions() == "ba", "B is played: its record is the one shown.");
            Require(pattern.DeletedBy(a) == 0 && pattern.DeletedBy(c) == 2 && pattern.DeletedBy(b) == 0,
                    "Only a third version would delete records: A's two.");
            pattern.See(a);
            Require(pattern.Shown() == 2 && pattern.Versions() == "ab", "A* -> B* -> A: A is shown, B is kept hidden.");
            pattern.See(c);
            Require(pattern.Shown() == 0 && pattern.Versions() == "ca" && pattern.Count("Plays") == "2",
                    "A* -> B* -> A -> C: A, current just before, is kept; B is deleted.");
            Require(pattern.Count("Replays") == "2" && pattern.Count("PlayModeOptions") == "2",
                    "A deleted record's replay and option rows go with it.");
            Require(pattern.Count("PlayJudgements") == "2", "So do its judgement counts.");
            pattern.See(a);
            Require(pattern.Shown() == 2 && pattern.Versions() == "a-", "Going back to A shows its records again.");
        }
        {
            const VersionedPattern pattern("youmu-versions-again");
            pattern.Save(a);
            pattern.See(b);
            pattern.Save(b);
            pattern.See(a);
            pattern.See(b);
            Require(pattern.Shown() == 1 && pattern.Versions() == "ba", "A* -> B* -> A -> B: B is shown, A hidden.");
            pattern.See(c);
            Require(pattern.Shown() == 0 && pattern.Versions() == "cb" && pattern.Count("Plays") == "1",
                    "A* -> B* -> A -> B -> C: B is kept and A deleted.");
        }
        {
            const VersionedPattern pattern("youmu-versions-unplayed");
            pattern.Save(a);
            pattern.See(b);
            pattern.See(c);
            Require(pattern.Versions() == "ca" && pattern.Count("Plays") == "1",
                    "A* -> B -> C: B was not played, so A stays the previous version.");
            pattern.See(a);
            Require(pattern.Shown() == 1, "Going back to A after two unplayed versions shows its record.");
        }
        {
            // A result is saved for files the scan has not seen yet: the save moves the pattern itself.
            const VersionedPattern pattern("youmu-versions-played");
            pattern.Save(a);
            pattern.Save(a, "Drum");
            pattern.Save(b);
            Require(pattern.Shown() == 1 && pattern.Shown("Drum") == 0 && pattern.Versions() == "ba",
                    "A play of a new version hides the old ones of every mode.");
            pattern.Save(c);
            Require(pattern.Shown() == 1 && pattern.Versions() == "cb" && pattern.Count("Plays") == "2",
                    "A play of a third version deletes the first.");
        }
        {
            const VersionedPattern pattern("youmu-versions-none");
            Require(!pattern.Store().UpdateChartVersions({}) && !std::filesystem::exists(pattern.Database()),
                    "Without a database nothing is made.");
            pattern.Save(a);
            const VersionedPattern other("youmu-versions-other");
            const std::array sightings{ChartSighting{other.Chart(), b}, ChartSighting{pattern.Chart(), {}},
                                       ChartSighting{pattern.Chart() / "missing.ymp", b}};
            Require(!pattern.Store().UpdateChartVersions(sightings), "Sightings with nothing to keep are skipped.");
            Require(pattern.Shown() == 1 && pattern.Count("PatternVersions") == "1",
                    "A pattern without records gets no row, and an unknown version changes nothing.");
        }
    }

    // The scan, a play and an editor save name the same files with the same version, and a byte of either file is a
    // new version.
    void TestChartVersionSources()
    {
        const TemporaryDirectory folder("youmu-version-sources");
        const auto root = folder.Path() / "Songs";
        const auto set = root / "Song" / "Chart" / "Set";
        const auto pattern = set / "chart.ymp", effect = set / "chart.yme";
        WriteTextFile(root / "Song" / "Music" / "song.ymm", "Version: 1\nMusic Name 1: Song\n");
        WriteTextFile(pattern, "Version: 1\nEffect file: chart.yme\nPattern Name: P\nMode: Taiko\nBase BPM: 120\n"
                               "[Pattern]\n0/1,1,0\n1/4,2,0\n");
        WriteTextFile(effect, "Version: 1\n[Speed]\n1, 0/4, #OverallSpeed, Value=2\n");
        auto catalog = SongCatalog::MetadataIndex(std::nullopt, CountPlayableNotes);
        const auto scanned = [&]
        {
            const auto result = catalog.Load(root);
            Require(result.PatternCount() == 1, "The fixture song is listed.");
            return ChartVersionOf(result.songs.front().patterns.front());
        };
        const auto expected = [&]
        {
            return ChartVersionOf(TryChartFileHash(pattern).value(), TryChartFileHash(effect).value());
        };
        const auto played = [&]
        {
            const auto loaded = TaikoMode{}.LoadSession(pattern);
            Require(loaded.Succeeded(), "The fixture chart plays.");
            return loaded.session->ChartVersion();
        };
        const auto first = scanned();
        Require(first && first == expected() && played() == first, "The scan and a play give the same version.");
        Require(first != ChartVersionOf(TryChartFileHash(pattern).value(), std::nullopt),
                "The effect file is part of the version.");

        const auto changedAt = std::filesystem::last_write_time(effect);
        WriteTextFile(effect, "Version: 1\n[Speed]\n1, 0/4, #OverallSpeed, Value=3\n");
        std::filesystem::last_write_time(effect, changedAt + std::chrono::seconds{2});
        const auto second = scanned();
        Require(second && second != first, "One changed YME value is a new version for the scan, through its cache.");
        Require(second == expected() && played() == second, "The scan and a play agree on the new version.");

        ChartParser parser;
        auto document = parser.ParsePatternFile(pattern);
        auto effects = parser.ParseEffectFile(effect);
        auto created = ChartEditor::TryCreate(std::move(document.document), std::move(effects.document));
        auto &editor = std::get<ChartEditor>(created);
        Require(!editor.SavedChartVersion(), "A save without an edit writes neither file and names no version.");
        Require(!editor.AddNote({3, {}}, 1), "The fixture takes an edit.");
        const auto saving = editor.SavedChartVersion();
        Require(!editor.Save() && saving == expected() && saving == scanned(),
                "An editor save names the version of the files it leaves, as the scan reads them.");
        SongCatalogPattern unread;
        unread.patternPath = pattern;
        unread.effectPath = effect;
        unread.chartHash = TryChartFileHash(pattern);
        Require(!ChartVersionOf(unread), "A pattern whose YME could not be hashed has no version.");
    }

    // A chart the editor saves while a play loads it: the play's version names the notes and the effects it has.
    void TestPlayOfSavedChart()
    {
        const TemporaryDirectory folder("youmu-version-saved");
        const auto pattern = folder.Path() / "chart.ymp", effect = folder.Path() / "chart.yme";
        constexpr std::size_t Versions = 2;
        // The version of each file shows in the play: the notes of a pattern and the speed of an effect file.
        std::array<std::string, Versions> patterns, effects;
        const auto speedOf = [](const std::size_t version) { return static_cast<double>(version + 2); };
        for (std::size_t version = 0; version < Versions; ++version)
        {
            patterns[version] = "Version: 1\nEffect file: chart.yme\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n";
            patterns[version] += version == 0 ? "" : "1/4,2,0\n";
            effects[version] = std::format("Version: 1\n[Speed]\n1, 0/4, #OverallSpeed, Value={}\n", speedOf(version));
        }
        const auto save = [&](const std::size_t version) {
            const bool saved = !ReplaceWholeFile(pattern, {patterns[version % Versions]}) &&
                               !ReplaceWholeFile(effect, {effects[version % Versions]});
            return saved;
        };
        Require(save(0), "The chart is written.");
        constexpr int Loads = 1'000;
        constexpr RhythmTime Later{std::chrono::seconds{10}};
        std::array<int, Versions> played{};
        int wrong = 0;
        {
            const std::jthread editor([&](const std::stop_token stop) {
                for (std::size_t version = 1; !stop.stop_requested(); ++version)
                    static_cast<void>(save(version));
            });
            for (int load = 0; load < Loads; ++load)
            {
                const auto loaded = TaikoMode{}.LoadSession(pattern);
                Require(loaded.Succeeded(), "The chart plays while it is saved.");
                const std::size_t notes = loaded.session->PlayableNoteCount() - 1;
                const std::size_t speed = loaded.session->OverallSpeedAt(Later) == speedOf(0) ? 0 : 1;
                const auto version = ChartVersionOf(ChartBytesHash(patterns.at(notes)).value(), ChartBytesHash(effects[speed]).value());
                wrong += loaded.session->ChartVersion() == version ? 0 : 1;
                ++played[notes];
            }
        }
        Require(wrong == 0, std::format("{} of {} plays have the version of another chart.", wrong, Loads));
        Require(std::ranges::min(played) > 0, "Both charts were played.");
    }

    // Many patterns and records: a scan's update reads its rows once and only changed patterns write; a pattern that
    // changes version again and again keeps at most two versions of records.
    void TestChartVersionStress()
    {
        const TemporaryDirectory folder("youmu-version-stress");
        const auto database = folder.Path() / "plays.sqlite3";
        constexpr int Patterns = 1000, RecordsEach = 100, Changed = 100;
        const PlayRecordStore store(database);
        // One saved record makes the schema; SQL copies it into every pattern's records and rows, then it goes.
        PlayRecord seed;
        seed.patternPath = folder.Path() / "seed.ymp";
        seed.mode = "Taiko";
        seed.chartVersion = Version('a');
        seed.totalNotes = seed.processedNotes = 1;
        record_results::Saved(store, seed);
        const auto prefix = KeyOf(folder.Path()) + "/p";
        Run(database, "WITH RECURSIVE n(i) AS (SELECT 0 UNION ALL SELECT i + 1 FROM n WHERE i < " +
                          std::to_string(Patterns * RecordsEach - 1) +
                          ") INSERT INTO Plays (PlayedAt, Pattern, Mode, Accuracy, TotalNotes, ProcessedNotes, "
                          "Completed, Cleared, PauseMenuUsed, JudgeLevel, ScrollSpeed, ScrollUnit, "
                          "IgnoreScrollEffects, Metronome, Mirror, Random, RandomSeed, RandomProbability, Accelerate, "
                          "PreserveMusicPitch, PreserveHitSoundPitch, JudgeOverride, GlobalOffset, Score, "
                          "MaximumCombo, HpGauge, Detail, ChartVersion) SELECT PlayedAt, '" + prefix + "' || (i / " +
                          std::to_string(RecordsEach) +
                          ") || '.ymp', Mode, Accuracy, TotalNotes, ProcessedNotes, Completed, Cleared, PauseMenuUsed, "
                          "JudgeLevel, ScrollSpeed, ScrollUnit, IgnoreScrollEffects, Metronome, Mirror, Random, "
                          "RandomSeed, RandomProbability, Accelerate, PreserveMusicPitch, PreserveHitSoundPitch, "
                          "JudgeOverride, GlobalOffset, Score, MaximumCombo, HpGauge, Detail, ChartVersion "
                          "FROM Plays, n WHERE Plays.Id = 1;"
                          "INSERT INTO PatternVersions (Pattern, CurrentVersion) SELECT DISTINCT Pattern, ChartVersion "
                          "FROM Plays WHERE Id > 1;"
                          "DELETE FROM PlayModeOptions; DELETE FROM PatternVersions WHERE Pattern = '" +
                          KeyOf(seed.patternPath) + "';"
                          "DELETE FROM Plays WHERE Id = 1");
        std::vector<ChartSighting> sightings;
        for (int p = 0; p < Patterns; ++p)
            sightings.push_back({folder.Path() / ("p" + std::to_string(p) + ".ymp"),
                                 p < Changed ? Version('b') : Version('a')});
        // The Songs folder has ten times as many patterns without records.
        for (int p = 0; p < Patterns * 10; ++p)
            sightings.push_back({folder.Path() / ("unplayed" + std::to_string(p) + ".ymp"), Version('d')});
        const auto started = std::chrono::steady_clock::now();
        Require(!store.UpdateChartVersions(sightings), "A scan's update of many patterns works.");
        const auto elapsed = std::chrono::steady_clock::now() - started;
        std::cout << "  chart versions: " << sightings.size() << " sightings, " << Patterns * RecordsEach
                  << " records in " << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()
                  << " ms\n";
        Require(Scalar(database, "SELECT COUNT(*) FROM VisiblePlays") ==
                    std::to_string((Patterns - Changed) * RecordsEach) &&
                    Scalar(database, "SELECT COUNT(*) FROM Plays") == std::to_string(Patterns * RecordsEach),
                "Changed patterns hide their records and keep them.");
        Require(elapsed < std::chrono::seconds{10}, "The update stays well under the time a scan takes.");

        const VersionedPattern pattern("youmu-version-flips");
        for (int round = 0; round < 300; ++round)
        {
            const auto version = Version(static_cast<char>('a' + round % 3));
            pattern.Save(version);
            pattern.See(Version(static_cast<char>('a' + (round + 1) % 3)));
            Require(std::stoi(pattern.Count("Plays")) <= 2 && pattern.Count("Replays") == pattern.Count("Plays"),
                    "Flipping versions keeps at most two versions' records, each with its replay.");
        }
    }

    // A chart in another folder is the same chart: moved, copied, on a drive that is away, edited at one place only.
    void TestRecordsFollowChart()
    {
        const TemporaryDirectory folder("youmu-records-follow");
        const auto a = Version('a'), b = Version('b'), c = Version('c'), d = Version('d');
        const auto home = folder.Path() / "Songs" / "chart.ymp", other = folder.Path() / "Other" / "chart.ymp";
        int databases = 0;
        const auto fresh = [&] { return folder.Path() / ("plays" + std::to_string(databases++) + ".sqlite3"); };
        const auto save = [](const PlayRecordStore &store, const std::filesystem::path &pattern, const std::string &version)
        {
            PlayRecord record;
            record.patternPath = pattern;
            record.mode = "Taiko";
            record.chartVersion = version;
            record.totalNotes = record.processedNotes = 1;
            record.detail = "detail";
            record.replay = RecordedReplay{std::vector<std::byte>(16, std::byte{3})};
            return record_results::Saved(store, record);
        };
        const auto shown = [](const PlayRecordStore &store, const std::filesystem::path &pattern, const std::string &version)
        { return record_results::Records(store.Query({pattern, version}, "Taiko", "", 0, 100)); };
        const auto see = [](const PlayRecordStore &store, const std::vector<ChartSighting> &charts)
        { Require(!store.UpdateChartVersions(charts), "The scan's charts are applied."); };
        {
            const auto database = fresh();
            const PlayRecordStore store(database);
            const auto id = save(store, home, a);
            const auto moved = shown(store, other, a);
            Require(moved.size() == 1 && moved.front().patternPath == other, "A moved chart shows its records, as its own.");
            Require(record_results::Detail(store.LoadDetail(id)) == "detail" && record_results::Replay(store.LoadReplay(id)),
                    "They open, before a scan has seen the new place too.");
            Require(record_results::Expect(store.PositionOf({other, a}, "Taiko", "", id)) == 0, "They have their place in its list.");
            Require(shown(store, other, {}).empty() && shown(store, other, b).empty(), "Another chart there has none.");
            see(store, {{other, a}});
            see(store, {{other, b}});
            Require(shown(store, other, b).empty() && shown(store, home, a).size() == 1, "Edited there, it hides them there.");
            save(store, other, b);
            see(store, {{other, c}});
            see(store, {{other, d}});
            Require(record_results::Expect(store.CountDeletedBy({other, a})) == 0 && shown(store, home, a).size() == 1,
                    "The path it was moved from still keeps them: its file may only be away.");
            Require(Scalar(database, "SELECT COUNT(*) FROM Plays") == "2", "Nothing was deleted.");
        }
        {
            // A copy keeps the records that the edited original lets go, until the copy lets them go as well.
            const auto database = fresh();
            const PlayRecordStore store(database);
            save(store, home, a);
            see(store, {{home, a}, {other, a}});
            Require(Scalar(database, "SELECT COUNT(*) FROM PatternVersions") == "2", "The copy is known once it is seen.");
            see(store, {{home, b}, {other, a}});
            save(store, home, b);
            Require(record_results::Expect(store.CountDeletedBy({home, c})) == 0, "A save asks about no record the copy keeps.");
            see(store, {{home, c}, {other, a}});
            Require(shown(store, other, a).size() == 1, "Two versions on, the copy still shows its records.");
            see(store, {{home, c}, {other, d}});
            save(store, other, d);
            Require(Scalar(database, "SELECT COUNT(*) FROM Plays") == "3", "Hidden there, they are the previous version's.");
            Require(record_results::Expect(store.CountDeletedBy({other, b})) == 1, "The next edit would delete them.");
            see(store, {{home, c}, {other, b}});
            Require(Scalar(database, "SELECT COUNT(*) FROM Plays WHERE ChartVersion='" + a + "'") == "0" &&
                        Scalar(database, "SELECT COUNT(*) FROM Plays") == "2" &&
                        Scalar(database, "SELECT COUNT(*) FROM Replays") == "2",
                    "Now no path keeps them, and they go with their replays.");
            Require(shown(store, other, b).size() == 1, "The copy shows the records played at the original with its bytes.");
        }
        {
            // One scan sees the original two versions on and, for the first time, a copy with the oldest bytes.
            const PlayRecordStore store(fresh());
            save(store, home, a);
            save(store, home, b);
            see(store, {{home, c}, {other, a}});
            Require(shown(store, other, a).size() == 1, "The copy keeps its records whatever the scan's order.");
        }
        {
            // Builds that find records by path use the same database: what is saved here they show, and a database of
            // theirs, without the index, reads the same, also when it cannot be written.
            const auto database = fresh();
            const PlayRecordStore store(database);
            save(store, home, a);
            see(store, {{other, a}});
            save(store, other, a);
            Require(Scalar(database, "PRAGMA user_version") == "10" &&
                        Scalar(database, "SELECT COUNT(*) FROM VisiblePlays WHERE Pattern='" + KeyOf(other) + "'") == "1" &&
                        Scalar(database, "SELECT COUNT(*) FROM VisiblePlays WHERE Pattern='" + KeyOf(home) + "'") == "1",
                    "By path each place has the record played there.");
            Require(shown(store, home, a).size() == 2, "By version both are the chart's.");
            Run(database, "DROP INDEX ChartPlays");
            std::filesystem::permissions(database, std::filesystem::perms::owner_write, std::filesystem::perm_options::remove);
            Require(shown(store, home, a).size() == 2, "A database that cannot be written is read.");
            std::filesystem::permissions(database, std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
            Require(shown(store, home, a).size() == 2 &&
                        Scalar(database, "SELECT COUNT(*) FROM sqlite_master WHERE name='ChartPlays'") == "1",
                    "One that can be gets the index.");
        }
        {
            // Two copies edited and played in turn: a record goes only when neither path has its version.
            const auto database = fresh();
            const PlayRecordStore store(database);
            const std::array paths{home, other};
            for (int round = 0; round < 200; ++round)
            {
                const auto &path = paths[round % 2];
                const auto version = Version(static_cast<char>('a' + (round * 7 + round / 3) % 5));
                see(store, {{path, version}});
                if (round % 3 != 2)
                    save(store, path, version);
                Require(Scalar(database, "SELECT COUNT(*) FROM Plays WHERE NOT EXISTS(SELECT 1 FROM PatternVersions WHERE "
                                         "Plays.ChartVersion IN (CurrentVersion, PreviousVersion))") == "0" &&
                            Scalar(database, "SELECT COUNT(DISTINCT ChartVersion) <= 4 FROM Plays") == "1",
                        "Every record left belongs to a version some path keeps.");
            }
        }
    }
} // namespace tests
