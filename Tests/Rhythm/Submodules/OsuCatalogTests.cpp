#include "../../ChartFixtures.h"
#include "Catalog/OsuCatalog.h"
#include "TestCases.h"
#include "TestSupport.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <map>
#include <memory>
#include <span>
#include <sstream>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

// The list of the .osu charts of a Songs folder, with a reader of its own small text in place of the converter's
// (OsuListReaderTests check that one): what is one song, what is read again, what a stop leaves behind, and that the
// folder stays as it was.
namespace tests
{
    namespace
    {
        // "<mode>|<title>|<audio>|<chart name>|<background>|<notes>"; the mode "refused" is a taiko chart nobody can
        // play, and "blank" a blank one. A folder with the title "Pack" is a pack: its charts are called by their
        // chart names, with a "!" where another file has that title.
        class LineReader final : public IOsuListReader
        {
          public:
            // Counts the files it was given, and may stop the scan at one of them.
            struct Watch
            {
                std::atomic<std::size_t> reads{};
                std::size_t stopAt{};
                std::stop_source stop;
            };
            explicit LineReader(Watch &watch) : watch_(watch)
            {
            }
            [[nodiscard]] OsuFileReading Read(const std::string_view text,
                                              const std::filesystem::path &path) const override
            {
                if (++watch_.reads == watch_.stopAt)
                    watch_.stop.request_stop();
                std::istringstream line{std::string(text)};
                std::vector<std::string> fields;
                for (std::string field; std::getline(line, field, '|');)
                    fields.push_back(field);
                fields.resize(std::max<std::size_t>(fields.size(), 6));
                OsuFileReading reading{
                    .names = {.title = fields.at(1), .version = fields.at(3), .audio = fields.at(2)}};
                if (fields.at(0) == "refused")
                    reading.chart = Diagnostic{DiagnosticSeverity::Error, {path, 7, 1}, "No."};
                if (fields.at(0) != "taiko" && fields.at(0) != "blank")
                    return reading;
                OsuListedChart listed{.blank = fields.at(0) == "blank"};
                listed.music.names = {fields.at(1)};
                listed.music.audioFile = utf8::PathFromUtf8Lossy(fields.at(2));
                listed.chart.pattern.name = fields.at(3);
                listed.chart.pattern.mode = "Taiko";
                listed.chart.pattern.backgroundFile = utf8::PathFromUtf8Lossy(fields.at(4));
                listed.chart.noteCount = std::stoull(fields.at(5));
                listed.chart.bpmRange = std::pair{120.0, 180.0};
                if (listed.chart.noteCount != 0)
                    listed.chart.chartLengthSeconds = 90.5;
                reading.chart = std::move(listed);
                return reading;
            }
            [[nodiscard]] OsuFolderKind KindOf(const std::span<const OsuFileNames *const> files) const override
            {
                OsuFolderKind kind;
                for (const auto *const file : files)
                {
                    kind.severalAudios |= file->audio != files.front()->audio;
                    kind.pack |= file->title == "Pack";
                }
                return kind;
            }
            void NamePackCharts(const std::span<const OsuFileNames *const> library,
                                const std::span<const OsuPackChart> charts) const override
            {
                for (const auto &[names, chart] : charts)
                {
                    const bool known = std::ranges::any_of(library, [&names](const auto *const file)
                                                           { return file->title == names.version; });
                    chart.music.names = {names.version + (known ? "!" : "")};
                    chart.chart.pattern.name = "Pack";
                }
            }

          private:
            Watch &watch_;
        };

        [[nodiscard]] OsuCatalog Catalog(LineReader::Watch &watch, std::optional<std::filesystem::path> cache = {},
                                         const std::size_t threads = 1)
        {
            return {std::move(cache), std::make_unique<LineReader>(watch), threads};
        }

        [[nodiscard]] std::string TextOf(const SongCatalogEntry &song)
        {
            const auto number = [](const auto &value) { return value ? std::to_string(*value) : std::string("-"); };
            std::string text = song.music.names.front() + (song.audioPath.empty() ? " (silent)" : "");
            for (const auto &chart : song.patterns)
                text += '|' + chart.pattern.name + ' ' + number(chart.noteCount) + ' ' +
                        number(chart.chartLengthSeconds) + ' ' +
                        (chart.backgroundPath ? utf8::PathToUtf8Lossy(chart.backgroundPath->filename()) : "-") + ' ' +
                        chart.chartHash.value_or("-");
            return text;
        }

