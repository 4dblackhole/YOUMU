#include "App/FileAccess.h"
#include "App/SqliteAccess.h"
#include "Catalog/ChartHash.h"
#include "ChartBuilder.h"
#include "Difficulty/ChartDifficulties.h"
#include "Difficulty/DifficultyDetails.h"
#include "Difficulty/SongDifficulties.h"
#include "Mode/PlayGameModeFactory.h"
#include "../../SongSelectionEdits.h"
#include "Taiko/TaikoModeOptions.h"
#include <format>
#include <limits>
#include <numeric>
#include <sstream>
#include <thread>

// How the game measures and keeps a chart's difficulty (YOUMU.Difficulty, Client/Difficulty). The calculation itself is
// the RhythmDifficulty module's and tested there.
namespace tests
{
    namespace
    {
        // How long a test waits for the next value. No test passes or fails by how fast the computer or its timer is: it
        // waits for what happens (a value, a measurement that began or ended), and this only ends one that hangs.
        constexpr auto Patience = std::chrono::seconds{60};
        constexpr double Frame = 1.0 / 60.0;

        // A stream of single notes at 16th notes of 120 BPM and up, `seed` making its colours and so its bytes its own.
        [[nodiscard]] std::string ChartText(const std::size_t notes, const std::size_t seed, const double judgeLevel = 50)
        {
            std::string text = std::format("Version: 1\nPattern Name: {}\nBase BPM: 170\n[Difficulty]\nMode: Taiko\n"
                                           "JudgeLevel: {:.2f}\n[Pattern]\n", seed, judgeLevel);
            constexpr std::size_t PerMeasure = 16;
            for (std::size_t note = 0; note < notes; ++note)
            {
                text += std::format("{}/16,{},0\n", note % PerMeasure, (note * (seed + 3) / 5) % 2 + 1);
                if (note % PerMeasure == PerMeasure - 1)
                    text += "--\n";
            }
            return text;
        }
        [[nodiscard]] PatternDocument ParsedChart(const std::string &text)
        {
            auto parsed = ChartParser{}.ParsePattern(text);
            Require(parsed.diagnostics.empty(), "The test chart has no problem.");
            return std::move(parsed.document);
        }
        [[nodiscard]] DifficultyChart WriteChart(const std::filesystem::path &file, const std::string &text)
        {
            WriteTextFile(file, text);
            const auto pattern = ParsedChart(text);
            return {file, {TryChartFileHash(file).value(), DifficultyWindows::At(pattern.judgementLevel)},
                    pattern.notes.size()};
        }
        [[nodiscard]] DifficultyValues MeasuredValues(const DifficultyRules &rules, const PatternDocument &pattern)
        {
            auto result = rules.Measure(pattern, {});
            Require(std::holds_alternative<DifficultyValues>(result), "The chart is measured.");
            return std::get<DifficultyValues>(std::move(result));
        }
        [[nodiscard]] ChartDifficulty Measured(const DifficultyRules &rules, const PatternDocument &pattern)
        {
            return MeasuredValues(rules, pattern).difficulty;
        }
        // The lowest total of the ways of playing the assumption holds: what the song list shows for it.
        [[nodiscard]] double Easiest(const std::vector<StyleGrades> &grades, const DifficultyTool tool,
                                     const DifficultyStrokes strokes, const std::size_t goal)
        {
            double lowest = std::numeric_limits<double>::infinity();
            const auto styles = DifficultyRules::Styles();
            for (std::size_t style = 0; style < styles.size(); ++style)
                if (styles[style].tool == tool && styles[style].strokes <= strokes)
                    lowest = std::min(lowest, grades[style][goal].total);
            return lowest;
        }
        [[nodiscard]] DifficultyRules ChangedRules()
        {
            // Any number the module reads; a line it does not know would change nothing.
            std::istringstream parameters("goal_even_count = 50\n");
            return DifficultyRules::Read(parameters);
        }

        // Polls like a frame does, keeping the order the values came in. Values of one Poll have no order among them, so a
        // test lists its charts in the order it expects and asks for InOrder.
        class Watcher final
        {
          public:
            Watcher(ChartDifficulties &difficulties, std::vector<DifficultyChart> charts)
                : difficulties_(difficulties), charts_(std::move(charts)) {}
            template <class Done> void Until(const std::string &what, const Done done)
            {
                auto deadline = std::chrono::steady_clock::now() + Patience;
                while (!done())
                {
                    Require(std::chrono::steady_clock::now() < deadline, what + ": it does not come.");
                    const auto before = order.size();
                    Look();
                    if (order.size() != before)
                        deadline = std::chrono::steady_clock::now() + Patience;
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
            }
            void Look()
            {
                const auto news = difficulties_.Poll();
                settled += news.settled ? 1U : 0U;
                if (news.problem)
                    problems.push_back(*news.problem);
                for (std::size_t i = 0; !news.charts.empty() && i < charts_.size(); ++i)
                    if (Has(i) && std::ranges::find(order, i) == order.end())
                        order.push_back(i);
            }
            [[nodiscard]] bool InOrder() const
            {
                return order.size() == charts_.size() && std::ranges::is_sorted(order);
            }
            [[nodiscard]] bool Measures(const std::size_t chart) const
            {
                return difficulties_.Measuring() == charts_[chart].key;
            }
            void UntilMeasuring(const std::size_t chart)
            {
                Until("the measurement", [&] { return Measures(chart); });
            }
            [[nodiscard]] bool Has(const std::size_t chart) const
            {
                return difficulties_.Find(charts_[chart].key) != nullptr;
            }
            void UntilAll()
            {
                Until("every value", [this] { return order.size() == charts_.size(); });
            }
            void Rest(const std::size_t chart)
            {
                for (double seconds = 0; seconds <= ChartDifficulties::ChoiceRestSeconds + 2 * Frame; seconds += Frame)
                    difficulties_.Choose(charts_[chart].key, Frame);
            }
            std::vector<std::size_t> order;
            std::vector<std::string> problems;
            std::size_t settled{};

          private:
            ChartDifficulties &difficulties_; // The test's, which outlives this.
            std::vector<DifficultyChart> charts_;
        };

