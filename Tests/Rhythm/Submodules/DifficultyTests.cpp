#include "App/SqliteAccess.h"
#include "Catalog/ChartHash.h"
#include "ChartBuilder.h"
#include "Difficulty/ChartDifficulties.h"
#include "Difficulty/DifficultyDetails.h"
#include "Difficulty/SongDifficulties.h"
#include "Mode/PlayGameModeFactory.h"
#include "../../SongSelectionEdits.h"
#include "Taiko/TaikoModeOptions.h"
#include "Utility/SharedFile.h"
#include <format>
#include <limits>
#include <numeric>
#include <ranges>
#include <span>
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
        [[nodiscard]] DifficultyValues MeasuredValues(const DifficultyRules &rules, const PatternDocument &pattern,
                                                      const DifficultyRate rate = {})
        {
            auto result = rules.Measure(pattern, rate, {});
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
        // What a list shows of a chart, worked out from its table apart from GradesFor: the value of `view`'s type of the
        // chosen way of playing, or of the first one with the lowest total of the tool's ways the strokes hold.
        [[nodiscard]] double ListedGrade(const DifficultyTable &table, const DifficultyView &view, const std::size_t goal)
        {
            const auto valueOf = [&view](const StyleGrade &grade) {
                return view.type == DifficultyType::Physical ? grade.physical : grade.total;
            };
            if (view.basis.style)
                return valueOf(table.buzzing[*view.basis.style][goal]);
            const double lowest = Easiest(table.buzzing, view.basis.tool, view.strokes, goal);
            const auto styles = DifficultyRules::Styles();
            for (std::size_t style = 0; style < styles.size(); ++style)
                if (Plays(styles[style], view.basis.tool, view.strokes) && table.buzzing[style][goal].total == lowest)
                    return valueOf(table.buzzing[style][goal]);
            return std::numeric_limits<double>::infinity();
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
                ended = news.settled ? order.size() == charts_.size() : ended;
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
            bool ended{}; // It settled with every chart measured; a fast computer does so in the Poll of the first reading.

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
        Require(std::holds_alternative<DifficultyStopped>(rules.Measure(chart, {}, stopped.get_token())),
                "A stopped measurement has no value.");
        Require(std::holds_alternative<DifficultyUnknown>(rules.Measure(ParsedChart(ChartText(0, 1)), {}, {})),
                "A chart without notes has no difficulty.");
        auto other = chart;
        other.mode = "Piano";
        Require(std::holds_alternative<DifficultyUnknown>(rules.Measure(other, {}, {})),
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
            const auto graph = rules.MeasureGraph(file.pattern, file.key.chartHash, {}, style, grade.way, {});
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
        Require(!rules.MeasureGraph(file.pattern, file.key.chartHash, {}, 0, {}, stopped.get_token()), "A stopped graph is none.");
        Require(!rules.MeasureGraph(file.pattern, "other", {}, 0, {}, {}), "Nor is one of a file that changed.");
        Require(!rules.MeasureGraph(file.pattern, file.key.chartHash, {}, styles.size(), {}, {}) &&
                    !rules.MeasureGraph(file.pattern, file.key.chartHash, {}, 0, {.mash = 99}, {}),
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
            details.Show(charts[1].pattern, charts[1].key, 1.0);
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
            details.Show(charts[0].pattern, charts[0].key, 1.0);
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
                details.Show(charts[turn % 2].pattern, charts[turn % 2].key, 1.0);
                for (std::size_t style = 0; style < DifficultyRules::Styles().size(); ++style)
                    details.Choose(way(turn % 2, style));
                details.Poll();
            }
            const auto last = DifficultyRules::Styles().size() - 1;
            until(watcher, details, "the last graph", [&] { return details.Graph() != nullptr && details.Table() != nullptr; });
            const auto expected = rules.MeasureGraph(charts[1].pattern, charts[1].key.chartHash, {}, last, way(1, last).way, {});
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
            DifficultyRecord made{{chart, DifficultyWindows::At(50)},
                                  {{}, {std::vector<StyleGrades>(styles), std::vector<StyleGrades>(styles)}}};
            for (auto &grades : made.values.difficulty.grades)
                std::iota(grades.begin(), grades.end(), base);
            double next = base;
            for (auto *const list : {&made.values.table.plain, &made.values.table.buzzing})
                for (auto &style : *list)
                    for (std::size_t goal = 0; goal < style.size(); ++goal, next += 0.37)
                        style[goal] = {next, next + 0.1, next + 0.2, {.mash = goal % 3, .buzzes = goal % 2 != 0}};
            return made;
        };
        const auto key = [&record](const std::string &chart, const double base) { return record(chart, base).key; };
        const auto listed = [&record](const std::string &chart, const double base) {
            return ListedStylesOf(record(chart, base).values.table);
        };
        // How many rows of the chart's own value (ChartDifficulty) the file has for a chart.
        const auto ownRows = [&file](const std::string &chart) {
            sqlite_access::Failure failure;
            const auto db = sqlite_access::Connect(file, failure);
            const auto statement = sqlite_access::Prepare(db.get(), "SELECT COUNT(*) FROM Difficulties WHERE Chart=?", failure);
            sqlite_access::Text(db.get(), statement.get(), 1, chart, failure);
            Require(!failure.Failed() && sqlite3_step(statement.get()) == SQLITE_ROW, "The rows are counted.");
            return sqlite3_column_int64(statement.get(), 0);
        };
        const auto save = [&file](const std::string &rules, const std::vector<DifficultyRecord> &values) {
            const auto problem = DifficultyStore(file, rules).Save(values);
            Require(!problem, "The values are kept: " + problem.value_or(""));
        };
        const auto table = [&file](const std::string &rules, const DifficultyKey &key) {
            const auto found = DifficultyStore(file, rules).LoadTable(key, {});
            Require(std::holds_alternative<std::optional<DifficultyTable>>(found), "The file is read for a table.");
            return std::get<std::optional<DifficultyTable>>(found);
        };
        Require(loaded("a").empty() && !table("a", key("chart 1", 1)) && !std::filesystem::exists(file),
                "Reading makes no file.");

        auto endless = record("chart 2", 5.25);
        constexpr double Endless = std::numeric_limits<double>::infinity();
        endless.values.difficulty.grades[1][0] = Endless;
        endless.values.table.plain[3][2] = {Endless, 1, Endless, {}};
        endless.values.table.buzzing[2][1].total = Endless;
        auto narrow = record("chart 1", 9);
        narrow.key.windows = DifficultyWindows::At(80);
        save("a", {record("chart 1", 1), endless, narrow});
        auto kept = loaded("a");
        Require(kept.size() == 3, "A chart has a value per judgement windows.");
        for (const auto &wanted : {record("chart 1", 1), endless, narrow})
        {
            Require(std::ranges::any_of(kept, [&wanted](const StoredDifficulty &found) {
                        return found.key == wanted.key && found.styles == ListedStylesOf(wanted.values.table);
                    }), "What the list shows of every way of playing comes back exactly.");
            Require(table("a", wanted.key) == wanted.values.table, "And its whole table.");
        }
        Require(kept[1].styles.size() == DifficultyRules::Styles().size() &&
                    std::ranges::any_of(kept, [](const StoredDifficulty &found) { return found.styles[2].total[1] == Endless; }),
                "A goal out of reach comes back so.");
        Require(ownRows("chart 2") == static_cast<std::int64_t>(DifficultyStrokesCount),
                "The chart's own value is written beside its table, for a build that reads only that.");
        Require(loaded("b").empty() && !table("b", narrow.key), "Other rules do not see them.");
        Require(!table("a", {"chart 9", DifficultyWindows::At(50)}), "An unknown chart has no table.");
        save("b", {record("chart 1", 3)});
        save("a", {record("chart 1", 2)});
        Require(loaded("a").size() == 3 && loaded("b").size() == 1, "Both rules keep their values.");
        Require(loaded("b").front().styles == listed("chart 1", 3), "Each its own.");
        Require(table("a", key("chart 1", 2)) == record("chart 1", 2).values.table &&
                    table("b", key("chart 1", 3)) == record("chart 1", 3).values.table,
                "And each its own table.");

        {
            // Another game writes: this one waits a moment, says so and loses nothing.
            sqlite_access::Failure failure;
            const auto other = sqlite_access::Connect(file, failure);
            sqlite_access::Execute(other.get(), "BEGIN EXCLUSIVE", failure);
            Require(!failure.Failed(), "The other connection holds the file.");
            Require(std::holds_alternative<std::string>(DifficultyStore(file, "a").Load()) &&
                        std::holds_alternative<std::string>(DifficultyStore(file, "a").LoadTable(key("chart 1", 2), {})),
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
        Require(loaded("a").size() == 3, "The list's values come from the tables alone.");
        {
            sqlite_access::Failure failure;
            const auto other = sqlite_access::Connect(file, failure);
            sqlite_access::Execute(other.get(), "UPDATE Tables SET Grades=x'0102' WHERE Chart='chart 2'", failure);
            Require(!failure.Failed(), "A table of other ways of playing.");
        }
        Require(loaded("a").size() == 2 && !table("a", endless.key), "A chart whose table cannot be used has no value.");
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
            watcher.Until("the end", [&] { return watcher.ended; });
            Require(watcher.problems.empty(), "Nothing went wrong.");
            for (const auto &chart : charts)
            {
                const auto measured = MeasuredValues(rules, ParsedChart(ReadWholeFile(chart.pattern).value()));
                const auto &kept = difficulties.Find(chart.key)->styles;
                Require(kept == ListedStylesOf(measured.table), "The values are the module's.");
                for (const auto strokes : {DifficultyStrokes::One, DifficultyStrokes::Two})
                    Require(GradesFor(kept, {}, strokes, DifficultyType::Total) == measured.difficulty.grades[static_cast<std::size_t>(strokes)],
                            "With no way of playing chosen the list shows the chart's own value.");
            }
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
        // What the module makes of each chart, to compare with.
        const DifficultyRules rules;
        std::vector<DifficultyValues> measured;
        for (const auto &chart : charts)
            measured.push_back(MeasuredValues(rules, ParsedChart(ReadWholeFile(chart.pattern).value())));
        // From here on nothing can be measured: every number comes from what was kept.
        for (const auto &chart : charts)
            std::filesystem::remove(chart.pattern);
        const auto grade = [&](const std::size_t song, const DifficultyGoal goal) {
            return ListedGrade(measured[song].table, view, static_cast<std::size_t>(goal));
        };
        const auto expect = [&](const std::string &what) {
            for (std::size_t song = 0; song < 4; ++song)
            {
                const auto &pattern = state.Catalog().songs[song].patterns.front();
                Require(source.Find(charts[song].key) != nullptr && pattern.difficultyGoals.size() == DifficultyGoalCount, what);
                for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                    Require(pattern.difficultyGoals[goal] == rules.Shown(grade(song, static_cast<DifficultyGoal>(goal)), view.scale),
                            what);
                Require(pattern.calculatedDifficulty == pattern.difficultyGoals[static_cast<std::size_t>(view.goal)], what);
            }
        };
        expect("The numbers are the chosen goal's.");
        const auto styles = DifficultyRules::Styles();
        const auto styleOf = [&styles](const DifficultyTool tool, const DifficultyStrokes strokes) {
            const auto found = std::ranges::find_if(
                styles, [=](const DifficultyStyle &style) { return style.tool == tool && style.strokes == strokes; });
            Require(found != styles.end(), "The module has such a way of playing.");
            return std::optional{static_cast<std::size_t>(found - styles.begin())};
        };
        // Nothing chosen first, as the options start: the numbers must be the ones the module calls the chart's own.
        const std::array bases{DifficultyBasis{},
                               DifficultyBasis{DifficultyTool::Drum, std::nullopt},
                               DifficultyBasis{DifficultyTool::Keyboard, styleOf(DifficultyTool::Keyboard, DifficultyStrokes::One)},
                               DifficultyBasis{DifficultyTool::Keyboard, styleOf(DifficultyTool::Keyboard, DifficultyStrokes::Two)},
                               DifficultyBasis{DifficultyTool::Drum, styleOf(DifficultyTool::Drum, DifficultyStrokes::One)}};
        // Views that give a chart another number than its own: by the way of playing or the tool, and by the type.
        std::size_t moved = 0, physical = 0;
        const auto look = [&](const DifficultyView &next) {
            const bool changes = next != view;
            view = next;
            Require(update() == (changes ? SongDifficulties::Change::List : SongDifficulties::Change::None),
                    "Another view asks for another order at once.");
            expect("Every view shows its own numbers, without measuring again.");
            const auto own = measured.front().difficulty.GradeFor(view.strokes, view.goal);
            if (view.type == DifficultyType::Physical)
                physical += grade(0, view.goal) != own ? 1U : 0U;
            else
                moved += grade(0, view.goal) != own ? 1U : 0U;
        };
        for (const auto &basis : bases)
            for (const auto scale : {DifficultyScale::Stars, DifficultyScale::Level})
                for (const auto strokes : {DifficultyStrokes::One, DifficultyStrokes::Two})
                    for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                        for (const auto type : {DifficultyType::Total, DifficultyType::Physical})
                            look({scale, static_cast<DifficultyGoal>(goal), type, basis, strokes});
        Require(moved > 0, "A way of playing or a tool gives a chart another number than the easiest on the keyboard.");
        Require(physical > 0, "The physical difficulty is another number.");
        Require(!state.Catalog().songs[3].patterns[1].calculatedDifficulty, "A chart without a value has none of either type.");
        view = {};
        static_cast<void>(update());

        // The list's order and its Difficulty filter go by the number of the chosen type, back and forth.
        const auto inOrder = [&] {
            std::vector<double> numbers;
            for (const std::size_t song : state.VisibleSongs())
                numbers.push_back(shown(song).value_or(std::numeric_limits<double>::infinity()));
            return numbers.size() == 4 && std::ranges::is_sorted(numbers);
        };
        for (const auto type : {DifficultyType::Physical, DifficultyType::Total, DifficultyType::Physical})
        {
            view.type = type;
            Require(update() == SongDifficulties::Change::List, "Another type asks for another order.");
            state.RebuildVisibleSongs();
            Require(inOrder(), "The list is in the order of the type's numbers.");
            // Up to the number of the third song: the songs above it go, and the charts shown are the type's.
            const auto limit = shown(state.VisibleSongs()[2]).value();
            EditFilter(state, [limit](SongFilter &filter) { filter.difficulty.maximum = limit; });
            const auto within = static_cast<std::size_t>(std::ranges::count_if(
                std::views::iota(std::size_t{0}, std::size_t{4}), [&](const std::size_t song) { return shown(song).value() <= limit; }));
            Require(state.VisibleSongs().size() == within && std::ranges::all_of(state.VisibleSongs(), [&](const std::size_t song) {
                        return shown(song).value() <= limit;
                    }), "The Difficulty filter goes by the type's numbers.");
            EditFilter(state, [](SongFilter &filter) { filter.difficulty.maximum.reset(); });
        }
        view = {};
        static_cast<void>(update());
        state.SetSort(SongSelectionState::SortMode::Title);
        view.scale = DifficultyScale::Stars;
        Require(update() == SongDifficulties::Change::Numbers, "A list by title only shows the new numbers.");
        view.type = DifficultyType::Physical;
        Require(update() == SongDifficulties::Change::Numbers, "So it does for another type.");
        expect("A list by title shows the type's numbers.");
        EditFilter(state, [](SongFilter &filter) { filter.difficulty.minimum = 0.01; });
        view.scale = DifficultyScale::Level;
        Require(update() == SongDifficulties::Change::List, "A list filtered by difficulty is made again.");

        // A new scan's songs come with their numbers.
        auto scanned = listed;
        difficulties.Fill(scanned.songs);
        state.FinishCatalog(std::move(scanned));
        difficulties.CatalogFinished();
        expect("Scanned songs carry the known numbers of the chosen type.");
        difficulties.Leave();
        Require(update(false) == SongDifficulties::Change::None, "Nothing is left to show.");
    }

    // The steps a difficulty is measured at: every multiplier the options can give goes to the nearest one.
    void TestDifficultyRates()
    {
        const auto steps = [](const double multiplier) { return DifficultyRate::Nearest(multiplier).Steps(); };
        // By whole hundredths, where no rounding can blur the middle.
        for (int hundredths = 50; hundredths <= 200; ++hundredths)
        {
            const int nearest = (hundredths * 2 + 5) / 10;
            Require(steps(hundredths / 100.0) == nearest, std::format("{} goes to step {}.", hundredths, nearest));
            Require(steps(hundredths * 0.01) == nearest, "So does the multiplier with another rounding.");
        }
        Require(steps(1.07) == 21 && steps(1.08) == 22, "1.07 is measured at 1.05, 1.08 at 1.10.");
        for (const auto &[multiplier, wanted] : std::initializer_list<std::pair<double, int>>{
                 {0.5, 10}, {0.5249999, 10}, {0.525, 11}, {1.0, 20}, {1.024, 20}, {1.0249999, 20}, {1.025, 21}, {1.026, 21},
                 {1.9749999, 39}, {1.975, 40}, {2.0, 40}, {0.1, 10}, {9.0, 40}})
            Require(steps(multiplier) == wanted, std::format("{} goes to step {}.", multiplier, wanted));
        for (int step = DifficultyRate::MinimumSteps; step <= DifficultyRate::MaximumSteps; ++step)
        {
            const auto rate = DifficultyRate::OfSteps(step);
            Require(rate && rate->Steps() == step && rate->IsOriginal() == (step == 20), "A step is named by its number.");
            Require(DifficultyRate::Nearest(rate->Multiplier()) == *rate, "It is its own nearest one.");
            Require(DifficultyRate::Nearest(std::nextafter(rate->Multiplier(), 0.0)) == *rate &&
                        DifficultyRate::Nearest(std::nextafter(rate->Multiplier(), 9.0)) == *rate, "Also a rounding away.");
        }
        Require(!DifficultyRate::OfSteps(9) && !DifficultyRate::OfSteps(41) && !DifficultyRate::OfSteps(-20), "Other numbers are no step.");
        const auto of = [](const int step) { return DifficultyRate::OfSteps(step).value(); };
        Require(of(21).IsNearer(of(22), of(20)) && !of(20).IsNearer(of(22), of(21)) && !of(21).IsNearer(of(22), of(21)), "The nearer step wins.");
        Require(of(20).IsNearer(of(21), of(22)) && !of(22).IsNearer(of(21), of(20)), "The slower one of two as near.");

        // A target BPM is another multiplier for each chart.
        DifficultyView view;
        view.accelerateUnit = PlayOptions::ScrollUnit::Bpm;
        view.accelerate = 178.5;
        SongCatalogPattern pattern;
        const auto multiplierAt = [&](const double bpm) {
            pattern.pattern.baseBpm = bpm;
            return view.MultiplierFor(pattern);
        };
        Require(DifficultyRate::Nearest(multiplierAt(170).value()) == of(21) && DifficultyRate::Nearest(multiplierAt(357).value()) == of(10),
                "Each chart has its own step.");
        Require(multiplierAt(1000) == 0.5 && multiplierAt(20) == 2.0, "Within what Accelerate may be.");
        Require(!multiplierAt(1e-307), "A base BPM no multiplier comes of gives none.");
        PlayOptions options;
        options.accelerateUnit = view.accelerateUnit;
        options.accelerate = view.accelerate;
        Require(multiplierAt(143) == options.AccelerateMultiplier(143), "It is the one the play takes.");
    }

    // Grades carried from the rate they were measured at to another one.
    void TestRateConversion()
    {
        const DifficultyRules rules;
        const auto at = [](const double multiplier) { return DifficultyRate::Nearest(multiplier); };
        std::string text = ChartText(0, 1);
        for (int measure = 0; measure < 8; ++measure)
        {
            for (int note = 0; note < 16; ++note)
                text += std::format("{}/16,{},0\n", note, (note * 5 + measure) % 7 < 3 ? 1 : 2);
            text += "--\n";
        }
        const auto chart = ParsedChart(text);
        const auto original = MeasuredValues(rules, chart).table;
        Require(MeasuredValues(rules, chart, at(1.0)).table == original, "1.00 is the chart as it is.");

        // To the measured rate itself: not a bit changes, also when the ratio is a rounding away from 1.
        for (const double multiplier : {1.0, std::nextafter(1.0, 2.0), std::nextafter(1.0, 0.0)})
        {
            auto same = original;
            rules.ConversionTo(multiplier, {}).Convert(same);
            Require(same == original, "A rate carried to itself changes nothing.");
        }
        double physical = 40, reading = 30, total = 45;
        RateConversion{}.Convert(physical, reading, total);
        Require(physical == 40 && reading == 30 && total == 45, "Nor does the conversion that is none.");

        // The formula: physical * k^2, reading * k^0.89, and the total by how the two join.
        const double k = 1.07 / 1.05;
        rules.ConversionTo(1.07, at(1.07)).Convert(physical, reading, total);
        const auto join = [](const double one, const double other) { return std::cbrt(one * one * one + other * other * other); };
        const auto close = [](const double value, const double wanted) { return std::abs(value / wanted - 1) < 1e-12; };
        const double physicalAt = 40 * std::pow(k, 2), readingAt = 30 * std::pow(k, 0.89);
        Require(close(physical, physicalAt) && close(reading, readingAt) &&
                    close(total, 45 * join(physicalAt, readingAt) / join(40, 30)), "The grades follow the formula.");
        constexpr double Endless = std::numeric_limits<double>::infinity();
        physical = 0, reading = 0, total = Endless;
        rules.ConversionTo(1.5, {}).Convert(physical, reading, total);
        Require(total == Endless, "A goal out of reach stays so.");
        physical = reading = total = 0;
        rules.ConversionTo(1.5, {}).Convert(physical, reading, total);
        Require(std::max({physical, reading, total}) == 0, "A goal that asks nothing still asks nothing.");

        // Measured: a faster play is harder, and the estimate from the step beside it is near.
        const auto totalOf = [](const DifficultyTable &table) { return table.buzzing[0][3].total; };
        double last = 0;
        for (const double multiplier : {0.5, 0.75, 1.0, 1.05, 1.1, 1.5, 2.0})
        {
            const auto measured = MeasuredValues(rules, chart, at(multiplier)).table;
            Require(totalOf(measured) > last, "A faster play asks more.");
            last = totalOf(measured);
            auto carried = MeasuredValues(rules, chart, at(multiplier <= 1.95 ? multiplier + 0.05 : 1.95)).table;
            rules.ConversionTo(multiplier, at(multiplier <= 1.95 ? multiplier + 0.05 : 1.95)).Convert(carried);
            for (std::size_t style = 0; style < measured.buzzing.size(); ++style)
                for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                {
                    const auto &grade = carried.buzzing[style][goal];
                    Require(std::max(grade.physical, grade.reading) <= grade.total, "No side asks more than both.");
                    Require(std::abs(grade.total / measured.buzzing[style][goal].total - 1) < 0.15,
                            std::format("Style {} goal {} at {}: {} for {}.", style, goal, multiplier, grade.total,
                                        measured.buzzing[style][goal].total));
                }
        }

        // GradesFor converts before it looks for the easiest, as converting every value first does.
        const auto listed = ListedStylesOf(original);
        for (const double multiplier : {0.5, 0.97, 1.03, 1.5, 2.0})
        {
            const auto conversion = rules.ConversionTo(multiplier, {});
            auto converted = original;
            conversion.Convert(converted);
            for (const auto type : {DifficultyType::Total, DifficultyType::Physical})
                for (const auto strokes : {DifficultyStrokes::One, DifficultyStrokes::Two})
                    for (const auto &basis : {DifficultyBasis{}, DifficultyBasis{DifficultyTool::Drum, std::nullopt},
                                              DifficultyBasis{DifficultyTool::Keyboard, 2}})
                        Require(GradesFor(listed, basis, strokes, type, conversion) ==
                                    GradesFor(ListedStylesOf(converted), basis, strokes, type), "The easiest at the shown rate.");
        }

        // A graph is in the chart's own time at any rate.
        const TemporaryDirectory folder("youmu-difficulty-rate-graph");
        const auto file = WriteChart(folder.Path() / "chart.ymp", text);
        const auto graphAt = [&](const double multiplier) {
            return rules.MeasureGraph(file.pattern, file.key.chartHash, at(multiplier), 0, {}, {}).value();
        };
        const auto slow = graphAt(1.0), fast = graphAt(1.45);
        Require(slow.hits.size() == fast.hits.size(), "Every note has its hit.");
        for (std::size_t hit = 0; hit < slow.hits.size(); ++hit)
            Require(std::abs((slow.hits[hit].time - fast.hits[hit].time).count()) <= 1, "The hits stand where the chart has them.");
        Require(std::ranges::max(fast.hits, {}, &DifficultyGraph::Hit::total).total > std::ranges::max(slow.hits, {}, &DifficultyGraph::Hit::total).total,
                "And ask more.");
    }

    // The values of other rates in the file: beside the chart's own, never in their place, and unknown to an older build.
    void TestDifficultyStoreRates()
    {
        const TemporaryDirectory folder("youmu-difficulty-store-rates");
        const auto file = folder.Path() / "Difficulty.sqlite3";
        const DifficultyStore store(file, "a");
        const auto rate = [](const double multiplier) { return DifficultyRate::Nearest(multiplier); };
        const auto record = [](const std::string &chart, const double base, const DifficultyRate at) {
            const auto styles = DifficultyRules::Styles().size();
            DifficultyRecord made{{chart, DifficultyWindows::At(50)}, {{}, {std::vector<StyleGrades>(styles), std::vector<StyleGrades>(styles)}}, at};
            double next = base;
            for (auto *const list : {&made.values.table.plain, &made.values.table.buzzing})
                for (auto &style : *list)
                    for (auto &grade : style)
                        grade = {next, next + 1, next + 2, {}}, next += 0.5;
            return made;
        };
        const auto save = [&](const std::vector<DifficultyRecord> &records) {
            const auto problem = store.Save(records);
            Require(!problem, "The values are kept: " + problem.value_or(""));
        };
        const auto nearest = [&](const DifficultyRecord &chart, const double wanted, const std::optional<DifficultyRate> known = {}) {
            const auto found = store.LoadNearest({{chart.key, rate(wanted), known}}, {});
            Require(std::holds_alternative<std::vector<StoredDifficulty>>(found), "The file is read.");
            const auto &values = std::get<std::vector<StoredDifficulty>>(found);
            Require(values.size() <= 1 && (values.empty() || values.front().key == chart.key), "One value for the chart asked for.");
            return values.empty() ? std::optional<StoredDifficulty>{} : std::optional{values.front()};
        };
        // What a build that knows only 1.00 does with the file (its statements, word for word).
        const auto olderBuild = [&](const DifficultyRecord *const saves) {
            sqlite_access::Failure failure;
            const auto db = sqlite_access::Connect(file, failure);
            Require(sqlite_access::SchemaOf(db.get(), failure) == 2, "An older build takes the file for its own.");
            const auto rules = ChartBytesHash("a").value();
            if (saves != nullptr)
            {
                const auto insert = sqlite_access::Prepare(
                    db.get(), "INSERT OR REPLACE INTO Tables (Rules, Chart, GreatWindow, GoodWindow, Grades) VALUES (?, ?, ?, ?, ?)", failure);
                const auto bytes = std::vector<std::byte>(2 * DifficultyRules::Styles().size() * DifficultyGoalCount * 25);
                sqlite_access::Text(db.get(), insert.get(), 1, rules, failure);
                sqlite_access::Text(db.get(), insert.get(), 2, saves->key.chartHash, failure);
                sqlite_access::Integer(db.get(), insert.get(), 3, saves->key.windows.great.count(), failure);
                sqlite_access::Integer(db.get(), insert.get(), 4, saves->key.windows.good.count(), failure);
                sqlite_access::Blob(db.get(), insert.get(), 5, bytes, failure);
                sqlite_access::Step(db.get(), insert.get(), failure);
            }
            const auto select = sqlite_access::Prepare(db.get(), "SELECT Chart, GreatWindow, GoodWindow, Grades FROM Tables WHERE Rules=?", failure);
            sqlite_access::Text(db.get(), select.get(), 1, rules, failure);
            std::set<std::string> charts;
            std::size_t rows = 0;
            while (!failure.Failed() && sqlite3_step(select.get()) == SQLITE_ROW)
            {
                charts.insert(sqlite_access::ReadText(select.get(), 0));
                ++rows;
            }
            Require(!failure.Failed() && rows == charts.size(), "An older build sees one value a chart.");
            return charts;
        };

        const auto own = record("chart 1", 10, {}), other = record("chart 2", 50, {});
        Require(!nearest(own, 1.5) && !std::filesystem::exists(file), "Looking makes no file.");
        save({own, other});
        Require(nearest(own, 1.5)->rate == rate(1.0) && nearest(own, 1.5)->styles == ListedStylesOf(own.values.table),
                "A file of only 1.00 gives that for every rate.");
        Require(!nearest(own, 1.5, rate(1.0)) && !nearest(own, 1.0, rate(1.0)), "What is known already is not read again.");
        Require(std::get<std::optional<DifficultyTable>>(store.LoadTable(own.key, rate(1.5))) == std::nullopt, "And has no table of another rate.");

        const auto fast = record("chart 1", 100, rate(1.5)), slow = record("chart 1", 5, rate(0.75)), alone = record("chart 3", 70, rate(1.2));
        save({fast, slow, alone});
        for (const auto &[wanted, found] : std::initializer_list<std::pair<double, const DifficultyRecord *>>{
                 {1.0, &own}, {1.5, &fast}, {2.0, &fast}, {1.3, &fast}, {1.25, &own}, {1.2, &own}, {0.75, &slow}, {0.5, &slow}, {0.85, &slow}, {0.9, &own}})
        {
            const auto value = nearest(own, wanted);
            Require(value && value->rate == found->rate && value->styles == ListedStylesOf(found->values.table),
                    std::format("The nearest value to {} is found.", wanted));
        }
        Require(!nearest(own, 1.5, rate(1.5)) && nearest(own, 1.5, rate(1.0))->rate == rate(1.5) && !nearest(own, 2.0, rate(1.9)),
                "Only a nearer value than the known one is news.");
        Require(nearest(alone, 1.0)->rate == rate(1.2) && !nearest(record("chart 4", 1, {}), 1.0), "A chart with one value at another rate has that one.");
        for (const auto *const kept : {&own, &fast, &slow, &alone})
            Require(std::get<std::optional<DifficultyTable>>(store.LoadTable(kept->key, kept->rate)) == kept->values.table, "Each rate has its table.");
        const auto original = store.Load();
        Require(std::get<std::vector<StoredDifficulty>>(original).size() == 2, "The first reading is of the charts' own values.");
        Require(std::get<std::vector<StoredDifficulty>>(DifficultyStore(file, "b").LoadNearest({{own.key, rate(1.5), {}}}, {})).empty(), "Other rules do not see them.");

        // Older and newer builds in turn on one file.
        Require(olderBuild(nullptr) == std::set<std::string>{"chart 1", "chart 2"}, "An older build sees none of the other rates.");
        const auto later = record("chart 5", 1, {});
        Require(olderBuild(&later).contains("chart 5"), "It goes on saving.");
        Require(nearest(later, 1.0) && nearest(own, 1.5)->rate == rate(1.5), "Both builds' values are there.");
        save({record("chart 5", 9, rate(1.1))});
        Require(olderBuild(nullptr).size() == 3 && nearest(later, 1.1)->rate == rate(1.1), "And again.");
        {
            sqlite_access::Failure failure;
            const auto db = sqlite_access::Connect(file, failure);
            sqlite_access::Execute(db.get(), "UPDATE RateTables SET Grades=x'01' WHERE Rate=30", failure);
            sqlite_access::Execute(db.get(), "UPDATE RateTables SET Rate=99 WHERE Rate=15", failure);
            Require(!failure.Failed(), "Values nobody can use.");
        }
        Require(!nearest(own, 1.5) && nearest(own, 0.75)->rate == rate(1.0), "They are left out.");
        std::stop_source stopped;
        static_cast<void>(stopped.request_stop());
        Require(std::get<std::vector<StoredDifficulty>>(store.LoadNearest({{own.key, rate(1.0), {}}}, stopped.get_token())).empty(), "A search given up reads nothing more.");
    }

    // Another Accelerate while charts are measured: the list has an estimate at once, then the measured value; what nobody
    // asks for any more is given up, and one value a chart is kept.
    void TestDifficultyQueueRates()
    {
        const TemporaryDirectory folder("youmu-difficulty-queue-rates");
        const DifficultyRules rules;
        std::vector<DifficultyChart> charts;
        for (const std::size_t notes : {std::size_t{16}, std::size_t{32}, std::size_t{520}})
            charts.push_back(WriteChart(folder.Path() / std::format("{}.ymp", charts.size()), ChartText(notes, charts.size())));
        const std::vector<DifficultyChart> shortOnes{charts[0], charts[1]};
        const auto rate = [](const double multiplier) { return DifficultyRate::Nearest(multiplier); };
        const auto asked = [&](std::vector<DifficultyChart> list, const double multiplier) {
            for (auto &chart : list)
                chart.rate = rate(multiplier);
            return list;
        };
        for (const auto &store : {std::optional<std::filesystem::path>{}, std::optional{folder.Path() / "Difficulty.sqlite3"}})
        {
            ChartDifficulties difficulties(store, DifficultyRules{});
            Watcher watcher(difficulties, shortOnes);
            const auto until = [&](const double multiplier) {
                watcher.Until(std::format("every value at {}", multiplier), [&] {
                    return std::ranges::all_of(shortOnes, [&](const DifficultyChart &chart) {
                        const auto *const value = difficulties.Find(chart.key);
                        return value != nullptr && value->rate == rate(multiplier);
                    });
                });
            };
            const auto exact = [&](const double multiplier) {
                for (const auto &chart : shortOnes)
                    Require(difficulties.Find(chart.key)->styles ==
                                ListedStylesOf(MeasuredValues(rules, ParsedChart(ReadWholeFile(chart.pattern).value()), rate(multiplier)).table),
                            "The value is the module's at that rate.");
            };
            difficulties.SetCharts(asked(shortOnes, 1.0));
            difficulties.Start();
            until(1.0);
            // The long chart runs at 1.5 when 0.75 is asked for: it is given up and not measured at 1.5 any more.
            auto list = asked(shortOnes, 1.5);
            list.push_back(asked({charts[2]}, 1.5).front());
            watcher.Rest(0);
            difficulties.SetCharts(list);
            until(1.5);
            exact(1.5);
            watcher.Until("the long chart", [&] { return difficulties.Measuring() == charts[2].key; });
            difficulties.SetCharts(asked(shortOnes, 0.75));
            Require(difficulties.Measuring() != charts[2].key, "The chart nobody asks for any more is given up.");
            until(0.75);
            exact(0.75);
            Require(difficulties.Find(charts[2].key) == nullptr, "It got no value.");
            // Back: from what is kept, with nothing to measure (the files are gone below).
            std::vector<std::string> texts;
            for (const auto &chart : shortOnes)
            {
                texts.push_back(ReadWholeFile(chart.pattern).value());
                std::filesystem::remove(chart.pattern);
            }
            for (const double multiplier : {1.0, 1.5, 0.75, 1.0})
            {
                difficulties.SetCharts(asked(shortOnes, multiplier));
                until(multiplier);
            }
            // Changes faster than anything can be read: the last one counts.
            for (int turn = 0; turn < 300; ++turn)
                difficulties.SetCharts(asked(shortOnes, turn % 3 == 0 ? 1.0 : turn % 3 == 1 ? 1.5 : 0.75));
            until(0.75);
            // A rate nobody measured, without the files: the nearest value stays.
            difficulties.SetCharts(asked(shortOnes, 1.4));
            until(1.5);
            for (std::size_t chart = 0; chart < shortOnes.size(); ++chart)
                WriteTextFile(shortOnes[chart].pattern, texts[chart]);
            exact(1.5);
            Require(watcher.problems.empty(), "Nothing went wrong.");
        }
    }

    // The shown numbers of a list at another Accelerate, and when its order follows.
    void TestSongDifficultiesRates()
    {
        const TemporaryDirectory folder("youmu-song-difficulty-rates");
        const auto file = folder.Path() / "Difficulty.sqlite3";
        const DifficultyRules rules;
        SongSelectionState state;
        std::vector<DifficultyChart> charts;
        std::vector<PatternDocument> documents;
        SongCatalogLoadResult catalog;
        for (std::size_t song = 0; song < 3; ++song)
        {
            auto text = ChartText(48 - 16 * song, song);
            text.replace(text.find("Base BPM: 170"), 13, std::format("Base BPM: {}", 100 + 50 * song));
            charts.push_back(WriteChart(folder.Path() / std::format("{}.ymp", song), text));
            documents.push_back(ParsedChart(text));
            auto &entry = catalog.songs.emplace_back();
            entry.metadataPath = std::to_string(song);
            entry.music.names = {std::format("Song {}", song)};
            auto &pattern = entry.patterns.emplace_back();
            pattern.patternPath = charts.back().pattern;
            pattern.pattern = documents.back();
            pattern.noteCount = charts.back().noteCount;
            pattern.chartHash = charts.back().key.chartHash;
        }
        state.FinishCatalog(std::move(catalog));
        ChartDifficulties source(file, DifficultyRules{});
        SongDifficulties difficulties(source, state);
        DifficultyView view;
        difficulties.Enter(view);
        const auto pattern = [&](const std::size_t song) -> const SongCatalogPattern & { return state.Catalog().songs[song].patterns.front(); };
        const auto rateOf = [&](const std::size_t song) { return DifficultyRate::Nearest(view.MultiplierFor(pattern(song)).value()); };
        std::size_t lists = 0;
        const auto update = [&](const double seconds = Frame) {
            const auto change = difficulties.Update(view, seconds, true);
            lists += change == SongDifficulties::Change::List ? 1U : 0U;
            return change;
        };
        // Its frames are a millisecond, no longer than they take, so the order does not stop waiting before its time.
        const auto untilMeasured = [&] {
            const auto deadline = std::chrono::steady_clock::now() + Patience;
            const auto done = [&] {
                for (std::size_t song = 0; song < 3; ++song)
                    if (const auto *const value = source.Find(charts[song].key); value == nullptr || value->rate != rateOf(song))
                        return false;
                return true;
            };
            while (!done())
            {
                Require(std::chrono::steady_clock::now() < deadline, "The charts are measured at the chosen rate.");
                static_cast<void>(update(0.001));
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            static_cast<void>(update());
        };
        // The numbers of tables measured at `rate` of each song, carried over to the view's multiplier.
        const auto expect = [&](const auto &rateOfSong, const std::string &what) {
            for (std::size_t song = 0; song < 3; ++song)
            {
                const DifficultyRate rate = rateOfSong(song);
                auto table = MeasuredValues(rules, documents[song], rate).table;
                rules.ConversionTo(view.MultiplierFor(pattern(song)).value(), rate).Convert(table);
                for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                    Require(pattern(song).difficultyGoals.at(goal) == rules.Shown(ListedGrade(table, view, goal), view.scale), what);
                Require(pattern(song).calculatedDifficulty == pattern(song).difficultyGoals[static_cast<std::size_t>(view.goal)], what);
            }
        };
        untilMeasured();
        expect(rateOf, "At 1.00 the numbers are the measured ones.");
        const auto plain = pattern(0).calculatedDifficulty;

        // Between two steps nothing is measured: 1.02 is worked out from 1.00, at once.
        view.accelerate = 1.02;
        Require(update() == SongDifficulties::Change::List, "Nothing is to be read for it, so the order follows at once.");
        expect(rateOf, "A rate between two steps is worked out from the nearest.");
        Require(pattern(0).calculatedDifficulty > plain, "A faster play is harder.");

        // Another step: worked out from 1.00 in the first Update, then the measured one.
        view.accelerate = 1.5;
        lists = 0;
        Require(update() == SongDifficulties::Change::Numbers, "The numbers change at once; the order waits for stored values.");
        expect([](std::size_t) { return DifficultyRate{}; }, "Until it is measured a chart shows the estimate.");
        int frames = 0;
        for (; lists == 0 && frames < 60; ++frames)
            static_cast<void>(update());
        Require(frames * Frame <= SongDifficulties::OrderWaitSeconds + 2 * Frame, "The order waits no longer than that.");
        untilMeasured();
        expect(rateOf, "Then the measured numbers.");
        view.type = DifficultyType::Physical;
        static_cast<void>(update());
        expect(rateOf, "Of either type.");
        view.basis = {DifficultyTool::Drum, std::nullopt};
        view.strokes = DifficultyStrokes::One;
        static_cast<void>(update());
        expect(rateOf, "And of any way of playing.");
        view = {};
        view.accelerate = 1.5;
        static_cast<void>(update());

        // From here on nothing can be measured. Back to stored rates: the list is ordered once.
        for (const auto &chart : charts)
            std::filesystem::remove(chart.pattern);
        for (const double multiplier : {1.0, 1.5, 1.0})
        {
            view.accelerate = multiplier;
            lists = 0;
            const auto asked = std::chrono::steady_clock::now();
            static_cast<void>(update());
            Require(lists == 0, "The order waits for the stored values.");
            untilMeasured();
            const bool slow = std::chrono::steady_clock::now() - asked > std::chrono::milliseconds{150};
            Require(slow || lists == 1, "And then follows once.");
            expect(rateOf, "The stored values come back as they were.");
        }
        Require(pattern(0).calculatedDifficulty == plain, "1.00 is what it was, to the last bit.");

        // A target BPM: every chart at its own rate, from what is there.
        view.accelerateUnit = PlayOptions::ScrollUnit::Bpm;
        view.accelerate = 150;
        static_cast<void>(update());
        Require(rateOf(0).Steps() == 30 && rateOf(1).IsOriginal() && rateOf(2).Steps() == 15, "Each chart has its own rate.");
        const auto deadline = std::chrono::steady_clock::now() + Patience;
        while (source.Find(charts[0].key)->rate != rateOf(0))
        {
            Require(std::chrono::steady_clock::now() < deadline, "The stored value of the faster chart comes.");
            static_cast<void>(update());
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        expect([&](const std::size_t song) { return song == 2 ? DifficultyRate{} : rateOf(song); }, "Measured where there is one, worked out where there is none.");

        // A record's own Accelerate, whatever is chosen now.
        PlayOptions played;
        played.accelerate = 1.25;
        const auto number = difficulties.NumberWith(pattern(1), played);
        view.accelerateUnit = PlayOptions::ScrollUnit::Multiplier;
        view.accelerate = 1.25;
        static_cast<void>(update());
        Require(number && std::abs(*number - *pattern(1).calculatedDifficulty) < 1e-9, "It is the number the list shows at that Accelerate.");
        difficulties.Leave();
    }

    // The way of playing a shown difficulty is of: nothing chosen is the chart's own value, as before there was a choice.
    void TestDifficultyBasis()
    {
        const DifficultyRules rules;
        // Both colours at an even pace, so the ways of playing ask different things.
        std::string text = ChartText(0, 1);
        for (int measure = 0; measure < 6; ++measure)
        {
            for (int note = 0; note < 48; ++note)
                text += std::format("{}/48,{},0\n", note, measure % 2 + 1);
            text += "--\n";
        }
        const auto [difficulty, table] = MeasuredValues(rules, ParsedChart(text));
        const auto listed = ListedStylesOf(table);
        const auto styles = DifficultyRules::Styles();
        Require(listed.size() == styles.size(), "The list keeps every way of playing.");
        for (std::size_t style = 0; style < styles.size(); ++style)
            for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                Require(listed[style].total[goal] == table.buzzing[style][goal].total &&
                            listed[style].physical[goal] == table.buzzing[style][goal].physical,
                        "It keeps the values with mono buzz.");
        const auto totalsFor = [](const ListedStyles &kept, const DifficultyBasis &basis, const DifficultyStrokes strokes) {
            return GradesFor(kept, basis, strokes, DifficultyType::Total);
        };

        std::size_t others = 0;
        for (const auto strokes : {DifficultyStrokes::One, DifficultyStrokes::Two})
        {
            const auto own = totalsFor(listed, {}, strokes);
            Require(own == difficulty.grades[static_cast<std::size_t>(strokes)],
                    "With nothing chosen the grades are the chart's own: the easiest on the keyboard.");
            const auto drum = totalsFor(listed, {DifficultyTool::Drum, std::nullopt}, strokes);
            for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                Require(drum[goal] == Easiest(table.buzzing, DifficultyTool::Drum, strokes, goal) && std::isfinite(drum[goal]),
                        "The drum's easiest is the lowest of the drum's rows the strokes hold.");
            for (std::size_t style = 0; style < styles.size(); ++style)
            {
                const auto chosen = totalsFor(listed, {styles[style].tool, style}, strokes);
                Require(chosen == listed[style].total, "A chosen way of playing is its own row, whatever the strokes.");
                Require(GradesFor(listed, {styles[style].tool, style}, strokes, DifficultyType::Physical) == listed[style].physical,
                        "So is its physical difficulty.");
                const auto &easiest = styles[style].tool == DifficultyTool::Drum ? drum : own;
                for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                    Require(!Plays(styles[style], styles[style].tool, strokes) || easiest[goal] <= chosen[goal],
                            "The easiest asks no more than any way of playing it is the easiest of.");
                others += chosen != own ? 1U : 0U;
            }
        }
        Require(others > 0, "Some way of playing asks something else than the easiest.");
        for (const auto tool : {DifficultyTool::Keyboard, DifficultyTool::Drum})
        {
            const auto one = totalsFor(listed, {tool, std::nullopt}, DifficultyStrokes::One);
            const auto two = totalsFor(listed, {tool, std::nullopt}, DifficultyStrokes::Two);
            for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                Require(two[goal] <= one[goal], "A second stroke only adds ways of playing, on either tool.");
        }

        // By the module's name.
        for (std::size_t style = 0; style < styles.size(); ++style)
        {
            Require(DifficultyRules::FindStyle(styles[style].name) == style, "A way of playing is found by its name.");
            Require(Plays(styles[style], styles[style].tool, DifficultyStrokes::Two) &&
                        Plays(styles[style], styles[style].tool, DifficultyStrokes::One) == (styles[style].strokes == DifficultyStrokes::One),
                    "A hand of one stroke plays the ways without double strokes, of its own tool.");
            const auto other = styles[style].tool == DifficultyTool::Drum ? DifficultyTool::Keyboard : DifficultyTool::Drum;
            Require(!Plays(styles[style], other, DifficultyStrokes::Two), "No way of playing is of both tools.");
        }
        for (const std::string_view unknown : {"", "Easiest", "없는타법", "0"})
            Require(!DifficultyRules::FindStyle(unknown), "A name the module does not have is not found.");

        // Values that lack a way of playing leave its goals out of reach.
        const auto unreachable = [](const GoalGrades &grades) {
            return std::ranges::all_of(grades, [](const double grade) { return std::isinf(grade); });
        };
        const ListedStyles fewer(listed.begin(), listed.begin() + 2);
        for (const auto type : {DifficultyType::Total, DifficultyType::Physical})
        {
            Require(unreachable(GradesFor(fewer, {styles.back().tool, styles.size() - 1}, DifficultyStrokes::Two, type)) &&
                        unreachable(GradesFor({}, {}, DifficultyStrokes::Two, type)) &&
                        unreachable(GradesFor({}, {DifficultyTool::Drum, std::nullopt}, DifficultyStrokes::One, type)),
                    "A way of playing the values lack has no grade.");
            Require(!rules.Shown(GradesFor({}, {}, DifficultyStrokes::Two, type).front(), DifficultyScale::Level),
                    "And shows no number.");
        }
    }

    // The physical difficulty the easiest shows is of the way of playing with the lowest total, goal by goal: not the lowest
    // physical one, and the first of equal totals as the difficulty panel chooses it.
    void TestDifficultyTypeOfTheEasiest()
    {
        const auto styles = DifficultyRules::Styles();
        std::vector<std::size_t> one, two; // The keyboard's ways of playing by their strokes.
        for (std::size_t style = 0; style < styles.size(); ++style)
            if (styles[style].tool == DifficultyTool::Keyboard)
                (styles[style].strokes == DifficultyStrokes::One ? one : two).push_back(style);
        Require(one.size() > 2 && !two.empty(), "The keyboard has ways of playing of both strokes.");
        ListedStyles listed(styles.size());
        for (auto &style : listed)
        {
            style.total.fill(100);
            style.physical.fill(90);
        }
        const auto set = [&listed](const std::size_t style, const std::size_t goal, const double total, const double physical) {
            listed[style].total[goal] = total;
            listed[style].physical[goal] = physical;
        };
        constexpr double Endless = std::numeric_limits<double>::infinity();
        set(one[1], 0, 50, 45); // The easiest in total, with the harder strokes.
        set(one[2], 0, 60, 10);
        set(one[1], 1, 50, 30); // Equal in total: the first one's.
        set(one[2], 1, 50, 20);
        set(one[0], 2, 50, 40); // Two strokes are easier; another way of playing for this goal than for the others.
        set(two[0], 2, 40, 39);
        for (auto &style : listed) // Out of reach for all, whatever its strokes would ask.
        {
            style.total[3] = Endless;
            style.physical[3] = 0;
        }
        const auto physicals = [&](const DifficultyBasis &basis, const DifficultyStrokes strokes) {
            return GradesFor(listed, basis, strokes, DifficultyType::Physical);
        };
        Require(physicals({}, DifficultyStrokes::One) == GoalGrades{45, 30, 40, Endless, 90, 90},
                "With one stroke each goal shows the physical difficulty of its own easiest way of playing.");
        Require(physicals({}, DifficultyStrokes::Two) == GoalGrades{45, 30, 39, Endless, 90, 90},
                "A second stroke changes the goal it makes easier.");
        Require(GradesFor(listed, {}, DifficultyStrokes::Two, DifficultyType::Total) == GoalGrades{50, 50, 40, Endless, 100, 100},
                "The totals are the lowest ones.");
        for (const auto strokes : {DifficultyStrokes::One, DifficultyStrokes::Two})
        {
            Require(physicals({DifficultyTool::Keyboard, one[2]}, strokes) == GoalGrades{10, 20, 90, Endless, 90, 90} &&
                        physicals({DifficultyTool::Keyboard, two[0]}, strokes)[2] == 39,
                    "A chosen way of playing shows its own, whatever the strokes.");
            Require(physicals({DifficultyTool::Drum, std::nullopt}, strokes) == GoalGrades{90, 90, 90, Endless, 90, 90},
                    "The drum has its own easiest.");
        }
    }

    // A file as the builds before the physical difficulty was shown wrote it, byte by byte: its charts keep their values
    // and show both types without being measured again.
    void TestDifficultyStoreBefore()
    {
        static_assert(DifficultyStore::SchemaVersion == 2, "Another schema is another file of an older build.");
        const TemporaryDirectory folder("youmu-difficulty-before");
        const auto file = folder.Path() / "Difficulty.sqlite3";
        const DifficultyRules rules;
        const auto styles = DifficultyRules::Styles().size();
        // The plain list and then the buzzing one: way of playing by way of playing and goal by goal the physical, reading
        // and total grades, and a byte for how they were reached.
        std::vector<std::byte> blob;
        double next = 1.5;
        for (std::size_t grade = 0; grade < 2 * styles * DifficultyGoalCount; ++grade, next += 0.75)
        {
            const std::array numbers{next, next + 1, next + 2};
            const auto bytes = std::as_bytes(std::span(numbers));
            blob.insert(blob.end(), bytes.begin(), bytes.end());
            blob.push_back(std::byte{3});
        }
        const DifficultyKey key{std::string(64, 'c'), DifficultyWindows::At(50)};
        {
            sqlite_access::Failure failure;
            const auto db = sqlite_access::Connect(file, failure);
            sqlite_access::Execute(db.get(),
                                   "CREATE TABLE Difficulties (Rules TEXT NOT NULL, Chart TEXT NOT NULL, GreatWindow INTEGER NOT "
                                   "NULL, GoodWindow INTEGER NOT NULL, Strokes INTEGER NOT NULL, Perfect REAL NOT NULL, FullCombo "
                                   "REAL NOT NULL, Accuracy99 REAL NOT NULL, Accuracy96 REAL NOT NULL, Accuracy90 REAL NOT NULL, "
                                   "Accuracy85 REAL NOT NULL, PRIMARY KEY (Rules, Chart, GreatWindow, GoodWindow, Strokes)) "
                                   "WITHOUT ROWID", failure);
            sqlite_access::Execute(db.get(),
                                   "CREATE TABLE Tables (Rules TEXT NOT NULL, Chart TEXT NOT NULL, GreatWindow INTEGER NOT NULL, "
                                   "GoodWindow INTEGER NOT NULL, Grades BLOB NOT NULL, PRIMARY KEY (Rules, Chart, GreatWindow, "
                                   "GoodWindow))", failure);
            sqlite_access::SetSchema(db.get(), 2, failure);
            const auto insert = sqlite_access::Prepare(db.get(), "INSERT INTO Tables VALUES (?, ?, ?, ?, ?)", failure);
            sqlite_access::Text(db.get(), insert.get(), 1, ChartBytesHash(rules.Text()).value(), failure);
            sqlite_access::Text(db.get(), insert.get(), 2, key.chartHash, failure);
            sqlite_access::Integer(db.get(), insert.get(), 3, key.windows.great.count(), failure);
            sqlite_access::Integer(db.get(), insert.get(), 4, key.windows.good.count(), failure);
            sqlite_access::Blob(db.get(), insert.get(), 5, blob, failure);
            sqlite_access::Step(db.get(), insert.get(), failure);
            Require(!failure.Failed(), "The older file is made.");
        }
        const auto loaded = DifficultyStore(file, rules.Text()).Load();
        const auto *const kept = std::get_if<std::vector<StoredDifficulty>>(&loaded);
        Require(kept != nullptr && kept->size() == 1, "The older file's chart is read.");
        Require(kept->front().key == key && kept->front().styles.size() == styles, "It has its value of every way of playing.");
        double physical = 1.5 + 0.75 * static_cast<double>(styles * DifficultyGoalCount);
        for (const auto &style : kept->front().styles)
            for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal, physical += 0.75)
                Require(style.physical[goal] == physical && style.total[goal] == physical + 2,
                        "Both types come from the buzzing list, exactly.");
        const auto table = DifficultyStore(file, rules.Text()).LoadTable(key, {});
        const auto *const whole = std::get_if<std::optional<DifficultyTable>>(&table);
        Require(whole != nullptr && whole->has_value() && ListedStylesOf(**whole) == kept->front().styles,
                "The list and the difficulty panel read the same values.");
    }

    // A library of 5,000 measured charts: what reading the kept values takes, the memory they take, and what another
    // way of playing costs on the frame that shows it (nothing is measured or read again).
    void TestDifficultyBasisManyCharts()
    {
        constexpr std::size_t Charts = 5000;
        const TemporaryDirectory folder("youmu-difficulty-basis-many");
        const auto file = folder.Path() / "Difficulty.sqlite3";
        const DifficultyRules rules;
        const auto styles = DifficultyRules::Styles();
        const auto document = ParsedChart(ChartText(8, 1));
        const auto windows = DifficultyWindows::At(document.judgementLevel);
        // As a file hash looks: 64 hex digits that differ from the first one on.
        const auto hashOf = [](const std::size_t chart) {
            std::string hash;
            for (std::uint64_t word = 0; word < 4; ++word)
            {
                std::uint64_t mixed = (static_cast<std::uint64_t>(chart) + 1) * 0x9E3779B97F4A7C15ULL + word * 0xBF58476D1CE4E5B9ULL;
                mixed ^= mixed >> 31;
                mixed *= 0x94D049BB133111EBULL;
                hash += std::format("{:016x}", mixed ^ (mixed >> 29));
            }
            return hash;
        };
        // Every chart its own values, in no order by its number.
        const auto totalOf = [](const std::size_t chart, const std::size_t style, const std::size_t goal) {
            return 1.0 + static_cast<double>(chart * 7919 % 1013) * 0.01 + static_cast<double>((style * 5 + chart) % 11) * 0.3 -
                   static_cast<double>(goal) * 0.05;
        };
        // Below its total, in another order of the charts and of the ways of playing.
        const auto physicalOf = [&totalOf](const std::size_t chart, const std::size_t style, const std::size_t goal) {
            return totalOf(chart, style, goal) * (0.5 + static_cast<double>((chart * 31 + style * 7) % 17) * 0.02);
        };
        {
            std::vector<DifficultyRecord> records;
            records.reserve(Charts);
            for (std::size_t chart = 0; chart < Charts; ++chart)
            {
                auto &record = records.emplace_back(DifficultyKey{hashOf(chart), windows}, DifficultyValues{});
                auto &table = record.values.table;
                table.plain.resize(styles.size());
                table.buzzing.resize(styles.size());
                for (std::size_t style = 0; style < styles.size(); ++style)
                    for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                    {
                        const double total = totalOf(chart, style, goal);
                        table.plain[style][goal] = {total, total, total + 1, {}};
                        table.buzzing[style][goal] = {physicalOf(chart, style, goal), total / 2, total, {.mash = 1, .buzzes = true}};
                    }
                for (std::size_t strokes = 0; strokes < DifficultyStrokesCount; ++strokes)
                    record.values.difficulty.grades[strokes] = GradesFor(ListedStylesOf(table), {}, static_cast<DifficultyStrokes>(strokes), DifficultyType::Total);
            }
            const auto problem = DifficultyStore(file, rules.Text()).Save(records);
            Require(!problem, "The values are kept: " + problem.value_or(""));
        }
        const auto milliseconds = [](const std::chrono::steady_clock::duration time) {
            return std::chrono::duration<double, std::milli>(time).count();
        };
        auto began = std::chrono::steady_clock::now();
        const auto loaded = DifficultyStore(file, rules.Text()).Load();
        const auto readTime = std::chrono::steady_clock::now() - began;
        const auto *const kept = std::get_if<std::vector<StoredDifficulty>>(&loaded);
        Require(kept != nullptr && kept->size() == Charts, "Every chart is read.");
        std::size_t bytes = 0;
        for (const auto &value : *kept)
            bytes += sizeof(value) + value.styles.capacity() * sizeof(ListedStyle) + value.key.chartHash.capacity() + 1;
        Require(kept->front().styles.size() == styles.size() && bytes < Charts * 4096, "A chart's values take under 4 KiB.");

        // The song list of those charts, ordered by difficulty.
        SongSelectionState state;
        SongCatalogLoadResult catalog;
        catalog.songs.reserve(Charts);
        for (std::size_t chart = 0; chart < Charts; ++chart)
        {
            auto &entry = catalog.songs.emplace_back();
            entry.metadataPath = std::to_string(chart);
            entry.music.names = {std::format("Song {}", chart)};
            auto &pattern = entry.patterns.emplace_back();
            pattern.patternPath = folder.Path() / std::format("{}.ymp", chart);
            pattern.pattern = document;
            pattern.noteCount = 8;
            pattern.chartHash = hashOf(chart);
        }
        state.SetSort(SongSelectionState::SortMode::Difficulty);
        state.FinishCatalog(std::move(catalog));
        ChartDifficulties source(file, DifficultyRules{});
        SongDifficulties difficulties(source, state);
        DifficultyView view;
        difficulties.Enter(view);
        const auto shown = [&](const std::size_t chart) { return state.Catalog().songs[chart].patterns.front().calculatedDifficulty; };
        const auto deadline = std::chrono::steady_clock::now() + Patience;
        while (!shown(Charts - 1) || !shown(0))
        {
            Require(std::chrono::steady_clock::now() < deadline, "The kept values come.");
            static_cast<void>(difficulties.Update(view, Frame, true));
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        // Every tool and way of playing in turn, as the option would choose them.
        std::vector<DifficultyBasis> bases{{DifficultyTool::Drum, std::nullopt}};
        for (std::size_t style = 0; style < styles.size(); ++style)
            bases.push_back({styles[style].tool, style});
        bases.push_back({});
        auto longestNumbers = std::chrono::steady_clock::duration::zero(), longestList = longestNumbers, longestGoal = longestNumbers,
             longestType = longestNumbers, longestTypeList = longestNumbers;
        // Another goal first, to compare with: the option that was there before changes every number the same way.
        for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
        {
            view.goal = static_cast<DifficultyGoal>(goal);
            began = std::chrono::steady_clock::now();
            static_cast<void>(difficulties.Update(view, Frame, true));
            longestGoal = std::max(longestGoal, std::chrono::steady_clock::now() - began);
        }
        for (const auto &basis : bases)
        {
            view.basis = basis;
            began = std::chrono::steady_clock::now();
            const auto change = difficulties.Update(view, Frame, true);
            const auto numbered = std::chrono::steady_clock::now();
            state.RebuildVisibleSongs();
            const auto listed = std::chrono::steady_clock::now();
            longestNumbers = std::max(longestNumbers, numbered - began);
            longestList = std::max(longestList, listed - numbered);
            Require(change == SongDifficulties::Change::List, "Another way of playing asks for the list in its order.");
            const auto goal = static_cast<std::size_t>(view.goal);
            for (const std::size_t chart : {std::size_t{0}, Charts / 3, Charts - 1})
            {
                double grade = basis.style ? totalOf(chart, *basis.style, goal) : std::numeric_limits<double>::infinity();
                for (std::size_t style = 0; !basis.style && style < styles.size(); ++style)
                    if (Plays(styles[style], basis.tool, view.strokes))
                        grade = std::min(grade, totalOf(chart, style, goal));
                Require(shown(chart) == rules.Shown(grade, view.scale), "Every chart shows the chosen way of playing's number.");
            }
            std::vector<double> numbers;
            for (const std::size_t song : state.VisibleSongs())
                numbers.push_back(shown(song).value_or(std::numeric_limits<double>::infinity()));
            Require(numbers.size() == Charts && (std::ranges::is_sorted(numbers) || std::ranges::is_sorted(numbers, std::greater{})),
                    "The list is in the order of the new numbers.");
        }
        // The type back and forth, as quick choices of the option would: for the easiest and for a chosen way of playing.
        for (std::size_t change = 0; change < 40; ++change)
        {
            view.type = change % 2 == 0 ? DifficultyType::Physical : DifficultyType::Total;
            view.basis = change < 20 ? DifficultyBasis{} : DifficultyBasis{styles.front().tool, 0};
            began = std::chrono::steady_clock::now();
            const auto asked = difficulties.Update(view, Frame, true);
            const auto numbered = std::chrono::steady_clock::now();
            state.RebuildVisibleSongs();
            longestType = std::max(longestType, numbered - began);
            longestTypeList = std::max(longestTypeList, std::chrono::steady_clock::now() - numbered);
            Require(asked == SongDifficulties::Change::List, "Another type asks for the list in its order.");
            const auto goal = static_cast<std::size_t>(view.goal);
            for (const std::size_t chart : {std::size_t{0}, Charts / 3, Charts - 1})
            {
                std::optional<std::size_t> of = view.basis.style;
                for (std::size_t style = 0; !view.basis.style && style < styles.size(); ++style)
                {
                    const bool easier = !of || totalOf(chart, style, goal) < totalOf(chart, *of, goal);
                    if (Plays(styles[style], view.basis.tool, view.strokes) && easier)
                        of = style;
                }
                const double grade = view.type == DifficultyType::Physical ? physicalOf(chart, of.value(), goal)
                                                                           : totalOf(chart, of.value(), goal);
                Require(shown(chart) == rules.Shown(grade, view.scale), "Every chart shows the chosen type's number.");
            }
        }
        // Another Accelerate, back and forth: every number is worked out anew on that frame, and the thread reads the values
        // of 1.50 for the ones of 1.00 and the other way round. One value a chart is kept, however often it changes.
        {
            std::vector<DifficultyRecord> records;
            const auto kept15 = DifficultyRate::Nearest(1.5);
            for (std::size_t chart = 0; chart < Charts; ++chart)
            {
                auto &record = records.emplace_back(DifficultyKey{hashOf(chart), windows}, DifficultyValues{}, kept15);
                record.values.table.plain.resize(styles.size());
                record.values.table.buzzing.resize(styles.size());
                for (std::size_t style = 0; style < styles.size(); ++style)
                    for (std::size_t goal = 0; goal < DifficultyGoalCount; ++goal)
                        record.values.table.buzzing[style][goal] = {1, 1, totalOf(chart, style, goal) * 2, {}};
            }
            const auto problem = DifficultyStore(file, rules.Text()).Save(records);
            Require(!problem, "The values of the other rate are kept: " + problem.value_or(""));
        }
        view = {};
        static_cast<void>(difficulties.Update(view, Frame, true));
        auto longestRate = std::chrono::steady_clock::duration::zero(), longestRead = longestRate, longestTaken = longestRate;
        for (std::size_t change = 0; change < 12; ++change)
        {
            view.accelerate = change % 2 == 0 ? 1.5 : 1.0;
            const auto wanted = DifficultyRate::Nearest(view.accelerate);
            began = std::chrono::steady_clock::now();
            static_cast<void>(difficulties.Update(view, Frame, true));
            longestRate = std::max(longestRate, std::chrono::steady_clock::now() - began);
            const auto asked = std::chrono::steady_clock::now();
            while (source.Find({hashOf(Charts - 1), windows})->rate != wanted || source.Find({hashOf(0), windows})->rate != wanted)
            {
                Require(std::chrono::steady_clock::now() - asked < Patience, "The stored values of the rate come.");
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                began = std::chrono::steady_clock::now();
                static_cast<void>(difficulties.Update(view, Frame, true));
                longestTaken = std::max(longestTaken, std::chrono::steady_clock::now() - began);
            }
            longestRead = std::max(longestRead, std::chrono::steady_clock::now() - asked);
            for (const std::size_t chart : {std::size_t{0}, Charts / 3, Charts - 1})
            {
                double grade = std::numeric_limits<double>::infinity();
                for (std::size_t style = 0; style < styles.size(); ++style)
                    if (Plays(styles[style], view.basis.tool, view.strokes))
                        grade = std::min(grade, totalOf(chart, style, static_cast<std::size_t>(view.goal)));
                Require(shown(chart) == rules.Shown(change % 2 == 0 ? grade * 2 : grade, view.scale), "Every chart shows the stored value of the rate.");
            }
        }
        view.accelerate = 1.02;
        began = std::chrono::steady_clock::now();
        static_cast<void>(difficulties.Update(view, Frame, true));
        const auto between = std::chrono::steady_clock::now() - began;
        std::cout << std::format("  difficulty rates: {} charts at another stored rate: that frame {:.2f} ms, read in {:.1f} ms, the frame that "
                                 "takes them {:.2f} ms; between two steps {:.2f} ms\n",
                                 Charts, milliseconds(longestRate), milliseconds(longestRead), milliseconds(longestTaken), milliseconds(between));
        std::cout << std::format("  difficulty basis: {} charts read in {:.1f} ms, {:.2f} MiB kept ({} bytes a chart); "
                                 "another way of playing: numbers {:.2f} ms, list {:.2f} ms at most; another goal: numbers {:.2f} ms; "
                                 "another type: numbers {:.2f} ms, list {:.2f} ms\n",
                                 Charts, milliseconds(readTime), static_cast<double>(bytes) / (1024.0 * 1024.0), bytes / Charts,
                                 milliseconds(longestNumbers), milliseconds(longestList), milliseconds(longestGoal),
                                 milliseconds(longestType), milliseconds(longestTypeList));
#ifndef _DEBUG
        // The numbers of every chart are made again on one frame, as for another goal: it stays within one at 60 Hz.
        Require(milliseconds(std::max({longestNumbers, longestType, longestTaken})) < 1000.0 / 60.0,
                "Another way of playing or type, and the stored values of a rate, fit a frame.");
        // Another Accelerate works every number out of another rate and asks for the stored ones as well.
        Require(milliseconds(std::max(longestRate, between)) < 2000.0 / 60.0, "Another Accelerate takes two frames at most.");
#endif
        difficulties.Leave();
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

    // A chart saved while its difficulty is measured: a value is of the bytes its hash names, or there is none.
    void TestDifficultyOfSavedFile()
    {
        TemporaryDirectory folder("difficulty-saved-file");
        const auto file = folder.Path() / "chart.ymp";
        const DifficultyRules rules;
        const std::string texts[]{ChartText(32, 1), ChartText(64, 2)};
        const auto first = WriteChart(file, texts[0]);
        const std::array rates{DifficultyRate{}, DifficultyRate::Nearest(1.5)};
        std::array<ChartDifficulty, rates.size()> expected;
        for (std::size_t rate = 0; rate < rates.size(); ++rate)
        {
            expected[rate] = MeasuredValues(rules, ParsedChart(texts[0]), rates[rate]).difficulty;
            Require(expected[rate] != MeasuredValues(rules, ParsedChart(texts[1]), rates[rate]).difficulty, "The two charts differ.");
        }
        int measured = 0;
        const std::jthread saves([&](const std::stop_token stop) {
            for (std::size_t save = 1; !stop.stop_requested(); ++save)
                static_cast<void>(ReplaceWholeFile(file, {texts[save % 2]}));
        });
        for (int round = 0; round < 1'000; ++round)
        {
            const auto rate = static_cast<std::size_t>(round) % rates.size();
            const auto result = rules.MeasureFile(file, first.key.chartHash, rates[rate], {});
            const auto *const values = std::get_if<DifficultyValues>(&result);
            Require(values == nullptr || values->difficulty == expected[rate], "The value is of the chart that was asked for.");
            measured += values != nullptr ? 1 : 0;
        }
        Require(measured > 0, "Some rounds find that chart.");
    }
} // namespace tests