        [[nodiscard]] std::vector<std::string> TextsOf(const SongCatalogLoadResult &result)
        {
            std::vector<std::string> texts;
            for (const auto &song : result.songs)
                texts.push_back(TextOf(song));
            return texts;
        }

        [[nodiscard]] std::vector<std::string> TitlesOf(const SongCatalogLoadResult &result)
        {
            std::vector<std::string> titles;
            for (const auto &song : result.songs)
                titles.push_back(song.music.names.front() + ' ' + std::to_string(song.patterns.size()));
            return titles;
        }

        using FolderState = std::map<std::filesystem::path, std::pair<std::filesystem::file_time_type, std::uintmax_t>>;
        // Every file and folder below `root` with its write time, and a file's size.
        [[nodiscard]] FolderState StateOf(const std::filesystem::path &root)
        {
            FolderState state{{root, {std::filesystem::last_write_time(root), 0}}};
            for (const auto &entry : std::filesystem::recursive_directory_iterator(root))
                state[entry.path()] = {std::filesystem::last_write_time(entry.path()),
                                       entry.is_regular_file() ? std::filesystem::file_size(entry.path()) : 0};
            return state;
        }

        // Folders of `charts` charts each, one song in each.
        void WriteSongs(const std::filesystem::path &root, const std::size_t folders, const std::size_t charts)
        {
            for (std::size_t folder = 0; folder < folders; ++folder)
                for (std::size_t chart = 0; chart < charts; ++chart)
                    WriteTextFile(root / std::to_string(folder) / (std::to_string(chart) + ".osu"),
                                  "taiko|Song " + std::to_string(folder) + "|a.mp3|Chart " + std::to_string(chart) +
                                      "||10");
        }
    } // namespace