        [[nodiscard]] std::string Listed(const PatternDocument &pattern)
        {
            const auto notes = TaikoMode{}.PlayedNotes(pattern);
            Require(notes.has_value(), "Taiko lists the notes of a playable chart.");
            std::string text;
            for (const auto &note : *notes)
                text += std::format("{}:{}{} ", note.time.count(), note.keyType,
                                    note.end ? std::format("-{}", note.end->count()) : std::string{});
            return text;
        }
        void RequirePlayedCount(const PatternDocument &pattern, const std::string &name)
        {
            const auto played = TaikoMode{}.PlayedNotes(pattern).value();
            const auto session = TaikoMode{}.CreateSession(pattern);
            Require(session.Succeeded() && session.session->PlayableNoteCount() == played.size(),
                    name + ": the measured notes are the played ones.");
        }
    } // namespace

    void TestPlayedNotes()
    {
        using namespace std::chrono_literals;
        ChartBuilder all;
        std::string expected;
        auto at = RhythmTime{};
        for (const auto &definition : TaikoNoteDefinitions)
        {
            at += 500ms;
            const auto type = static_cast<int>(definition.type);
            if (definition.longNote)
                all.Long(definition.type, at, at + 250ms, {"Action=Don", "HitCount=4", "TickDivision=16"});
            else
                all.Tap(definition.type, at);
            expected += definition.longNote ? std::format("{}:{}-{} ", at.count(), type, (at + 250ms).count())
                                            : std::format("{}:{} ", at.count(), type);
        }
        // A changed list means other difficulties for the same files: raise DifficultyNotesRevision with it.
        Require(Listed(all.Pattern()) == expected, "Every note type is listed with its time: " + Listed(all.Pattern()));
        RequirePlayedCount(all.Pattern(), "Every type");

        ChartBuilder inside;
        inside.Head(TaikoNoteType::Roll, 0ms, {}).Tap(TaikoNoteType::Don, 100ms).Tail(TaikoNoteType::Roll, 200ms);
        inside.Tap(TaikoNoteType::Kat, 200ms).Tap(TaikoNoteType::Don, 300ms).Tail(TaikoNoteType::Balloon, 400ms);
        Require(Listed(inside.Pattern()) == "0:11-200000 200000:2 300000:1 ",
                "A note inside a roll and an end without a head are not played: " + Listed(inside.Pattern()));
        RequirePlayedCount(inside.Pattern(), "Inside a roll");

        ChartBuilder unended;
        unended.Tap(TaikoNoteType::Don, 0ms).Head(TaikoNoteType::Roll, 100ms, {}).Tap(TaikoNoteType::Don, 200ms);
        Require(Listed(unended.Pattern()) == "0:1 ", "Nothing is played after a roll without an end.");
        RequirePlayedCount(unended.Pattern(), "A roll without an end");

        ChartBuilder jumping;
        jumping.Tap(TaikoNoteType::Don, 1000ms).Tap(TaikoNoteType::Kat, 1500ms).Delay(1200ms, -400).Tap(TaikoNoteType::Don, 1900ms);
        const auto jumped = TaikoMode{}.PlayedNotes(jumping.Pattern()).value();
        Require(std::ranges::is_sorted(jumped, {}, &PlayedNote::time), "A negative delay leaves the list in time order.");
        RequirePlayedCount(jumping.Pattern(), "A negative delay");

        PatternDocument other;
        other.mode = "Piano";
        Require(!TaikoMode{}.PlayedNotes(other), "Taiko lists no notes of another mode's chart.");
    }

    void TestDifficultyMeasure()
    {
        const DifficultyRules rules;
        const auto chart = ParsedChart(ChartText(64, 1));
        const auto difficulty = Measured(rules, chart);
        Require(difficulty == Measured(rules, chart), "A chart has one difficulty.");
        for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
        {
            const auto named = static_cast<DifficultyGoal>(goal);
            const double one = difficulty.GradeFor(DifficultyStrokes::One, named);
            Require(one > 0 && difficulty.GradeFor(DifficultyStrokes::Two, named) <= one,
                    "A second stroke only adds ways of playing.");
        }
        Require(difficulty.GradeFor(DifficultyStrokes::One, DifficultyGoal::Perfect) >
                    difficulty.GradeFor(DifficultyStrokes::One, DifficultyGoal::Accuracy96),
                "A perfect play asks more than 96%.");
        // Goals of one mash window keep their order (a short chart's 99% may ask more than a perfect play).
        const auto &grades = difficulty.grades[0];
        Require(grades[2] >= grades[3] && grades[4] >= grades[5], "99% asks no less than 96%, nor 90% than 85%.");

        std::stop_source stopped;
        static_cast<void>(stopped.request_stop());
        Require(std::holds_alternative<DifficultyStopped>(rules.Measure(chart, stopped.get_token())),
                "A stopped measurement has no value.");
        Require(std::holds_alternative<DifficultyUnknown>(rules.Measure(ParsedChart(ChartText(0, 1)), {})),
                "A chart without notes has no difficulty.");
        auto other = chart;
        other.mode = "Piano";
        Require(std::holds_alternative<DifficultyUnknown>(rules.Measure(other, {})),
                "A mode the module does not measure has no difficulty.");

        const auto level = rules.Shown(250, DifficultyScale::Level);
        Require(level && std::abs(*level - 70) < 0.001, "Grade 250 is level 70.");
        Require(rules.Shown(250, DifficultyScale::Stars) != level, "The star scale is another number.");
        Require(!rules.Shown(std::numeric_limits<double>::infinity(), DifficultyScale::Level),
                "A goal nobody reaches has no number.");
        const auto windows = DifficultyWindows::At(50);
        const AccuracyRange range("Test", 50);
        Require(windows.great == range.HalfWindow(JudgementGrade::Great) && windows.good == range.HalfWindow(JudgementGrade::Good),
                "The windows are the play's GREAT and GOOD.");

        PlayOptions options;
        Require(DifficultyStrokesFor(options) == DifficultyStrokes::Two, "Max Stroke starts at 2.");
        for (int strokes = TaikoMinimumStrokes; strokes <= TaikoMaximumStrokes; ++strokes)
        {
            SetTaikoMaxStrokes(options, strokes);
            Require(DifficultyStrokesFor(options) == (strokes == 1 ? DifficultyStrokes::One : DifficultyStrokes::Two),
                    "Max Stroke 3 and 4 count as 2.");
        }

        const auto changed = ChangedRules();
        Require(changed.Text() != rules.Text() && DifficultyRules{}.Text() == rules.Text(), "The text names the numbers.");
        Require(Measured(changed, chart) != difficulty, "Other numbers give other grades.");
    }

