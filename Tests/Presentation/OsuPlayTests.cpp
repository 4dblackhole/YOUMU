#include "../TestFailureReporting.h"
#include "Catalog/ChartHash.h"
#include "Catalog/OsuChartFile.h"
#include "DifficultyRules.h"
#include "GameFlow/OsuChartReader.h"
#include "GameFlow/OsuListReader.h"
#include "GameFlow/PlaySessionLoader.h"
#include "Mode/ChartLoading.h"
#include "Mode/Replay/AutoPlay.h"
#include "Records/RecordReplayCheck.h"
#include "ScopedTestFolder.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "Taiko/TaikoMode.h"
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

// A .osu file played without a YMP, through the game's own loader and reader: play, auto play, the record's replay and
// the difficulty. No window and no sound. What a .osu line becomes is tested in the OsuTaikoConverter repository;
// --folder runs the same steps on every taiko chart of a folder against a second, simple reading of its lines.
namespace
{
    namespace fs = std::filesystem;
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;
    // A .osu chart plays this much later than it says.
    constexpr RhythmDuration PlaybackCorrection{25'000};

    void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    void Write(const fs::path &file, const std::string_view text)
    {
        std::ofstream(file, std::ios::binary) << text;
    }

    // 120 BPM, speeds and a break in the lines; every kind of object.
    constexpr std::string_view Header =
        "osu file format v14\n\n[General]\nAudioFilename: a.mp3\nMode: 1\n\n[Metadata]\nTitle:Direct\nArtist:Test\n"
        "Creator:Test\nVersion:Oni\n\n[Difficulty]\nHPDrainRate:5\nCircleSize:5\nOverallDifficulty:6\nApproachRate:5\n"
        "SliderMultiplier:1.4\nSliderTickRate:1\n\n[TimingPoints]\n100,500,4,1,0,100,1,0\n2100,-50,4,1,0,100,0,1\n\n"
        "[HitObjects]\n";
    constexpr std::string_view Objects = "256,192,100,1,0,0:0:0:0:\n"         // Don
                                         "256,192,333,1,8,0:0:0:0:\n"         // Kat, off the grid
                                         "256,192,611,1,4,0:0:0:0:\n"         // Big Don
                                         "256,192,850,1,12,0:0:0:0:\n"        // Big Kat
                                         "256,192,1100,2,0,L|396:192,1,140\n" // Roll
                                         "256,192,2100,12,0,3100,0:0:0:0:\n"  // Spinner
                                         "256,192,3601,1,0,0:0:0:0:\n";

    [[nodiscard]] GameplayLaunchRequest RequestFor(const fs::path &chart)
    {
        GameplayLaunchRequest request;
        request.patternPath = chart;
        request.mode = std::string(OsuChartMode);
        return request;
    }
    [[nodiscard]] PlaySessionLoader::Result Load(PlaySessionLoader &loader, const GameplayLaunchRequest &request)
    {
        loader.Start(request);
        for (;;)
        {
            if (auto loaded = loader.Poll())
                return std::move(*loaded);
            std::this_thread::sleep_for(std::chrono::microseconds{100});
        }
    }
    [[nodiscard]] std::unique_ptr<PlaySession> TakeSession(PlaySessionLoader::Result loaded)
    {
        if (const auto *const problem = std::get_if<std::string>(&loaded))
            throw std::runtime_error("The chart does not open: " + *problem);
        return std::get<std::unique_ptr<PlaySession>>(std::get<PreparedPlay>(std::move(loaded)));
    }
    [[nodiscard]] ReplayLaunch TakeAutoPlay(PlaySessionLoader::Result loaded)
    {
        if (const auto *const problem = std::get_if<std::string>(&loaded))
            throw std::runtime_error("The auto play does not open: " + *problem);
        return std::get<ReplayLaunch>(std::get<PreparedPlay>(std::move(loaded)));
    }

    void CheckPlayAndReplay()
    {
        const ScopedTestFolder folder(fs::temp_directory_path(), L"YOUMU-osu-play");
        const auto chart = folder.Path() / L"Test - Direct (Test) [\uC624\uB2C8].osu";
        const auto text = std::string(Header) + std::string(Objects);
        Write(chart, text);
        ChartLoadWorkers workers;
        PlaySessionLoader loader(workers);
        const auto session = TakeSession(Load(loader, RequestFor(chart)));
        const auto &notes = session->Gear().Lanes().front().Notes();
        const std::vector<std::int64_t> times{100, 333, 611, 850, 1100, 2100, 3601};
        Check(notes.size() == times.size(), "Every object is a note.");
        for (std::size_t note = 0; note < notes.size(); ++note)
            Check(notes[note].Timing() == std::chrono::milliseconds{times[note]} + PlaybackCorrection,
                  "Every note keeps the file's own time.");
        const auto hash = TryChartFileHash(chart).value();
        Check(session->ChartVersion() == OsuChartVersionOf(hash), "The session has the file's version.");

        // The play's options reach the file's reading: offsets move the notes, NSV leaves its speeds out.
        auto request = RequestFor(chart);
        request.globalOffsetMs = -7;
        request.localOffsetMs = 3;
        request.playOptions.ignoreScrollEffects = true;
        request.playOptions.metronome = true;
        const auto optioned = TakeSession(Load(loader, request));
        Check(optioned->Gear().Lanes().front().Notes()[0].Timing() == notes[0].Timing() + std::chrono::milliseconds{-4},
              "The offsets move every note.");
        Check(!optioned->metronomeBeats.empty() && session->metronomeBeats.empty(),
              "The metronome has beats when it is on.");

        request.playOptions.autoPlay = true;
        const auto played = TakeAutoPlay(Load(loader, request));
        Check(IsPerfectPlay(played.result->Summary()), "The auto play hits everything.");
        Check(played.result->Summary().chartVersion == OsuChartVersionOf(hash), "Its result has the file's version.");
        const auto record = PlayRecord::From(*played.result);
        const OsuChartReader reader;
        const auto opens = [&]
        {
            const auto opened = OpenRecordReplay(record, std::nullopt, {}, &reader);
            return opened && std::holds_alternative<OpenedReplay>(*opened);
        };
        Check(record.replay && opens(), "The kept replay plays the same again.");
        Write(chart, text + "256,192,4000,1,0,0:0:0:0:\n");
        Check(CheckRecordReplay(record, *record.replay, std::nullopt, &reader) == ReplayProblem::ChartChanged,
              "An edited file is another chart.");
        Write(chart, text);
        Check(opens(), "The same bytes are the same chart again.");

        const DifficultyRules rules(&reader);
        const auto measured = rules.MeasureFile(chart, hash, {}, {});
        Check(std::holds_alternative<DifficultyValues>(measured), "The chart has a difficulty.");

        for (const auto &[broken, why] : std::vector<std::pair<std::string, std::string>>{
                 {"", "an empty file"},
                 {"osu file format v14\n[General]\nMode: 0\n", "another mode"},
                 {std::string(Header), "a chart without notes"},
                 {std::string(Header) + "1,2\n", "a broken line"}})
        {
            Write(chart, broken);
            const auto refused = Load(loader, RequestFor(chart));
            const auto *const problem = std::get_if<std::string>(&refused);
            Check(problem != nullptr && !problem->empty(), "Loading says why it refuses " + why + ".");
        }
        fs::remove(chart);
        Check(std::holds_alternative<std::string>(Load(loader, RequestFor(chart))),
              "A file that is gone does not open.");
    }

    // What the song list shows of a file is what a play of it has.
    void CheckListedChart()
    {
        const fs::path path = "Test/chart.osu";
        const OsuListReader reader;
        const auto text = std::string(Header) + std::string(Objects);
        const auto read = reader.Read(text, path);
        const auto *const listed = read.chart ? std::get_if<OsuListedChart>(&*read.chart) : nullptr;
        if (listed == nullptr)
            throw std::runtime_error("A taiko chart is listed.");
        Check(listed->music.names == std::vector<std::string>{"Direct"} && listed->music.audioFile == "a.mp3",
              "It has the song's names.");
        Check(listed->chart.pattern.name == "Oni" && listed->chart.pattern.mode == OsuChartMode, "It has the chart's.");
        const TaikoMode mode;
        const ScopedTestFolder folder(fs::temp_directory_path(), L"YOUMU-osu-list");
        Write(folder.Path() / "chart.osu", text);
        const OsuChartReader charts;
        const auto played = LoadChartSession(mode, folder.Path() / "chart.osu", std::nullopt, &charts);
        Check(played.Succeeded() && listed->chart.noteCount == played.session->PlayableNoteCount(),
              "It counts the notes a play has.");
        // From the first note at 100 ms to the last at 3601 ms; the end counts from the start of the song.
        const auto isAbout = [](const std::optional<double> value, const double expected)
        { return value && std::abs(*value - expected) < 1e-9; };
        Check(isAbout(listed->chart.chartLengthSeconds, 3.501) && isAbout(listed->chart.chartEndSeconds, 3.626),
              "Its length is from the first note to the last.");
        Check(listed->chart.bpmRange == std::pair{120.0, 120.0}, "It has the file's tempo.");
        // A long note at the end counts to its own end.
        const auto spinner = reader.Read(std::string(Header) + "256,192,100,1,0\n256,192,2100,12,0,3100\n", path);
        const auto *const ends = spinner.chart ? std::get_if<OsuListedChart>(&*spinner.chart) : nullptr;
        Check(ends != nullptr && isAbout(ends->chart.chartEndSeconds, 3.125), "A long note counts to its end.");

        for (const auto *const other :
             {"osu file format v14\n[General]\nMode: 0\n", "osu file format v14\n[General]\nMode: 3\n", ""})
            Check(!reader.Read(other, path).chart, "Another mode's file is passed over, not refused.");
        const auto broken = reader.Read(std::string(Header) + "1,2\n", path);
        Check(broken.chart && std::holds_alternative<Diagnostic>(*broken.chart),
              "A taiko chart that cannot be played is refused.");
        Check(broken.names.title == "Direct" && broken.names.version == "Oni" && broken.names.audio == "a.mp3",
              "Its names are read all the same.");
    }

    // The rules for packs and blank charts are the converter's: a pack's charts get the names a conversion with a
    // guessed name list gives them.
    void CheckListedPack()
    {
        const OsuListReader reader;
        const auto chart = [&reader](const std::string &artist, const std::string &title, const std::string &version,
                                     const std::string &audio, const std::string &objects)
        {
            std::string text =
                "osu file format v14\n[General]\nAudioFilename: " + audio + "\nMode: 1\n[Metadata]\nTitle:" + title +
                "\nArtist:" + artist + "\nCreator:Test\nVersion:" + version +
                "\n[Difficulty]\nHPDrainRate:5\nCircleSize:5\nOverallDifficulty:5\nApproachRate:5\n"
                "SliderMultiplier:1.4\nSliderTickRate:1\n[TimingPoints]\n100,500,4,1,0,100,1,0\n[HitObjects]\n" +
                objects;
            return reader.Read(text, "Test/pack.osu");
        };
        const std::string notes = "256,192,100,1,0\n256,192,600,1,0\n256,192,1100,1,0\n";
        const auto various = [&](const std::string &version, const std::string &audio, const std::string &objects)
        { return chart("Various Artists", "Pack 1", version, audio, objects); };
        std::vector files{various("Singer // Song", "a.mp3", notes), various("Rain", "b.mp3", notes),
                          various("Nobody knows", "c.mp3", notes), various("asdf", "d.mp3", "256,192,600100,1,0\n"),
                          chart("Weather", "Rain", "Oni", "rain.mp3", notes)};
        std::vector<const OsuFileNames *> library;
        for (const auto &file : files)
            library.push_back(&file.names);
        const auto pack = std::span(library).first(4), song = std::span(library).last(1);
        Check(reader.KindOf(pack).pack && reader.KindOf(pack).severalAudios, "Songs of various artists are a pack.");
        Check(!reader.KindOf(song).pack && !reader.KindOf(song).severalAudios, "One song is not.");
        std::vector<OsuPackChart> charts;
        for (std::size_t file = 0; file < pack.size(); ++file)
            charts.push_back({files[file].names, std::get<OsuListedChart>(files[file].chart.value())});
        Check(!charts[0].chart.blank && charts[3].chart.blank, "One note after ten minutes is a blank chart.");
        reader.NamePackCharts(library, charts);
        const auto shown = [&charts](const std::size_t index)
        {
            const auto &[music, listed, blank] = charts[index].chart;
            return music.artists.front() + " / " + music.names.front() + " / " + listed.pattern.name;
        };
        Check(shown(0) == "Singer / Song / Pack 1", "The difficulty name tells artist and title.");
        Check(shown(1) == "Weather / Rain / Pack 1", "Another song tells the artist of a title.");
        Check(shown(2) == "Various Artists / Pack 1 / Nobody knows", "What nothing tells stays as it is.");
    }

    // A file may write its objects in any order; osu! plays them by time, and of two at one time the first written one.
    // The play, its result and its difficulty are those of the same objects in time order.
    void CheckUnorderedObjects()
    {
        const ScopedTestFolder folder(fs::temp_directory_path(), L"YOUMU-osu-order");
        const auto chart = folder.Path() / "order.osu";
        const std::vector<std::string> ordered{
            "256,192,100,1,0",        "256,192,333,1,8",  "256,192,611,1,4",
            "256,192,611,1,8",        "256,192,850,1,12", "256,192,1100,2,0,L|396:192,1,140",
            "256,192,1300,1,8", // Under the roll.
            "256,192,2100,12,0,3100", "256,192,3601,1,0", "256,192,3701,1,8"};
        struct Opened
        {
            std::vector<std::string> notes;
            std::string detail;
            DifficultyValues difficulty;
        };
        const OsuChartReader reader;
        const DifficultyRules rules(&reader);
        const auto open = [&](const std::vector<std::size_t> &order)
        {
            std::string text(Header);
            for (const auto object : order)
                text += ordered[object] + '\n';
            Write(chart, text);
            const TaikoMode mode;
            const auto loaded = LoadChartSession(mode, chart, std::nullopt, &reader);
            Check(loaded.Succeeded(), "Objects in any order open.");
            Opened opened;
            for (const auto &note : loaded.session->Gear().Lanes().front().Notes())
            {
                const auto *const look = loaded.session->FindNotePresentation(note.Id());
                if (look == nullptr)
                    throw std::runtime_error("Every note has its look.");
                opened.notes.push_back(std::format("{} {} {} {}", note.Id(), note.Timing().count(),
                                                   static_cast<int>(look->visualKind), look->tickTimes.size()));
            }
            auto playing = LoadChartSession(mode, chart, std::nullopt, &reader);
            const auto launch = OpenAutoPlay(mode, *loaded.session, std::move(playing.session));
            Check(launch && IsPerfectPlay(launch->result->Summary()), "The auto play hits everything in any order.");
            opened.detail = PlayRecord::From(*launch->result).detail;
            const auto measured = rules.MeasureFile(chart, TryChartFileHash(chart).value(), {}, {});
            Check(std::holds_alternative<DifficultyValues>(measured), "The chart has a difficulty in any order.");
            opened.difficulty = std::get<DifficultyValues>(measured);
            return opened;
        };
        std::vector<std::size_t> order(ordered.size());
        std::iota(order.begin(), order.end(), std::size_t{});
        const auto expected = open(order);
        Check(expected.notes.size() == ordered.size() - 2, "One of two at one time and one under a roll are no notes.");
        constexpr unsigned Shuffles = 20;
        std::mt19937 random(1);
        for (unsigned shuffle = 0; shuffle < Shuffles; ++shuffle)
        {
            std::ranges::shuffle(order, random);
            // The two at 611 ms keep their order: it says which of them is the note.
            const auto first = std::ranges::find(order, 2U), second = std::ranges::find(order, 3U);
            if (second < first)
                std::iter_swap(first, second);
            const auto opened = open(order);
            Check(opened.notes == expected.notes, "The notes are numbered and timed as in time order.");
            Check(opened.detail == expected.detail, "The result and its timing graph are the same.");
            Check(opened.difficulty.difficulty == expected.difficulty.difficulty &&
                      opened.difficulty.table == expected.difficulty.table,
                  "The difficulty is the same.");
        }
    }

    // Loads started, dropped and started again, as a player walking through a list does it: nothing is left over.
    void CheckRepeatedLoads()
    {
        constexpr int Rounds = 400;
        constexpr int ManyNotes = 5'000;
        const ScopedTestFolder folder(fs::temp_directory_path(), L"YOUMU-osu-loads");
        const auto chart = folder.Path() / "many.osu";
        std::string text(Header);
        for (int note = 0; note < ManyNotes; ++note)
            text += std::format("256,192,{},1,{},0:0:0:0:\n", 100 + note * 77, note % 3 == 0 ? 8 : 0);
        Write(chart, text);
        ChartLoadWorkers workers;
        PlaySessionLoader loader(workers);
        for (int round = 0; round < Rounds; ++round)
        {
            loader.Start(RequestFor(chart));
            if (round % 4 != 0)
            {
                loader.Cancel();
                continue;
            }
            std::optional<PlaySessionLoader::Result> loaded;
            while (!(loaded = loader.Poll()))
                std::this_thread::yield();
            Check(TakeSession(std::move(*loaded))->PlayableNoteCount() == static_cast<std::size_t>(ManyNotes),
                  "Every finished load has every note.");
        }
    }

    // --- A folder of real charts ---

    // The hit objects' times and types, and the mode: a simple reading that shares no code with the real one.
    struct SimpleChart
    {
        bool taiko{};
        std::multiset<std::int64_t> times; // Microseconds.
    };
    [[nodiscard]] SimpleChart ReadSimply(const std::string &text)
    {
        SimpleChart chart;
        std::istringstream lines(text);
        std::string section;
        for (std::string line; std::getline(lines, line);)
        {
            if (line.ends_with('\r'))
                line.pop_back();
            if (line.starts_with('['))
                section = line;
            else if (section == "[General]" && line.starts_with("Mode:"))
                chart.taiko = std::atoi(line.c_str() + 5) == 1;
            else if (section == "[HitObjects]" && !line.empty() && !line.starts_with("//"))
            {
                const auto first = line.find(','), second = line.find(',', first + 1);
                if (second != std::string::npos)
                    chart.times.insert(std::llround(std::strtod(line.c_str() + second + 1, nullptr) * 1000));
            }
        }
        return chart;
    }

    struct FolderTotals
    {
        std::size_t charts{}, sessions{}, notes{}, wrongTimes{}, imperfect{}, brokenReplays{}, measured{}, unmeasured{};
        std::size_t unexplained{}; // Refused without a reason, or measured all the same.
        std::map<std::string, std::size_t> refusals;
        double openTotal{}, openLongest{}, measureTotal{}, measureLongest{};
        std::string slowestOpen, slowestMeasure;
    };

    // One chart through every step; only the totals are shared between the threads.
    void RunChart(const fs::path &path, const std::string &text, const DifficultyRules *const rules, std::mutex &mutex,
                  FolderTotals &totals)
    {
        const auto simple = ReadSimply(text);
        if (!simple.taiko)
            return;
        const OsuChartReader reader;
        const TaikoMode mode;
        const auto began = Clock::now();
        const auto loaded = LoadChartSession(mode, path, std::nullopt, &reader);
        const double opened = Milliseconds(Clock::now() - began).count();
        const std::string name = utf8::PathToUtf8Lossy(path);
        if (!loaded.Succeeded())
        {
            const bool explained = !loaded.cancelled && !loaded.Problem().empty();
            const auto hash = ChartBytesHash(text);
            const auto measured = DifficultyRules(&reader).MeasureFile(path, hash.value_or(""), {}, {});
            const std::scoped_lock lock(mutex);
            ++totals.charts;
            ++totals.refusals[loaded.Problem()];
            totals.unexplained += !explained || !std::holds_alternative<DifficultyUnknown>(measured);
            return;
        }
        std::size_t wrong = 0;
        const auto &notes = loaded.session->Gear().Lanes().front().Notes();
        for (const auto &note : notes)
            wrong += !simple.times.contains((note.Timing() - PlaybackCorrection).count());
        const auto count = notes.size();

        auto playing = LoadChartSession(mode, path, std::nullopt, &reader);
        const auto launch = OpenAutoPlay(mode, *loaded.session, std::move(playing.session));
        const bool perfect = launch && IsPerfectPlay(launch->result->Summary());
        bool replays = false;
        if (launch)
        {
            const auto record = PlayRecord::From(*launch->result);
            replays = record.replay && !CheckRecordReplay(record, *record.replay, std::nullopt, &reader);
        }
        double measuring = 0;
        bool hasDifficulty = true;
        if (rules != nullptr)
        {
            const auto start = Clock::now();
            const auto hash = ChartBytesHash(text);
            hasDifficulty = hash && std::holds_alternative<DifficultyValues>(rules->MeasureFile(path, *hash, {}, {}));
            measuring = Milliseconds(Clock::now() - start).count();
        }
        const std::scoped_lock lock(mutex);
        ++totals.charts;
        ++totals.sessions;
        totals.notes += count;
        totals.wrongTimes += wrong;
        totals.imperfect += !perfect;
        totals.brokenReplays += !replays;
        totals.measured += rules != nullptr;
        totals.unmeasured += !hasDifficulty;
        for (const auto &[bad, what] :
             {std::pair{wrong != 0, "wrong times"}, std::pair{!perfect, "auto play not perfect"},
              std::pair{!replays, "replay differs"}, std::pair{!hasDifficulty, "no difficulty"}})
            if (bad)
                std::cout << what << ": " << name << '\n';
        totals.openTotal += opened;
        totals.measureTotal += measuring;
        if (opened > totals.openLongest)
        {
            totals.openLongest = opened;
            totals.slowestOpen = std::format("{} notes, {}", count, name);
        }
        if (measuring > totals.measureLongest)
        {
            totals.measureLongest = measuring;
            totals.slowestMeasure = std::format("{} notes, {}", count, name);
        }
    }

    // measureEvery: measures the difficulty of every file whose place in the list is a multiple of it; 0 measures none.
    void RunFolder(const fs::path &folder, const std::size_t measureEvery)
    {
        // Long paths: osu! song folders pass 260 characters.
        const fs::path root = LR"(\\?\)" + fs::absolute(folder).make_preferred().wstring();
        std::vector<fs::path> files;
        for (const auto &entry : fs::recursive_directory_iterator(root))
            if (entry.is_regular_file() && IsOsuChartFile(entry.path()))
                files.push_back(entry.path());
        const OsuChartReader reader;
        const DifficultyRules rules(&reader);
        FolderTotals totals;
        std::mutex mutex;
        std::atomic<std::size_t> next{};
        const auto began = Clock::now();
        {
            // As many threads as the process may use (the caller limits it).
            DWORD_PTR allowed{}, system{};
            Check(GetProcessAffinityMask(GetCurrentProcess(), &allowed, &system) != FALSE,
                  "The processors are counted.");
            std::vector<std::jthread> threads;
            for (; allowed != 0; allowed &= allowed - 1)
                threads.emplace_back(
                    [&]
                    {
                        for (std::size_t file = next++; file < files.size(); file = next++)
                        {
                            std::ifstream stream(files[file], std::ios::binary);
                            const std::string text{std::istreambuf_iterator<char>(stream), {}};
                            const bool measures = measureEvery != 0 && file % measureEvery == 0;
                            RunChart(files[file], text, measures ? &rules : nullptr, mutex, totals);
                        }
                    });
        }
        std::cout << std::format("{} .osu files, {} of taiko: {} played, {} refused\n", files.size(), totals.charts,
                                 totals.sessions, totals.charts - totals.sessions);
        for (const auto &[why, count] : totals.refusals)
            std::cout << std::format("  refused {}: {}\n", count, why);
        std::cout << std::format("{} notes, {} not at the file's time\n", totals.notes, totals.wrongTimes)
                  << std::format("auto play not perfect {}, replay differs {}, no difficulty {}\n", totals.imperfect,
                                 totals.brokenReplays, totals.unmeasured)
                  << std::format("open: {:.1f} s in all, longest {:.1f} ms ({})\n", totals.openTotal / 1000,
                                 totals.openLongest, totals.slowestOpen);
        if (measureEvery != 0)
            std::cout << std::format("difficulty of {} charts: {:.1f} s in all, longest {:.1f} ms ({})\n",
                                     totals.measured, totals.measureTotal / 1000, totals.measureLongest,
                                     totals.slowestMeasure);
        std::cout << std::format("run {:.1f} s\n", Milliseconds(Clock::now() - began).count() / 1000);
        Check(totals.wrongTimes + totals.imperfect + totals.brokenReplays + totals.unmeasured + totals.unexplained == 0,
              "Some charts do not play as their file says.");
    }
} // namespace

int wmain(const int argumentCount, wchar_t *arguments[])
{
    ReportTestFailuresWithoutWindows();
    try
    {
        std::optional<fs::path> folder;
        std::size_t measureEvery = 0;
        for (int i = 1; i < argumentCount; ++i)
        {
            const std::wstring_view argument = arguments[i];
            if (argument == L"--folder" && i + 1 < argumentCount)
                folder = arguments[++i];
            else if (argument == L"--difficulty" && i + 1 < argumentCount)
                measureEvery = std::wcstoul(arguments[++i], nullptr, 10);
            else
                throw std::runtime_error(
                    "Usage: OsuPlayTests [--folder <folder of .osu files> [--difficulty <every Nth>]]");
        }
        CheckPlayAndReplay();
        CheckListedChart();
        CheckListedPack();
        CheckUnorderedObjects();
        CheckRepeatedLoads();
        if (folder)
            RunFolder(*folder, measureEvery);
        std::cout << "Osu play tests passed.\n";
        return EXIT_SUCCESS;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Osu play tests failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