    void TestOsuCatalogSongs()
    {
        TemporaryDirectory fixture("YOUMUOsuCatalog");
        const auto root = fixture.Path() / L"Songs-\uD55C\uAE00";
        const auto pack = root / "1 Pack", single = root / "2 Single";
        // One folder of two audio files is two songs. osu! takes a file name in any case.
        WriteTextFile(pack / "b.osu", "taiko|Beta|two.mp3|Oni|two.png|20");
        WriteTextFile(pack / "a.osu", "taiko|Alpha|one.mp3|Oni|bg/one.png|10");
        WriteTextFile(pack / "c.OSU", "taiko|Alpha|ONE.mp3|Muzukashii||5");
        WriteTextFile(pack / "one.mp3", "audio");
        WriteTextFile(pack / "two.mp3", "audio");
        // Another mode, a refused chart, charts without an audio file, and one whose file is not there.
        WriteTextFile(single / "mania.osu", "mania");
        WriteTextFile(single / "bad.osu", "refused");
        WriteTextFile(single / "gone.osu", "taiko|Gone|gone.mp3|Oni||1");
        WriteTextFile(single / "none.osu", "taiko|None||Oni||0");
        // Charts directly in the Songs folder count, and so do the ones beside a song of the game's own; deeper ones do
        // not.
        WriteTextFile(root / "loose.osu", "taiko|Loose|a.mp3|Oni|bg.png|1");
        WriteTextFile(root / "a.mp3", "audio");
        WriteTextFile(root / "3 Deep/inside/deep.osu", "taiko|Deep|a.mp3|Oni||1");
        WriteTextFile(root / "4 Own/Music/own.ymm", "Version: 1\nMusic Name 1: Own\n");
        WriteTextFile(root / "4 Own/Music/inside.osu", "taiko|Inside|a.mp3|Oni||1");
        WriteTextFile(root / "4 Own/beside.osu", "taiko|Beside|b.mp3|Oni||1");
        const auto before = StateOf(root);

        LineReader::Watch watch;
        auto catalog = Catalog(watch);
        std::vector<SongCatalogEntry> published;
        const auto result =
            catalog.Load(root, {}, [&published](SongCatalogEntry song) { published.push_back(std::move(song)); });
        Require(TitlesOf(result) ==
                    std::vector<std::string>{"Alpha 2", "Beside 1", "Beta 1", "Gone 1", "Loose 1", "None 1"},
                "The charts of one folder with one audio file are a song.");
        Require(result.discoveredOsuFiles == 9 && result.discoveredMusicFiles == 6 &&
                    result.discoveredPatternFiles == 0,
                "Files are counted as they are found.");
        Require(result.diagnostics.size() == 1 && result.diagnostics.front().location.file == single / "bad.osu" &&
                    result.diagnostics.front().location.line == 7,
                "A chart that cannot be played is left out and named.");
        const auto &alpha = result.songs.front();
        Require(alpha.osu && alpha.songsRoot == root && alpha.folder == pack, "The song says whose it is and where.");
        Require(alpha.patterns.front().pattern.name == "Muzukashii" &&
                    alpha.patterns.front().patternPath == pack / "c.OSU" &&
                    alpha.patterns.front().pattern.sourcePath == pack / "c.OSU",
                "Its charts come by name.");
        Require(std::filesystem::equivalent(alpha.audioPath, pack / "one.mp3"), "The audio file is found in any case.");
        Require(alpha.patterns.back().backgroundPath == pack / "bg/one.png" && !alpha.patterns.front().backgroundPath,
                "The background belongs in the song's folder.");
        Require(alpha.patterns.front().chartHash && ChartVersionOf(alpha.patterns.front()),
                "A chart has the hash its records and collections go by.");
        const auto &gone = result.songs[3], &loose = result.songs[4], &none = result.songs[5];
        Require(gone.audioPath.empty() && none.audioPath.empty(), "Without its audio file a song is silent.");
        Require(gone.metadataPath != none.metadataPath && none.metadataPath == single,
                "Songs of one folder stay apart.");
        Require(loose.folder == root && loose.audioPath == root / "a.mp3" &&
                    loose.patterns.front().backgroundPath == root / "bg.png",
                "A song directly in the Songs folder has its files there.");
        std::vector<std::string> pieces;
        for (const auto &song : published)
            pieces.push_back(TextOf(song));
        std::ranges::sort(pieces);
        auto whole = TextsOf(result);
        std::ranges::sort(whole);
        Require(pieces == whole, "Each song is published once, with every chart.");
        Require(StateOf(root) == before, "The folder is only read.");

        const auto missing = Catalog(watch).Load(root / "nowhere");
        Require(missing.missingRoots.size() == 1 && missing.songs.empty(), "A folder that is not there is named.");
        // One beatmap's folder chosen as a Songs folder lists that beatmap.
        Require(TitlesOf(Catalog(watch).Load(pack)) == std::vector<std::string>{"Alpha 2", "Beta 1"},
                "A Songs folder may be a beatmap's own.");
        const auto bare = fixture.Path() / "Nothing";
        std::filesystem::create_directories(bare / "sb");
        const auto empty = Catalog(watch).Load(bare);
        Require(empty.songs.empty() && empty.diagnostics.empty() && empty.missingRoots.empty(),
                "A folder without .osu files has none.");

        // The reader of the game's own songs lists its own and has nothing to say of the others' folders.
        const auto own = SongCatalog().Load(root);
        Require(TitlesOf(own) == std::vector<std::string>{"Own 0"} && own.diagnostics.empty(),
                "Folders of .osu charts are not taken for broken song folders.");
        Require(SongCatalog().Load(pack).diagnostics.empty(), "Nor is what lies in a beatmap's folder.");
        WriteTextFile(fixture.Path() / "Wrong/Song/song.ymm", "Version: 1\nMusic Name 1: Wrong\n");
        Require(SongCatalog().Load(fixture.Path() / "Wrong").diagnostics.size() == 1,
                "Without .osu charts a folder that is laid out wrong is still named.");
    }