    void TestDifficultyTable()
    {
        const TemporaryDirectory folder("youmu-difficulty-table");
        const DifficultyRules rules;
        // Runs of one colour, close and long enough to be buzzed.
        std::string text = ChartText(0, 1);
        for (int measure = 0; measure < 6; ++measure)
        {
            for (int note = 0; note < 48; ++note)
                text += std::format("{}/48,{},0\n", note, measure % 2 + 1);
            text += "--\n";
        }
        const auto file = WriteChart(folder.Path() / "chart.ymp", text);
        const auto chart = ParsedChart(text);
        const auto [difficulty, table] = MeasuredValues(rules, chart);
        const auto styles = DifficultyRules::Styles();
        Require(table.plain.size() == styles.size() && table.buzzing.size() == styles.size(), "Every way of playing has its values.");
        for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
            for (const auto strokes : {DifficultyStrokes::One, DifficultyStrokes::Two})
                Require(Easiest(table.buzzing, DifficultyTool::Keyboard, strokes, goal) ==
                            difficulty.GradeFor(strokes, static_cast<DifficultyGoal>(goal)),
                        "The song list's value is the easiest keyboard row's.");
        bool buzzHelps = false;
        for (std::size_t style = 0; style < styles.size(); ++style)
            for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
            {
                const auto &plain = table.plain[style][goal], &buzzing = table.buzzing[style][goal];
                Require(buzzing.total <= plain.total && !plain.way.buzzes, "Buzzing only makes a goal easier.");
                buzzHelps = buzzHelps || (buzzing.way.buzzes && buzzing.total < plain.total);
                Require(std::max(plain.physical, plain.reading) <= plain.total * 1.000001,
                        "One side alone asks no more than both.");
            }
        Require(buzzHelps, "The runs are easier buzzed.");
        const auto held = [&](const DifficultyTool tool) { return std::ranges::count(styles, tool, &DifficultyStyle::tool); };
        Require(held(DifficultyTool::Keyboard) > 0 && held(DifficultyTool::Drum) > 0, "Both tools have ways of playing.");

        // The graph of a value is hit the way the value was reached: the goal's skill lies within its hits' values.
        for (const std::size_t style : {std::size_t{0}, styles.size() - 1})
        {
            const auto &grade = table.buzzing[style][static_cast<std::size_t>(DifficultyGoal::FullCombo)];
            const auto graph = rules.MeasureGraph(file.pattern, file.key.chartHash, style, grade.way, {});
            Require(graph && graph->hits.size() == chart.notes.size(), "Every note has a hit in the graph.");
            Require(std::ranges::is_sorted(graph->hits, {}, &DifficultyGraph::Hit::time), "The hits are in time order.");
            double highest = 0;
            for (const auto &hit : graph->hits)
            {
                Require(std::max(hit.physical, hit.reading) <= hit.total * 1.000001 && hit.total > 0,
                        "The graph's lines are on one scale.");
                highest = std::max(highest, hit.total);
            }
            Require(grade.total > highest * 0.7 && grade.total < highest * 1.3, "The value is near the graph's top.");
        }
        std::stop_source stopped;
        static_cast<void>(stopped.request_stop());
        Require(!rules.MeasureGraph(file.pattern, file.key.chartHash, 0, {}, stopped.get_token()), "A stopped graph is none.");
        Require(!rules.MeasureGraph(file.pattern, "other", 0, {}, {}), "Nor is one of a file that changed.");
        Require(!rules.MeasureGraph(file.pattern, file.key.chartHash, styles.size(), {}, {}) &&
                    !rules.MeasureGraph(file.pattern, file.key.chartHash, 0, {.mash = 99}, {}),
                "Nor one nobody knows how to play.");

        std::string settings;
        for (const auto &[name, value] : rules.Parameters())
            settings += std::format("{} = {}\n", name, value);
        Require(!settings.empty() && rules.Text().ends_with(settings), "The parameters are the numbers of the rules' text.");
    }

