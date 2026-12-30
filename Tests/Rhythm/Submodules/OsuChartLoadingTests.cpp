#include "Catalog/ChartHash.h"
#include "Catalog/OsuChartFile.h"
#include "Catalog/SongCatalog.h"
#include "ChartBuilder.h"
#include "Difficulty/ChartDifficulties.h"
#include "Mode/ChartLoading.h"
#include "Records/RecordReplayCheck.h"
#include "ReplaySupport.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "Taiko/TaikoMode.h"
#include <chrono>
#include <format>
#include <sstream>
#include <thread>

// How the game opens a .osu file as a chart. These tests build without the library that knows the format, so a reader
// of their own stands in for it: a line of its files is a note, "<microseconds> <type>". The real reader is tested in
// the library's repository and by OsuPlayTests.
namespace tests
{
    namespace
    {
        constexpr RhythmDuration NoteStep{250'000};
        constexpr std::size_t NoteCount = 40;

        class LineReader final : public IOsuChartReader
        {
          public:
            [[nodiscard]] std::variant<TimedChart, Diagnostic> Read(const std::string_view text,
                                                                    const std::filesystem::path &path,
                                                                    const PlaySessionOptions &options) const override
            {
                TimedChart chart;
                chart.sourcePath = path;
                chart.judgementLevel = JudgeLevel(50);
                chart.timing.baseBpm = 120;
                chart.timing.measureStarts = {options.globalOffset};
                chart.timing.beats = ChartBeats({static_cast<long double>(options.globalOffset.count()), 0, 120}, {});
                if (options.play.metronome)
                    chart.metronomeBeats.push_back({options.globalOffset, true});
                std::istringstream lines{std::string(text)};
                std::size_t number = 0;
                for (std::string line; std::getline(lines, line);)
                {
                    ++number;
                    std::istringstream fields(line);
                    std::int64_t time{};
                    int type{};
                    if (!(fields >> time >> type))
                        return Diagnostic{DiagnosticSeverity::Error, {path, number, 1}, "Not a note."};
                    chart.notes.push_back({.time = RhythmTime{time} + options.globalOffset, .keyType = type});
                }
                return chart;
            }
        };

        [[nodiscard]] constexpr TaikoNoteType TypeOf(const std::size_t note)
        {
            return note * 3 / 5 % 2 == 0 ? TaikoNoteType::Don : TaikoNoteType::Kat;
        }
        [[nodiscard]] std::string Notes(const std::size_t count)
        {
            std::string text;
            for (std::size_t note = 0; note < count; ++note)
                text += std::format("{} {}\n", (note * NoteStep).count(), static_cast<int>(TypeOf(note)));
            return text;
        }
        // The same notes as a YMP.
        [[nodiscard]] std::string SamePattern(const std::size_t count)
        {
            std::string text = "Version: 1\nPattern Name: Same\nBase BPM: 120\n[Difficulty]\nMode: Taiko\n"
                               "JudgeLevel: 50\n[Pattern]\n";
            constexpr std::size_t PerMeasure = 8;
            for (std::size_t note = 0; note < count; ++note)
                text += std::format("{}{}/8,{},0\n", note != 0 && note % PerMeasure == 0 ? "--\n" : "",
                                    note % PerMeasure, static_cast<int>(TypeOf(note)));
            return text;
        }

        class OsuFile final
        {
          public:
            explicit OsuFile(const std::string &text = Notes(NoteCount)) : directory_("youmu-osu-chart")
            {
                Write(text);
            }
            void Write(const std::string &text) const
            {
                WriteTextFile(Path(), text);
            }
            [[nodiscard]] std::filesystem::path Folder() const
            {
                return directory_.Path();
            }
            [[nodiscard]] std::filesystem::path Path() const
            {
                return directory_.Path() / "Song - Name (Me) [Oni].osu";
            }

          private:
            TemporaryDirectory directory_;
        };

        void RequireRefused(const ModeLoadResult &loaded, const std::size_t line, const std::string &what)
        {
            Require(!loaded.Succeeded() && !loaded.cancelled && loaded.session == nullptr,
                    what + ": there is no session.");
            Require(loaded.diagnostics.size() == 1 && loaded.diagnostics.front().location.line == line,
                    what + ": one problem says why, at its line.");
        }

        // A play with hits off the middle, its last note missed and options that reach the reader, as the record keeps
        // it.
        [[nodiscard]] PlayRecord RecordedPlay(const std::filesystem::path &file, const LineReader &reader)
        {
            PlaySessionOptions options;
            options.globalOffset = RhythmDuration{-12'000};
            options.play.metronome = true;
            auto loaded = LoadChartSession(TaikoMode{options}, file, std::nullopt, &reader);
            Require(loaded.Succeeded(), "The recorded chart loads.");
            ScriptedAttempt attempt(std::move(loaded.session));
            attempt.Run(ScriptedAttempt::Start, RhythmTime{-100'000});
            for (std::size_t note = 0; note + 1 < NoteCount; ++note)
            {
                const RhythmTime at =
                    note * NoteStep + RhythmDuration{static_cast<std::int64_t>(note % 7) * 6'000 - 30'000};
                attempt.Tap(TypeOf(note) == TaikoNoteType::Don ? 'C' : 'D', at);
                attempt.Run(at + RhythmDuration{20'000}, at + RhythmDuration{200'000});
            }
            attempt.Run(NoteCount * NoteStep, (NoteCount + 8) * NoteStep);
            return PlayRecord::From(*attempt.End(PlayEndReason::Completed, (NoteCount + 8) * NoteStep));
        }

        [[nodiscard]] bool Refuses(const std::optional<std::variant<OpenedReplay, ReplayProblem>> &opened,
                                   const ReplayProblem expected)
        {
            const auto *const problem = opened ? std::get_if<ReplayProblem>(&*opened) : nullptr;
            return problem != nullptr && *problem == expected;
        }

        void RequireFileNames()
        {
            for (const auto *const name : {"a.osu", "a.OSU", "a.b.Osu"})
                Require(IsOsuChartFile(name), std::string(name) + " is a .osu file.");
            for (const auto *const name : {"a.ymp", "a.osu.bak", "osu", ".osu", "a.osz", "a.osu/chart.ymp", ""})
                Require(!IsOsuChartFile(name), std::string(name) + " is not a .osu file.");
        }

        void RequireVersions()
        {
            const std::string hash(64, 'a');
            const auto version = OsuChartVersionOf(hash);
            Require(version && IsChartHash(*version) && version == OsuChartVersionOf(hash),
                    "A .osu file has one version.");
            Require(std::ranges::none_of(*version, [](const char ch) { return ch >= 'A' && ch <= 'F'; }),
                    "It is written in lower case.");
            Require(version != hash && version != ChartVersionOf(hash, std::nullopt) &&
                        version != ChartVersionOf(hash, hash),
                    "It is not the version of a YMP of that hash.");
            Require(version != OsuChartVersionOf(std::string(64, 'b')), "Another file has another version.");
        }

        // Stand-ins of a mode that says nothing about .osu files.
        class PatternsOnlyMode final : public IPlayGameMode
        {
          public:
            ModeInputLayout InputLayout() const override
            {
                return TaikoMode{}.InputLayout();
            }
            std::string_view Id() const noexcept override
            {
                return "PatternsOnly";
            }
            ModeLoadResult LoadSession(const std::filesystem::path &path,
                                       const std::optional<std::filesystem::path> &effects,
                                       std::stop_token stop) const override
            {
                return TaikoMode{}.LoadSession(path, effects, stop);
            }
            ModeLoadResult CreateSession(const PatternDocument &pattern, const EffectDocument &effects,
                                         std::stop_token stop) const override
            {
                return TaikoMode{}.CreateSession(pattern, effects, stop);
            }
        };
    } // namespace

    void TestOsuChartLoading()
    {
        RequireFileNames();
        RequireVersions();
        const OsuFile file;
        const LineReader reader;
        const TaikoMode mode;
        const auto loaded = LoadChartSession(mode, file.Path(), std::nullopt, &reader);
        Require(loaded.Succeeded() && loaded.session->PlayableNoteCount() == NoteCount,
                "Every note of the file plays.");
        Require(loaded.session->ChartVersion() == OsuChartVersionOf(TryChartFileHash(file.Path()).value()),
                "The session keeps the version of the bytes it was read from.");
        // What a song list knows of the file: records and offsets are looked up by this version.
        SongCatalogPattern listed;
        listed.patternPath = file.Path();
        Require(!ChartVersionOf(listed), "A listed file without a hash has no version.");
        listed.chartHash = TryChartFileHash(file.Path());
        Require(ChartVersionOf(listed) == loaded.session->ChartVersion(),
                "The song list and the session give one version.");
        listed.patternPath.replace_extension(".OSU");
        Require(ChartVersionOf(listed) == loaded.session->ChartVersion(), "The extension's case does not matter.");

        PlaySessionOptions options;
        options.globalOffset = RhythmDuration{7'001};
        options.play.metronome = true;
        const auto moved = LoadChartSession(TaikoMode{options}, file.Path(), std::nullopt, &reader);
        Require(moved.Succeeded() &&
                    moved.session->Gear().Lanes().front().Notes()[1].Timing() ==
                        RhythmTime{NoteStep} + options.globalOffset &&
                    moved.session->metronomeBeats.size() == 1,
                "The play's options reach the reader.");
        options.play.metronome = false;
        options.inputKeys["NoSuchKey"] = {'S'};
        RequireRefused(LoadChartSession(TaikoMode{options}, file.Path(), std::nullopt, &reader), 1,
                       "Keys that do not fit");

        RequireRefused(LoadChartSession(mode, file.Path(), std::nullopt, nullptr), 1, "A program without a reader");
        RequireRefused(LoadChartSession(PatternsOnlyMode{}, file.Path(), std::nullopt, &reader), 1,
                       "A mode that plays no .osu files");
        RequireRefused(LoadChartSession(mode, file.Folder() / "none.osu", std::nullopt, &reader), 1, "A missing file");
        std::stop_source stopped;
        static_cast<void>(stopped.request_stop());
        Require(LoadChartSession(mode, file.Path(), std::nullopt, &reader, stopped.get_token()).cancelled,
                "A cancelled load is no failure.");
        file.Write("0 1\n250000 2\nbroken\n");
        RequireRefused(LoadChartSession(mode, file.Path(), std::nullopt, &reader), 3, "A line that is no note");

        // A YMP is opened as before, with or without a reader.
        const auto pattern = file.Folder() / "same.ymp";
        WriteTextFile(pattern, SamePattern(NoteCount));
        const auto version = mode.LoadSession(pattern).session->ChartVersion();
        Require(version.has_value(), "The YMP has a version.");
        for (const IOsuChartReader *const osu :
             {static_cast<const IOsuChartReader *>(nullptr), static_cast<const IOsuChartReader *>(&reader)})
        {
            const auto same = LoadChartSession(mode, pattern, std::nullopt, osu);
            Require(same.Succeeded() && same.session->PlayableNoteCount() == NoteCount &&
                        same.session->ChartVersion() == version,
                    "A YMP keeps its session and version.");
        }
    }

    // The record of a .osu play opens its replay again, and each way it stops fitting is named, in the order a player
    // can meet them: the file edited, put back, gone.
    void TestOsuRecordReplay()
    {
        const OsuFile file;
        const LineReader reader;
        const auto record = RecordedPlay(file.Path(), reader);
        Require(record.replay && record.chartVersion == OsuChartVersionOf(TryChartFileHash(file.Path()).value()),
                "The play leaves a record of this version of the file.");
        Require(record.score > 0 && record.maximumCombo == NoteCount - 1, "Every note but the last is hit.");
        const auto check = [&](const IOsuChartReader *const osu)
        { return CheckRecordReplay(record, *record.replay, std::nullopt, osu); };
        Require(!check(&reader), "The replay gives the recorded result.");
        Require(check(nullptr) == ReplayProblem::ChartNotOpened, "A program without a reader cannot open the chart.");

        const auto opened = OpenRecordReplay(record, std::nullopt, {}, &reader);
        Require(opened && std::holds_alternative<OpenedReplay>(*opened), "The replay opens.");
        const auto &replay = std::get<OpenedReplay>(*opened);
        Require(replay.session->PlayableNoteCount() == NoteCount && !replay.script.steps.empty(),
                "It plays the chart.");

        file.Write(Notes(NoteCount) + "\n");
        Require(check(&reader) == ReplayProblem::ChartNotOpened, "A file that no longer reads does not open.");
        file.Write(Notes(NoteCount + 1));
        Require(check(&reader) == ReplayProblem::ChartChanged &&
                    Refuses(OpenRecordReplay(record, std::nullopt, {}, &reader), ReplayProblem::ChartChanged),
                "An edited file is another chart.");
        file.Write(Notes(NoteCount));
        Require(!check(&reader), "The same bytes again are the same chart.");
        std::filesystem::remove(file.Path());
        Require(check(&reader) == ReplayProblem::ChartChanged, "A file that is gone cannot be played.");
    }

    void TestOsuDifficulty()
    {
        const OsuFile file;
        const LineReader reader;
        const DifficultyRules rules(&reader);
        const auto hash = TryChartFileHash(file.Path()).value();
        Require(rules.Text() == DifficultyRules{}.Text(), "Reading .osu files does not measure the YMPs again.");

        const auto measured = rules.MeasureFile(file.Path(), hash, {}, {});
        const auto pattern = file.Folder() / "same.ymp";
        WriteTextFile(pattern, SamePattern(NoteCount));
        const auto same = rules.MeasureFile(pattern, TryChartFileHash(pattern).value(), {}, {});
        const auto *const values = std::get_if<DifficultyValues>(&measured);
        const auto *const expected = std::get_if<DifficultyValues>(&same);
        Require(values != nullptr && expected != nullptr, "Both files are measured.");
        Require(values->difficulty == expected->difficulty && values->table == expected->table,
                "The same notes have the same difficulty, whichever file they come from.");
        const auto graph = rules.MeasureGraph(file.Path(), hash, {}, 0, {}, {});
        Require(graph && graph->hits.size() == NoteCount && graph->hits[1].time == RhythmTime{NoteStep},
                "The graph has the file's notes.");

        const auto unknown = [](const DifficultyMeasurement &result)
        { return std::holds_alternative<DifficultyUnknown>(result); };
        Require(unknown(DifficultyRules{}.MeasureFile(file.Path(), hash, {}, {})) &&
                    !DifficultyRules{}.MeasureGraph(file.Path(), hash, {}, 0, {}, {}),
                "Rules without a reader measure no .osu file.");
        Require(unknown(rules.MeasureFile(file.Path(), "other", {}, {})),
                "A file that changed since it was listed has none.");
        std::stop_source stopped;
        static_cast<void>(stopped.request_stop());
        Require(std::holds_alternative<DifficultyStopped>(rules.MeasureFile(file.Path(), hash, {}, stopped.get_token())),
                "A stopped measurement has none either.");
        file.Write("broken\n");
        Require(unknown(rules.MeasureFile(file.Path(), TryChartFileHash(file.Path()).value(), {}, {})),
                "A file that cannot be read has none.");
        file.Write("");
        Require(unknown(rules.MeasureFile(file.Path(), TryChartFileHash(file.Path()).value(), {}, {})),
                "Nor has one without notes.");
        std::filesystem::remove(file.Path());
        Require(unknown(rules.MeasureFile(file.Path(), hash, {}, {})), "Nor one that is gone.");

        // The queue measures both kinds of file, and passes one it cannot read.
        file.Write(Notes(NoteCount));
        const auto broken = file.Folder() / "broken.osu";
        WriteTextFile(broken, "broken\n");
        const auto windows = DifficultyWindows::At(JudgeLevel(50));
        const auto chart = [&](const std::filesystem::path &path)
        { return DifficultyChart{path, {TryChartFileHash(path).value(), windows}, NoteCount}; };
        ChartDifficulties difficulties(std::nullopt, DifficultyRules{&reader});
        difficulties.SetCharts({chart(broken), chart(file.Path()), chart(pattern)});
        difficulties.Start();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{60};
        for (bool settled = false; !settled;)
        {
            settled = difficulties.Poll().settled;
            Require(std::chrono::steady_clock::now() < deadline, "The queue comes to its end.");
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        const auto *const osuTotals = difficulties.Find(chart(file.Path()).key);
        const auto *const patternTotals = difficulties.Find(chart(pattern).key);
        Require(osuTotals != nullptr && patternTotals != nullptr && *osuTotals == *patternTotals,
                "Both kinds of file have their value.");
        Require(difficulties.Find(chart(broken).key) == nullptr, "The broken file has none.");
    }

    // Opening the same file again and again keeps nothing of the last time: every session is a new one of the same
    // notes.
    void TestOsuChartLoadingRepeats()
    {
        constexpr std::size_t Repeats = 300, ManyNotes = 2'000;
        const OsuFile file(Notes(ManyNotes));
        const LineReader reader;
        std::optional<std::string> version;
        for (std::size_t turn = 0; turn < Repeats; ++turn)
        {
            const auto loaded = LoadChartSession(TaikoMode{}, file.Path(), std::nullopt, &reader);
            Require(loaded.Succeeded() && loaded.session->PlayableNoteCount() == ManyNotes,
                    "Every load has every note.");
            Require(!version || version == loaded.session->ChartVersion(), "The version stays.");
            version = loaded.session->ChartVersion();
        }
    }
} // namespace tests