    // The index: what is as it was is not read again, by this catalog and by the next run's.
    void TestOsuCatalogIndex()
    {
        TemporaryDirectory fixture("YOUMUOsuCatalogIndex");
        const auto root = fixture.Path() / "Songs", index = fixture.Path() / "Cache/index.bin";
        WriteSongs(root, 3, 2);
        WriteTextFile(root / "1/0.osu", "taiko|Song 1|a.mp3|Chart 0|bg.png|0");
        WriteTextFile(root / "1/bad.osu", "refused");
        WriteTextFile(root / "1/mania.osu", "mania");
        LineReader::Watch watch;
        const auto reads = [&watch] { return watch.reads.exchange(0); };
        auto catalog = Catalog(watch, index);
        const auto first = catalog.Load(root);
        Require(reads() == 8 && first.diagnostics.size() == 1, "The first scan reads every file.");
        const auto again = catalog.Load(root);
        Require(reads() == 0 && TextsOf(again) == TextsOf(first), "The second reads none.");
        Require(again.diagnostics.empty(), "A refused chart is named by the scan that read it only.");
        const auto written = std::filesystem::last_write_time(index);
        const auto restored = Catalog(watch, index).Load(root);
        Require(reads() == 0 && TextsOf(restored) == TextsOf(first), "The next run takes the same from the disk.");
        Require(std::filesystem::last_write_time(index) == written, "An unchanged list is not written again.");
        Require(restored.songs[1].patterns.front().backgroundPath == root / "1/bg.png" &&
                    restored.songs[1].patterns.front().pattern.sourcePath == root / "1/0.osu" &&
                    restored.songs[1].patterns.front().bpmRange == std::pair{120.0, 180.0},
                "The paths and values come back.");

        WriteTextFile(root / "0/1.osu", "taiko|Song 0|a.mp3|Renamed||123");
        WriteTextFile(root / "0/2.osu", "taiko|Song 0|b.mp3|Other||1");
        std::filesystem::remove(root / "2/1.osu");
        std::filesystem::remove_all(root / "1");
        const auto changed = Catalog(watch, index).Load(root);
        Require(reads() == 2 && TitlesOf(changed) == std::vector<std::string>{"Song 0 2", "Song 0 1", "Song 2 1"},
                "Only what changed is read; what is gone leaves the list.");
        Require(TitlesOf(Catalog(watch, index).Load(root)) == TitlesOf(changed) && reads() == 0,
                "That was written too.");
        // A cut or foreign index is none at all.
        std::filesystem::resize_file(index, std::filesystem::file_size(index) / 2);
        Require(TitlesOf(Catalog(watch, index).Load(root)) == TitlesOf(changed) && reads() == 4,
                "A cut index is made again.");
        std::filesystem::rename(root, fixture.Path() / "Moved");
        Require(TitlesOf(Catalog(watch, index).Load(fixture.Path() / "Moved")) == TitlesOf(changed) && reads() == 4,
                "The index of another folder is not used.");
        // Another folder in the same catalog, then the first one again.
        auto two = Catalog(watch);
        static_cast<void>(two.Load(fixture.Path() / "Moved"));
        WriteSongs(fixture.Path() / "Second", 1, 1);
        Require(TitlesOf(two.Load(fixture.Path() / "Second")) == std::vector<std::string>{"Song 0 1"},
                "A catalog lists the folder it is asked for.");
    }

    // A pack's songs are called by their own names, which the other files tell, and blank charts are no songs.
    void TestOsuCatalogPacks()
    {
        TemporaryDirectory fixture("YOUMUOsuCatalogPacks");
        const auto root = fixture.Path() / "Songs", index = fixture.Path() / "index.bin";
        // The pack is read before the folder that tells one of its names.
        WriteTextFile(root / "1 Pack/a.osu", "taiko|Pack|a.mp3|Rain||10");
        WriteTextFile(root / "1 Pack/b.osu", "taiko|Pack|b.mp3|Wind||10");
        WriteTextFile(root / "1 Pack/blank.osu", "blank|Pack|c.mp3|asdf||1");
        WriteTextFile(root / "2 Song/s.osu", "mania|Rain|s.mp3|Hard");
        // Several songs that are no pack keep their names; a blank chart alone in its folder is a song.
        WriteTextFile(root / "3 Two/a.osu", "taiko|One|a.mp3|Oni||10");
        WriteTextFile(root / "3 Two/b.osu", "blank|One|b.mp3|zzz||1");
        WriteTextFile(root / "4 Alone/a.osu", "blank|Alone|a.mp3|Oni||1");
        // Of a pack where every chart is blank or of another mode nothing is listed.
        WriteTextFile(root / "5 Empty/a.osu", "blank|Pack|a.mp3|x||1");
        WriteTextFile(root / "5 Empty/b.osu", "mania|Pack|b.mp3|y");
        LineReader::Watch watch;
        const auto reads = [&watch] { return watch.reads.exchange(0); };
        auto catalog = Catalog(watch, index);
        std::vector<std::string> published;
        const auto first = catalog.Load(root, {}, [&published](const SongCatalogEntry &song)
                                        { published.push_back(song.music.names.front()); });
        const std::vector<std::string> expected{"Alone 1", "One 1", "Rain! 1", "Wind 1"};
        Require(TitlesOf(first) == expected, "A pack's charts are songs of their own names, without the blank ones.");
        Require(published == std::vector<std::string>{"One", "Alone", "Rain!", "Wind"},
                "The pack's songs come when every other file is read, already named.");
        Require(first.songs[2].patterns.front().pattern.name == "Pack", "Their charts have the pack's name.");
        static_cast<void>(reads());
        Require(TextsOf(Catalog(watch, index).Load(root)) == TextsOf(first) && reads() == 0,
                "The next run finds the same without reading a file.");
        // Another folder's change changes the names, and only that file is read.
        WriteTextFile(root / "2 Song/s.osu", "mania|Wind|s.mp3|Hardest");
        Require(TitlesOf(catalog.Load(root)) == std::vector<std::string>{"Alone 1", "One 1", "Rain 1", "Wind! 1"} &&
                    reads() == 1,
                "The names follow the files that tell them.");
        std::filesystem::remove_all(root / "2 Song");
        Require(TitlesOf(catalog.Load(root)) == std::vector<std::string>{"Alone 1", "One 1", "Rain 1", "Wind 1"} &&
                    reads() == 0,
                "So they do when the file is gone.");
        // Without the second song the folder is of one song, and its chart counts again.
        std::filesystem::remove(root / "3 Two/a.osu");
        Require(TitlesOf(catalog.Load(root)).at(1) == "One 1" && reads() == 0, "What is blank depends on the folder.");
    }