    void TestDifficultyDetails()
    {
        const TemporaryDirectory folder("youmu-difficulty-details");
        const auto file = folder.Path() / "Difficulty.sqlite3";
        const DifficultyRules rules;
        std::vector<DifficultyChart> charts;
        std::vector<DifficultyTable> tables;
        for (const std::size_t notes : {std::size_t{16}, std::size_t{40}, std::size_t{440}})
        {
            const auto text = ChartText(notes, charts.size());
            charts.push_back(WriteChart(folder.Path() / std::format("{}.ymp", charts.size()), text));
            tables.push_back(MeasuredValues(rules, ParsedChart(text)).table);
        }
        const std::vector<DifficultyChart> shortOnes{charts[0], charts[1]};
        const auto until = [](Watcher &watcher, DifficultyDetails &details, const std::string &what, const auto done) {
            watcher.Until(what, [&] {
                details.Poll();
                return done();
            });
        };
        const auto way = [&](const std::size_t chart, const std::size_t style) {
            return DifficultyGraphChoice{style, tables[chart].buzzing[style][3].way};
        };
        for (const auto &store : {std::optional<std::filesystem::path>{}, std::optional{file}})
        {
            ChartDifficulties difficulties(store, DifficultyRules{});
            Watcher watcher(difficulties, shortOnes);
            DifficultyDetails details(difficulties);
            details.Show(charts[1].pattern, charts[1].key);
            details.Poll();
            Require(details.Table() == nullptr && details.Graph() == nullptr, "A chart not measured yet has nothing to show.");
            difficulties.SetCharts(shortOnes);
            difficulties.Start();
            until(watcher, details, "the table", [&] { return details.Table() != nullptr; });
            Require(*details.Table() == tables[1], "The table comes with the list's value, saved or not.");
            watcher.UntilAll();

            details.Choose(way(1, 2));
            until(watcher, details, "the graph", [&] { return details.Graph() != nullptr; });
            Require(details.Graph()->hits.size() == charts[1].noteCount, "The graph is the shown chart's.");
            const auto revision = details.Revision();
            details.Choose(way(1, 2));
            Require(details.Revision() == revision && details.Graph() != nullptr, "The same choice keeps its graph.");
            details.Choose(way(1, 3));
            Require(details.Revision() != revision && details.Graph() == nullptr, "Another choice shows none until it is there.");
            details.Show(charts[0].pattern, charts[0].key);
            Require(details.Graph() == nullptr, "Another chart starts empty.");
            until(watcher, details, "the other table", [&] { return details.Table() != nullptr; });
            Require(*details.Table() == tables[0] && details.Graph() == nullptr, "It has its own table and no graph of the last one.");
            details.Close();
            details.Poll();
            Require(details.Table() == nullptr && details.Graph() == nullptr, "Nothing is shown after closing.");
        }
        {
            // The stored tables of the last run, while the list measures a long chart: neither waits for the other.
            ChartDifficulties difficulties(file, DifficultyRules{});
            Watcher watcher(difficulties, {charts[2]});
            difficulties.SetCharts(charts);
            difficulties.Start();
            watcher.UntilMeasuring(0);
            DifficultyDetails details(difficulties);
            // Row after row chosen as fast as they are clicked: only the last one's graph is shown.
            for (int turn = 0; turn < 200; ++turn)
            {
                details.Show(charts[turn % 2].pattern, charts[turn % 2].key);
                for (std::size_t style = 0; style < DifficultyRules::Styles().size(); ++style)
                    details.Choose(way(turn % 2, style));
                details.Poll();
            }
            const auto last = DifficultyRules::Styles().size() - 1;
            until(watcher, details, "the last graph", [&] { return details.Graph() != nullptr && details.Table() != nullptr; });
            const auto expected = rules.MeasureGraph(charts[1].pattern, charts[1].key.chartHash, last, way(1, last).way, {});
            const auto total = [](const DifficultyGraph &graph) {
                return std::accumulate(graph.hits.begin(), graph.hits.end(), 0.0,
                                       [](const double sum, const DifficultyGraph::Hit &hit) { return sum + hit.total; });
            };
            Require(*details.Table() == tables[1] && total(*details.Graph()) == total(*expected), "They are the last ones asked for.");
            // A file gone while the panel is open.
            std::filesystem::remove(charts[1].pattern);
            details.Choose(way(1, 0));
            details.Choose(std::nullopt);
            details.Poll();
            Require(details.Graph() == nullptr, "No choice has no graph.");
        }
    }

    void TestDifficultyStore()
    {
        const TemporaryDirectory folder("youmu-difficulty-store");
        const auto file = folder.Path() / "Cache" / "Difficulty.sqlite3";
        const auto loaded = [&file](const std::string &rules) {
            const auto values = DifficultyStore(file, rules).Load();
            Require(std::holds_alternative<std::vector<StoredDifficulty>>(values), "The file is read.");
            return std::get<std::vector<StoredDifficulty>>(values);
        };
        const auto record = [](const std::string &chart, const double base) {
            const auto styles = DifficultyRules::Styles().size();
            DifficultyRecord made{{{chart, DifficultyWindows::At(50)}, {}},
                                  {std::vector<StyleGrades>(styles), std::vector<StyleGrades>(styles)}};
            for (auto &grades : made.value.difficulty.grades)
                std::iota(grades.begin(), grades.end(), base);
            double next = base;
            for (auto *const list : {&made.table.plain, &made.table.buzzing})
                for (auto &style : *list)
                    for (std::size_t goal = 0; goal < style.size(); ++goal, next += 0.37)
                        style[goal] = {next, next + 0.1, next + 0.2, {.mash = goal % 3, .buzzes = goal % 2 != 0}};
            return made;
        };
        const auto value = [&record](const std::string &chart, const double base) { return record(chart, base).value; };
        const auto save = [&file](const std::string &rules, const std::vector<DifficultyRecord> &values) {
            const auto problem = DifficultyStore(file, rules).Save(values);
            Require(!problem, "The values are kept: " + problem.value_or(""));
        };
        const auto table = [&file](const std::string &rules, const DifficultyKey &key) {
            const auto found = DifficultyStore(file, rules).LoadTable(key);
            Require(std::holds_alternative<std::optional<DifficultyTable>>(found), "The file is read for a table.");
            return std::get<std::optional<DifficultyTable>>(found);
        };
        Require(loaded("a").empty() && !table("a", value("chart 1", 1).key) && !std::filesystem::exists(file),
                "Reading makes no file.");

        auto endless = record("chart 2", 5.25);
        endless.value.difficulty.grades[1][0] = std::numeric_limits<double>::infinity();
        endless.table.plain[3][2] = {endless.value.difficulty.grades[1][0], 1, endless.value.difficulty.grades[1][0], {}};
        auto narrow = record("chart 1", 9);
        narrow.value.key.windows = DifficultyWindows::At(80);
        save("a", {record("chart 1", 1), endless, narrow});
        auto kept = loaded("a");
        Require(kept.size() == 3, "A chart has a value per judgement windows.");
        for (const auto &wanted : {record("chart 1", 1), endless, narrow})
        {
            Require(std::ranges::any_of(kept, [&wanted](const StoredDifficulty &found) {
                        return found.key == wanted.value.key && found.difficulty == wanted.value.difficulty;
                    }), "Every grade comes back exactly.");
            Require(table("a", wanted.value.key) == wanted.table, "And its whole table.");
        }
        Require(loaded("b").empty() && !table("b", narrow.value.key), "Other rules do not see them.");
        Require(!table("a", {"chart 9", DifficultyWindows::At(50)}), "An unknown chart has no table.");
        save("b", {record("chart 1", 3)});
        save("a", {record("chart 1", 2)});
        Require(loaded("a").size() == 3 && loaded("b").size() == 1, "Both rules keep their values.");
        Require(loaded("b").front().difficulty == value("chart 1", 3).difficulty, "Each its own.");
        Require(table("a", value("chart 1", 2).key) == record("chart 1", 2).table &&
                    table("b", value("chart 1", 3).key) == record("chart 1", 3).table,
                "And each its own table.");

        {
            // Another game writes: this one waits a moment, says so and loses nothing.
            sqlite_access::Failure failure;
            const auto other = sqlite_access::Connect(file, failure);
            sqlite_access::Execute(other.get(), "BEGIN EXCLUSIVE", failure);
            Require(!failure.Failed(), "The other connection holds the file.");
            Require(std::holds_alternative<std::string>(DifficultyStore(file, "a").Load()) &&
                        std::holds_alternative<std::string>(DifficultyStore(file, "a").LoadTable(value("chart 1", 2).key)),
                    "A held file is not read.");
            Require(DifficultyStore(file, "a").Save({record("chart 3", 1)}).has_value(), "A held file is not written.");
        }
        Require(loaded("a").size() == 3, "The file is as it was.");
        {
            sqlite_access::Failure failure;
            const auto other = sqlite_access::Connect(file, failure);
            sqlite_access::Execute(other.get(), "DELETE FROM Difficulties WHERE Strokes=1 AND Chart='chart 2'", failure);
            Require(!failure.Failed(), "A row is gone.");
        }
        Require(loaded("a").size() == 2, "A chart without all of its rows has no value.");
        {
            sqlite_access::Failure failure;
            const auto other = sqlite_access::Connect(file, failure);
            sqlite_access::SetSchema(other.get(), DifficultyStore::SchemaVersion + 1, failure);
            Require(!failure.Failed(), "A newer game's file.");
        }
        Require(std::holds_alternative<std::string>(DifficultyStore(file, "a").Load()) &&
                    DifficultyStore(file, "a").Save({record("chart 3", 1)}).has_value() && std::filesystem::exists(file),
                "A newer file is left alone.");

        WriteTextFile(file, std::string(5000, 'x'));
        Require(loaded("a").empty(), "A damaged file is started over.");
        WriteTextFile(file, "not a database at all, but long enough to have a header of its own ......................");
        save("a", {record("chart 1", 7)});
        Require(loaded("a").size() == 1, "Saving starts a damaged file over too.");
    }

    void TestDifficultyQueue()
    {
        const TemporaryDirectory folder("youmu-difficulty-queue");
        const auto file = folder.Path() / "Difficulty.sqlite3";
        std::vector<DifficultyChart> charts;
        for (const std::size_t notes : {std::size_t{16}, std::size_t{32}, std::size_t{48}, std::size_t{300}})
            charts.push_back(WriteChart(folder.Path() / std::format("{}.ymp", charts.size()), ChartText(notes, charts.size())));
        const DifficultyRules rules;
        {
            ChartDifficulties difficulties(file, DifficultyRules{});
            Watcher watcher(difficulties, charts);
            difficulties.SetCharts({charts.rbegin(), charts.rend()});
            std::this_thread::sleep_for(std::chrono::milliseconds{50});
            watcher.Look();
            Require(watcher.order.empty(), "Nothing is measured before the screen starts it.");
            difficulties.Start();
            watcher.UntilAll();
            Require(watcher.InOrder(), "The fewest notes come first.");
            watcher.Until("the end", [&] { return watcher.settled == 2; });
            Require(watcher.problems.empty(), "Nothing went wrong.");
            for (const auto &chart : charts)
                Require(*difficulties.Find(chart.key) == Measured(rules, ParsedChart(ReadWholeFile(chart.pattern).value())),
                        "The value is the module's.");
        }
        for (const auto &chart : charts)
            std::filesystem::remove(chart.pattern);
        {
            ChartDifficulties difficulties(file, DifficultyRules{});
            Watcher watcher(difficulties, charts);
            difficulties.SetCharts(charts);
            difficulties.Start();
            watcher.UntilAll();
            Require(watcher.settled == 1, "Stored values come at once, without the charts.");
        }
    }