    // A first scan takes long: a stop ends it at once, nothing half read is shown, and the next scan goes on from
    // there.
    void TestOsuCatalogStop()
    {
        TemporaryDirectory fixture("YOUMUOsuCatalogStop");
        const auto root = fixture.Path() / "Songs", index = fixture.Path() / "index.bin";
        constexpr std::size_t Folders = 40, Charts = 5, StopAt = 63; // In the middle of the 13th folder.
        WriteSongs(root, Folders, Charts);
        const auto before = StateOf(root);
        LineReader::Watch whole;
        const auto expected = TextsOf(Catalog(whole).Load(root));
        for (const std::size_t threads : {1U, 4U})
        {
            std::filesystem::remove(index);
            LineReader::Watch watch{.stopAt = StopAt};
            std::vector<std::size_t> published;
            const auto stopped = Catalog(watch, index, threads)
                                     .Load(root, watch.stop.get_token(), [&](const SongCatalogEntry &song)
                                           { published.push_back(song.patterns.size()); });
            Require(stopped.cancelled && watch.reads < StopAt + Charts * threads,
                    "A stop ends the scan within a few files.");
            Require(std::ranges::all_of(published, [](const std::size_t count) { return count == Charts; }),
                    "What was shown until then is whole songs.");
            LineReader::Watch rest;
            const auto finished = Catalog(rest, index, threads).Load(root);
            Require(!finished.cancelled && TextsOf(finished) == expected, "The next scan finds everything.");
            Require(rest.reads == (Folders - published.size()) * Charts, "It reads only what was not kept.");
        }
        LineReader::Watch none;
        none.stop.request_stop();
        Require(Catalog(none, index).Load(root, none.stop.get_token()).cancelled && none.reads == 0,
                "A scan stopped before it began reads nothing.");
        Require(StateOf(root) == before, "The folder is only read.");
    }

    // As many songs as an osu! player may have: the time grows with the files, and the threads give the same list.
    void TestOsuCatalogManySongs()
    {
        TemporaryDirectory fixture("YOUMUOsuCatalogMany");
        const auto root = fixture.Path() / "Songs", index = fixture.Path() / "index.bin";
        WriteSongs(root, 1000, 4);
        LineReader::Watch watch;
        const auto one = TextsOf(Catalog(watch).Load(root));
        Require(one.size() == 1000 && TextsOf(Catalog(watch, index, 4).Load(root)) == one,
                "Any number of threads lists the same.");
        watch.reads = 0;
        const auto start = std::chrono::steady_clock::now();
        Require(TextsOf(Catalog(watch, index).Load(root)) == one && watch.reads == 0, "So does the index.");
        // Far above what it takes (about 0.1 s), so only a time that grows with the square fails.
        Require(std::chrono::steady_clock::now() - start < std::chrono::seconds{5},
                "A list that is known comes quickly.");
    }
} // namespace tests