    void TestDifficultyQueueChoice()
    {
        const TemporaryDirectory folder("youmu-difficulty-choice");
        std::vector<DifficultyChart> charts;
        // Chart 1 is the longest.
        for (const std::size_t notes : {std::size_t{24}, std::size_t{520}, std::size_t{16}, std::size_t{440}, std::size_t{480}})
            charts.push_back(WriteChart(folder.Path() / std::format("{}.ymp", charts.size()), ChartText(notes, charts.size())));
        const std::vector<DifficultyChart> longOnes{charts[3], charts[4], charts[1]};
        auto whole = std::chrono::steady_clock::duration::zero(); // What measuring the longest to its end takes here.
        {
            // Without a store: values stay in memory.
            ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
            Watcher watcher(difficulties, charts);
            watcher.Rest(1);
            difficulties.SetCharts(charts);
            difficulties.Start();
            watcher.UntilMeasuring(1);
            difficulties.Choose(charts[2].key, Frame);
            difficulties.Choose(charts[1].key, Frame); // A chart passed by does not stop the chosen one.
            watcher.Rest(0);
            watcher.Until("the newly chosen chart", [&] { return watcher.Has(0); });
            const auto again = std::chrono::steady_clock::now();
            watcher.Until("the chart given up", [&] { return watcher.Has(1); });
            whole = std::chrono::steady_clock::now() - again;
            watcher.UntilAll();
            Require(watcher.InOrder(), "The chosen chart comes first, then the one given up for it, then the fewest notes.");
        }
        {
            // Given up again and again: it waits for the shorter ones and is measured all the same.
            ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
            Watcher watcher(difficulties, longOnes);
            watcher.Rest(2);
            difficulties.SetCharts(longOnes);
            for (int visit = 0; visit < 5; ++visit)
            {
                difficulties.Start();
                watcher.UntilMeasuring(2);
                difficulties.Stop();
                watcher.Until("the end of the visit", [&] { return !difficulties.Measuring(); });
            }
            difficulties.Choose(std::nullopt, Frame);
            for (int frame = 0; frame < 30; ++frame)
                difficulties.Choose(std::nullopt, Frame);
            watcher.Look();
            Require(watcher.order.empty(), "No visit was long enough.");
            difficulties.Start();
            watcher.UntilAll();
            Require(watcher.InOrder(), "The longest is last, and is measured.");
        }
        {
            // Two long charts chosen in turn give each other up twice each at most; then both are measured.
            const std::vector<DifficultyChart> pair{charts[1], charts[4]};
            ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
            Watcher watcher(difficulties, pair);
            difficulties.SetCharts(pair);
            difficulties.Start();
            std::size_t turn = 0;
            watcher.Until("both values while choosing in turn", [&] {
                watcher.Rest(turn++ % pair.size());
                return watcher.order.size() == pair.size();
            });
        }
        {
            // Closing the game in the middle of a long chart: neither that nor any call before it waits for its end.
            const std::vector<DifficultyChart> one{charts[1]};
            auto difficulties = std::make_unique<ChartDifficulties>(std::nullopt, DifficultyRules{});
            Watcher watcher(*difficulties, one);
            difficulties->SetCharts(one);
            difficulties->Start();
            watcher.UntilMeasuring(0);
            difficulties->SetCharts(charts);
            watcher.Rest(0);
            difficulties->Start();
            watcher.Look();
            Require(watcher.Measures(0) && watcher.order.empty(), "The calls return while the chart is being measured.");
            const auto began = std::chrono::steady_clock::now();
            difficulties.reset();
            const auto took = std::chrono::steady_clock::now() - began;
            const auto milliseconds = [](const auto time) { return std::chrono::duration_cast<std::chrono::milliseconds>(time).count(); };
            Require(took < whole / 2, std::format("Closing takes {} ms, the whole chart {} ms.", milliseconds(took), milliseconds(whole)));
        }
    }

    void TestDifficultyRemeasure()
    {
        const TemporaryDirectory folder("youmu-difficulty-again");
        const auto file = folder.Path() / "Difficulty.sqlite3";
        const auto chart = folder.Path() / "chart.ymp";
        // The value of the chart as the file is now, and whether it had to be measured (its file must be there then).
        const auto ask = [&](const DifficultyChart &asked, DifficultyRules rules) {
            ChartDifficulties difficulties(file, std::move(rules));
            Watcher watcher(difficulties, {asked});
            difficulties.Start();
            watcher.Until("the stored values", [&] { return watcher.settled == 1; });
            const bool stored = watcher.Has(0);
            difficulties.SetCharts({asked});
            watcher.UntilAll();
            return !stored;
        };
        const auto first = WriteChart(chart, ChartText(32, 1));
        Require(ask(first, DifficultyRules{}) && !ask(first, DifficultyRules{}), "A chart is measured once.");
        const auto edited = WriteChart(chart, ChartText(32, 2));
        Require(ask(edited, DifficultyRules{}), "An edited chart is measured again.");
        const auto strict = WriteChart(chart, ChartText(32, 2, 80));
        Require(ask(strict, DifficultyRules{}), "Another JudgeLevel is measured again.");
        auto wider = strict;
        wider.key.windows.good += RhythmDuration{1};
        Require(ask(wider, DifficultyRules{}), "Other windows for the same file are measured again.");
        Require(ask(strict, ChangedRules()), "Other numbers are measured again.");
        // The module's version and the game's note rules are in the same text as the numbers.
        const DifficultyRules rules;
        Require(rules.Text().starts_with("measure = ") &&
                    rules.Text().find(std::format("\nnotes = {}\n", DifficultyNotesRevision)) != std::string::npos,
                "The text names both versions.");
        const auto back = WriteChart(chart, ChartText(32, 1));
        Require(!ask(back, DifficultyRules{}), "The first chart's value is still there.");

        // A file changed after the scan that listed it.
        ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
        Watcher watcher(difficulties, {edited});
        difficulties.SetCharts({edited});
        difficulties.Start();
        watcher.Until("the end", [&] { return watcher.settled == 1; });
        Require(!watcher.Has(0), "Its old key gets no value of the new bytes.");
    }

    void TestDifficultySort()
    {
        SongSelectionState state;
        EditCatalog(state, [](auto &catalog) {
            // The lowest chart of each song: 40, none, 20, 30; song 4 has no charts.
            for (const auto &values : std::vector<std::vector<std::optional<double>>>{
                     {90, 40}, {std::nullopt}, {20, 95}, {std::numeric_limits<double>::infinity(), 30}, {}})
            {
                SongCatalogEntry song;
                song.metadataPath = std::to_string(catalog.songs.size());
                for (const auto &value : values)
                    song.patterns.emplace_back().calculatedDifficulty = value;
                catalog.songs.push_back(std::move(song));
            }
        });
        using Order = std::vector<std::size_t>;
        Require(state.Sort() == SongSelectionState::SortMode::Difficulty && state.VisibleSongs() == Order{2, 3, 0, 1, 4},
                "Songs stand by their easiest chart, the easiest first; songs without a value come last in catalog order.");
        state.SelectVisibleSong(2);
        state.SelectPattern(1);
        state.UpdateCharts([](SongCatalogPattern &pattern) {
            if (pattern.calculatedDifficulty == 40)
                pattern.calculatedDifficulty = 10;
        });
        Require(state.VisibleSongs() == Order{2, 3, 0, 1, 4}, "New numbers move nothing by themselves.");
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == Order{0, 2, 3, 1, 4} && state.FocusedPosition() == 0 && state.PatternIndex() == 1,
                "A new list orders by them and keeps the focused song and its chart.");
        EditFilter(state, [](SongFilter &filter) { filter.difficulty.minimum = 25; });
        Require(state.VisibleSongs() == Order{3, 0, 2} && state.VisiblePatternIndices(0) == Order{0},
                "A filtered song stands by the charts it still shows.");
    }

    void TestSongDifficulties()
    {
        const TemporaryDirectory folder("youmu-song-difficulties");
        SongSelectionState state;
        std::vector<DifficultyChart> charts;
        SongCatalogLoadResult catalog;
        // The denser chart of a later song is easier to find last: notes 64, 48, 32, 16.
        for (std::size_t song = 0; song < 4; ++song)
        {
            const auto text = ChartText(64 - 16 * song, song);
            charts.push_back(WriteChart(folder.Path() / std::format("{}.ymp", song), text));
            auto &entry = catalog.songs.emplace_back();
            entry.metadataPath = std::to_string(song);
            entry.music.names = {std::format("Song {}", song)};
            auto &pattern = entry.patterns.emplace_back();
            pattern.patternPath = charts.back().pattern;
            pattern.pattern = ParsedChart(text);
            pattern.noteCount = charts.back().noteCount;
            pattern.chartHash = charts.back().key.chartHash;
            Require(DifficultyKeyOf(pattern) == charts.back().key, "A listed chart has the key it is measured under.");
        }
        auto &unplayable = catalog.songs.back().patterns.emplace_back(catalog.songs.front().patterns.front());
        unplayable.noteCount = 0;
        Require(!DifficultyKeyOf(unplayable), "A chart without notes is not measured.");
        unplayable.noteCount = 5;
        unplayable.pattern.mode = "Piano";
        Require(!DifficultyKeyOf(unplayable), "Nor is another mode's.");
        const auto listed = catalog;
        state.FinishCatalog(std::move(catalog));

        ChartDifficulties source(std::nullopt, DifficultyRules{});
        SongDifficulties difficulties(source, state);
        DifficultyView view;
        difficulties.Enter(view);
        std::size_t lists = 0, numbers = 0;
        const auto update = [&](const bool measures = true) {
            const auto change = difficulties.Update(view, Frame, measures);
            lists += change == SongDifficulties::Change::List ? 1U : 0U;
            numbers += change == SongDifficulties::Change::Numbers ? 1U : 0U;
            return change;
        };
        const auto shown = [&](const std::size_t song) { return state.Catalog().songs[song].patterns.front().calculatedDifficulty; };
        const auto all = [&] {
            for (std::size_t song = 0; song < 4; ++song)
                if (!shown(song))
                    return false;
            return true;
        };
        const auto deadline = std::chrono::steady_clock::now() + Patience;
        while (lists == 0)
        {
            Require(std::chrono::steady_clock::now() < deadline, "The charts are measured.");
            static_cast<void>(update());
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        Require(all() && lists == 1, "A list ordered by difficulty is made again once, when every chart has its value.");
        Require(!state.Catalog().songs[3].patterns[1].calculatedDifficulty, "The unplayable chart keeps its dash.");
        // From here on nothing can be measured: every number comes from what was kept.
        for (const auto &chart : charts)
            std::filesystem::remove(chart.pattern);
        const DifficultyRules rules;
        const auto expect = [&](const std::string &what) {
            for (std::size_t song = 0; song < 4; ++song)
            {
                const auto &pattern = state.Catalog().songs[song].patterns.front();
                const auto *const difficulty = source.Find(charts[song].key);
                Require(difficulty != nullptr && pattern.difficultyGoals.size() == DifficultyGoalCount, what);
                const auto number = [&](const DifficultyGoal goal) { return rules.Shown(difficulty->GradeFor(view.strokes, goal), view.scale); };
                Require(pattern.calculatedDifficulty == number(view.goal) &&
                            pattern.difficultyGoals.front() == number(DifficultyGoal::Perfect), what);
            }
        };
        expect("The numbers are the chosen goal's.");
        for (const auto scale : {DifficultyScale::Stars, DifficultyScale::Level})
            for (const auto strokes : {DifficultyStrokes::One, DifficultyStrokes::Two})
                for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                {
                    const DifficultyView next{scale, static_cast<DifficultyGoal>(goal), strokes};
                    const bool changes = next != view;
                    view = next;
                    Require(update() == (changes ? SongDifficulties::Change::List : SongDifficulties::Change::None),
                            "Another view asks for another order at once.");
                    expect("Every view shows its own numbers, without measuring again.");
                }
        state.SetSort(SongSelectionState::SortMode::Title);
        view.scale = DifficultyScale::Stars;
        Require(update() == SongDifficulties::Change::Numbers, "A list by title only shows the new numbers.");
        EditFilter(state, [](SongFilter &filter) { filter.difficulty.minimum = 0.01; });
        view.scale = DifficultyScale::Level;
        Require(update() == SongDifficulties::Change::List, "A list filtered by difficulty is made again.");

        // A new scan's songs come with their numbers.
        auto scanned = listed;
        difficulties.Fill(scanned.songs);
        state.FinishCatalog(std::move(scanned));
        difficulties.CatalogFinished();
        expect("Scanned songs carry the known numbers.");
        difficulties.Leave();
        Require(update(false) == SongDifficulties::Change::None, "Nothing is left to show.");
    }

    void TestDifficultyStoreHeld()
    {
        const TemporaryDirectory folder("youmu-difficulty-held");
        const auto file = folder.Path() / "Difficulty.sqlite3";
        std::vector<DifficultyChart> charts;
        for (std::size_t chart = 0; chart < 3; ++chart)
            charts.push_back(WriteChart(folder.Path() / std::format("{}.ymp", chart), ChartText(8 + chart, chart)));
        Require(!DifficultyStore(file, "other").Save({}), "The file is made.");
        sqlite_access::Failure failure;
        auto other = sqlite_access::Connect(file, failure);
        sqlite_access::Execute(other.get(), "BEGIN EXCLUSIVE", failure);
        ChartDifficulties difficulties(file, DifficultyRules{});
        Watcher watcher(difficulties, charts);
        difficulties.SetCharts({charts[0], charts[1]});
        difficulties.Start();
        watcher.Until("values without the file", [&] { return watcher.Has(0) && watcher.Has(1); });
        Require(watcher.problems.size() == 1, "The same problem is told once.");
        other.reset();
        difficulties.SetCharts(charts);
        const auto kept = [&] {
            const auto values = DifficultyStore(file, DifficultyRules{}.Text()).Load();
            const auto *const list = std::get_if<std::vector<StoredDifficulty>>(&values);
            return list != nullptr ? list->size() : 0;
        };
        watcher.Until("the values of the time it was held", [&] { return kept() == charts.size(); });
    }

    void TestDifficultyManyCharts()
    {
        const TemporaryDirectory folder("youmu-difficulty-many");
#ifdef _DEBUG
        constexpr std::size_t Kept = 100, Unkept = 100; // The module is not optimized here.
#else
        constexpr std::size_t Kept = 200, Unkept = 600;
#endif
        std::vector<DifficultyChart> charts;
        for (std::size_t chart = 0; chart < std::max(Kept, Unkept); ++chart)
            charts.push_back(WriteChart(folder.Path() / std::format("{}.ymp", chart), ChartText(4 + chart % 5, chart)));
        const auto run = [&](const std::size_t count, const std::optional<std::filesystem::path> &file) {
            // The first tenth twice, as copied songs have the same file.
            std::vector<DifficultyChart> listed(charts.begin(), charts.begin() + static_cast<std::ptrdiff_t>(count));
            listed.insert(listed.end(), charts.begin(), charts.begin() + static_cast<std::ptrdiff_t>(count / 10));
            ChartDifficulties difficulties(file, DifficultyRules{});
            std::size_t known = 0, turns = 0;
            auto longest = std::chrono::steady_clock::duration::zero();
            const auto start = std::chrono::steady_clock::now();
            auto progress = start;
            difficulties.SetCharts(listed);
            difficulties.Start();
            // Leaving and entering, new lists and choices while it runs, each after some more values and so as often on a
            // slow computer as on a fast one: no call waits for the thread's work, and every chart is measured.
            while (known < count)
            {
                const auto began = std::chrono::steady_clock::now();
                Require(began - progress < Patience, std::format("Only {} charts are measured.", known));
                if (const auto news = difficulties.Poll().charts.size(); news > 0)
                {
                    known += news;
                    progress = began;
                    ++turns;
                    if (turns % 2 == 0)
                    {
                        difficulties.Stop();
                        difficulties.Start();
                    }
                    if (turns % 5 == 0)
                        difficulties.SetCharts(listed);
                    const auto &chosen = charts[turns * 37 % count].key;
                    difficulties.Choose(chosen, 0);
                    difficulties.Choose(chosen, ChartDifficulties::ChoiceRestSeconds);
                }
                longest = std::max(longest, std::chrono::steady_clock::now() - began);
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            for (std::size_t chart = 0; chart < count; ++chart)
                Require(difficulties.Find(charts[chart].key) != nullptr, "Every chart has a value.");
            std::cout << std::format("  difficulty queue: {} charts{} stopped {} times in {} ms, longest frame {} us\n", count, file ? " kept" : "", turns / 2,
                                     std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count(),
                                     std::chrono::duration_cast<std::chrono::microseconds>(longest).count());
        };
        run(Kept, folder.Path() / "Difficulty.sqlite3");
        run(Unkept, std::nullopt);
    }
} // namespace tests
