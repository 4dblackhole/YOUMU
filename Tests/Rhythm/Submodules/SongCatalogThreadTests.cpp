#include "TestSupport.h"
#include "Catalog/OrderedReads.h"
#include "Catalog/SongCatalog.h"
#include "GameFlow/ChartLoadJob.h"
#include "Mode/PlayGameModeFactory.h"
#include "Utf8/Utf8.h"
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <latch>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <thread>

// A song list scan that reads with several threads: the queue the threads take songs from (OrderedReads), and that the
// list, its diagnostics, its disk index and its published order are the same for any number of threads.
namespace tests
{
    namespace
    {
        constexpr auto Patience = std::chrono::seconds{10};

        // Waits until `ready`; false when it does not come (a blocked thread fails its test instead of hanging it).
        template <class Ready> [[nodiscard]] bool WaitUntil(Ready ready)
        {
            const auto deadline = std::chrono::steady_clock::now() + Patience;
            while (!ready())
            {
                if (std::chrono::steady_clock::now() > deadline)
                    return false;
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            return true;
        }

        [[nodiscard]] std::string PatternText(const std::string &name, const std::string &effect, const int measures)
        {
            std::string text = "Version: 1\n";
            if (!effect.empty())
                text += "Effect file: " + effect + "\n";
            text += "Pattern Name: " + name + "\nMode: Taiko\nBase BPM: 120\n[Pattern]\n";
            for (int measure = 0; measure < measures; ++measure)
                text += "0/1,1,0\n1/4,2,0\n1/2,1,0\n--\n";
            return text;
        }

        void WriteSong(const std::filesystem::path &folder, const std::string &title)
        {
            WriteTextFile(folder / "Music/song.ymm", "Version: 1\nMusic Name 1: " + title + "\n");
        }

        // Songs of uneven size, and every way a file can be unusable or shared.
        void WriteMixedSongs(const std::filesystem::path &root)
        {
            constexpr int Songs = 40, LongChartEvery = 7, LongChart = 400;
            for (int song = 0; song < Songs; ++song)
            {
                const auto folder = root / ("Song " + std::to_string(song));
                // Titles run against the folder order, so the final sort has work to do.
                WriteSong(folder, "Title " + std::to_string(Songs - song));
                const int measures = song % LongChartEvery == 0 ? LongChart : song % 3;
                WriteTextFile(folder / "Chart/A/a.ymp", PatternText("A", "a.yme", measures));
                WriteTextFile(folder / "Chart/A/a.yme", "Version: 1\n");
                WriteTextFile(folder / "Chart/B/b.ymp", PatternText("B", "", measures + 1));
            }
            WriteTextFile(root / "Song 3/Music/song.ymm", "Version: broken\n");
            WriteTextFile(root / "Song 5/Music/second.ymm", "Version: 1\nMusic Name 1: Second\n");
            WriteTextFile(root / "Song 8/Chart/A/a.ymp", "Version: broken\nPattern Name: A\n");
            WriteTextFile(root / "Song 11/Chart/A/a.yme", "Version: broken\n");
            std::filesystem::remove(root / "Song 14/Chart/A/a.yme");
            WriteTextFile(root / "Song 17/Chart/A/shared.ymp", PatternText("Shared", "a.yme", 2));
            WriteTextFile(root / "Song 20/Chart/A/far.ymp", PatternText("Far", "../../../Song 21/Chart/A/a.yme", 2));
            WriteTextFile(root / "Song 23/Music/song.ymm", "Version: 1\nFile: gone.mp3\nMusic Name 1: Silent\n");
            std::filesystem::create_directories(root / "Not a song");
        }

        [[nodiscard]] std::string TextOf(const Diagnostic &diagnostic)
        {
            return std::to_string(static_cast<int>(diagnostic.severity)) + ' ' +
                   utf8::GenericPathToUtf8Lossy(diagnostic.location.file) + ':' +
                   std::to_string(diagnostic.location.line) + ' ' + diagnostic.message;
        }

        template <class Value> [[nodiscard]] std::string TextOf(const std::optional<Value> &value)
        {
            return value ? std::to_string(*value) : "none";
        }

        [[nodiscard]] std::string TextOf(const SongCatalogEntry &song)
        {
            std::string text = utf8::GenericPathToUtf8Lossy(song.metadataPath) + '|' + song.music.names.front();
            for (const auto &pattern : song.patterns)
            {
                text += '|' + utf8::GenericPathToUtf8Lossy(pattern.patternPath) + ',' + pattern.pattern.name + ',' +
                        TextOf(pattern.noteCount) + ',' + TextOf(pattern.chartLengthSeconds) + ',';
                text += pattern.chartHash.value_or("none") + ',' + pattern.effectHash.value_or("none");
            }
            return text;
        }

        // Everything a scan gives: the list, the diagnostics, what was published and in which order, and the disk index.
        struct ScanOutcome
        {
            std::vector<std::string> songs, diagnostics, published;
            std::string index;
            friend bool operator==(const ScanOutcome &, const ScanOutcome &) = default;
        };

        [[nodiscard]] std::string FileBytes(const std::filesystem::path &path)
        {
            std::ifstream file(path, std::ios::binary);
            return {std::istreambuf_iterator<char>(file), {}};
        }

        [[nodiscard]] ScanOutcome Scan(SongCatalog &catalog, const std::filesystem::path &root,
                                       const std::filesystem::path &cache)
        {
            ScanOutcome outcome;
            const auto result =
                catalog.Load(root, {}, [&](const SongCatalogEntry &entry) { outcome.published.push_back(TextOf(entry)); });
            for (const auto &song : result.songs)
                outcome.songs.push_back(TextOf(song));
            for (const auto &diagnostic : result.diagnostics)
                outcome.diagnostics.push_back(TextOf(diagnostic));
            outcome.index = FileBytes(cache);
            return outcome;
        }

        [[nodiscard]] ScanOutcome ScanFresh(const std::filesystem::path &root, const std::filesystem::path &cache,
                                            const std::size_t threads)
        {
            auto catalog = SongCatalog::MetadataIndex(cache, CountPlayableNotes, threads);
            return Scan(catalog, root, cache);
        }

        // Another program that holds a file open and shares nothing.
        class HeldFile final
        {
          public:
            explicit HeldFile(const std::filesystem::path &path)
                : handle_(CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr))
            {
                Require(handle_ != INVALID_HANDLE_VALUE, "The test holds the file.");
            }
            ~HeldFile() { CloseHandle(handle_); }
            HeldFile(const HeldFile &) = delete;
            HeldFile &operator=(const HeldFile &) = delete;

          private:
            HANDLE handle_;
        };
    } // namespace

    void TestOrderedReads()
    {
        for (const std::size_t threads : {1, 2, 4, 9})
        {
            for (const std::size_t count : {0, 1, 3, 500})
            {
                std::vector<std::atomic<int>> readings(count);
                std::atomic<std::size_t> running{}, most{};
                OrderedReads<std::size_t> reads(count, threads, [&](const std::size_t item) {
                    const std::size_t now = ++running;
                    for (std::size_t seen = most; seen < now && !most.compare_exchange_weak(seen, now);)
                        ;
                    if (item % 50 == 0)
                        std::this_thread::sleep_for(std::chrono::milliseconds{1});
                    ++readings[item];
                    --running;
                    return item * 3;
                }, {});
                for (std::size_t item = 0; item < count; ++item)
                    Require(reads.Next() == item * 3, "Results come back in item order.");
                Require(!reads.Next(), "Past the last item there is nothing.");
                Require(std::ranges::all_of(readings, [](const auto &times) { return times == 1; }),
                        "Every item is read once.");
                Require(most <= std::max<std::size_t>(1, threads), "No more items are read at once than there are threads.");
            }
        }

        // The first item ends only after all the others: one thread is stuck on it while the others take the rest.
        constexpr std::size_t Items = 200;
        std::atomic<std::size_t> others{};
        std::atomic<bool> inTime{true};
        OrderedReads<std::size_t> slowFirst(Items, 2, [&](const std::size_t item) {
            if (item == 0)
                inTime = WaitUntil([&] { return others == Items - 1; });
            else
                ++others;
            return item;
        }, {});
        Require(slowFirst.Next() == std::size_t{0} && inTime, "A slow item keeps only its own thread busy.");

        // A stop and an owner that leaves early end the reading: the item in hand is finished, the rest is not read.
        std::stop_source stop;
        std::atomic<std::size_t> begun{};
        {
            OrderedReads<std::size_t> stopped(Items, 4, [&](const std::size_t item) {
                ++begun;
                static_cast<void>(WaitUntil([&] { return stop.stop_requested(); }));
                return item;
            }, stop.get_token());
            Require(WaitUntil([&] { return begun == 4; }), "Four threads take an item each.");
            static_cast<void>(stop.request_stop());
            Require(!stopped.Next(), "After a stop there is nothing.");
        }
        Require(begun == 4, "After a stop no further item is read.");
        std::atomic<std::size_t> left{};
        {
            OrderedReads<std::size_t> abandoned(100'000, 4, [&](const std::size_t item) {
                ++left;
                std::this_thread::sleep_for(std::chrono::microseconds{100});
                return item;
            }, {});
            Require(abandoned.Next() == std::size_t{0}, "The first item is read.");
        }
        Require(left < 100'000, "An owner that leaves does not wait for the items nobody has read.");
    }

    void TestCatalogReadThreads()
    {
        const std::map<std::size_t, std::size_t> expected{{0, 1}, {1, 1}, {2, 1}, {3, 1}, {4, 2},
                                                          {6, 3}, {8, 4}, {18, 4}, {128, 4}};
        for (const auto &[processors, threads] : expected)
            Require(CatalogReadThreads(processors) == threads,
                    "Half of the processors stay free, and at most four threads read.");
    }

    void TestSongCatalogThreadsAgree()
    {
        TemporaryDirectory fixture("YOUMUThreadsAgree");
        const auto root = fixture.Path() / "Songs";
        const auto cache = fixture.Path() / "index.bin";
        WriteMixedSongs(root);
        const auto cold = ScanFresh(root, cache, 1);
        // Song 3 (a broken YMM) and song 5 (two YMMs) are not listed.
        Require(cold.songs.size() == 38 && cold.diagnostics.size() >= 6 && !cold.index.empty(),
                "The fixture lists its songs and reports its broken files.");
        for (const std::size_t threads : {2, 3, 4, 4, 4, 16})
        {
            std::filesystem::remove(cache);
            Require(ScanFresh(root, cache, threads) == cold, "A first scan gives the same with any number of threads.");
        }

        // Changed, added, repaired and deleted files on top of an index.
        const auto before = FileBytes(cache);
        const auto touch = [](const std::filesystem::path &path, const std::string &text) {
            WriteTextFile(path, text);
            std::filesystem::last_write_time(path, std::filesystem::last_write_time(path) + std::chrono::seconds{2});
        };
        for (const int song : {0, 7, 21, 30})
            touch(root / ("Song " + std::to_string(song)) / "Chart/A/a.yme", "Version: 1\n\n");
        touch(root / "Song 8/Chart/A/a.ymp", PatternText("Repaired", "a.yme", 3));
        touch(root / "Song 3/Music/song.ymm", "Version: 1\nMusic Name 1: Repaired\n");
        touch(root / "Song 9/Chart/B/b.ymp", "Version: broken\n");
        WriteTextFile(root / "Song 14/Chart/A/a.yme", "Version: 1\n");
        std::filesystem::remove_all(root / "Song 33");
        const auto updated = ScanFresh(root, cache, 1);
        Require(updated.songs != cold.songs && updated.index != before, "The changes show.");
        for (const std::size_t threads : {2, 4, 4})
        {
            std::ofstream(cache, std::ios::binary | std::ios::trunc) << before;
            Require(ScanFresh(root, cache, threads) == updated,
                    "A scan over an index gives the same with any number of threads.");
        }
    }

    // One YME two patterns name, broken and then repaired: both patterns come back counted.
    void TestSongCatalogSharedEffect()
    {
        for (const std::size_t threads : {1, 4})
        {
            TemporaryDirectory fixture("YOUMUSharedEffect");
            const auto root = fixture.Path() / "Songs";
            const auto cache = fixture.Path() / "index.bin";
            const auto effect = root / "One/Chart/Set/shared.yme";
            WriteSong(root / "One", "One");
            WriteSong(root / "Two", "Two");
            WriteTextFile(root / "One/Chart/Set/a.ymp", PatternText("A", "shared.yme", 1));
            WriteTextFile(root / "One/Chart/Set/b.ymp", PatternText("B", "shared.yme", 2));
            WriteTextFile(root / "Two/Chart/Set/c.ymp", PatternText("C", "../../../One/Chart/Set/shared.yme", 3));
            WriteTextFile(effect, "Version: broken\n");
            const auto load = [&](std::stop_token stop, SongCatalog::ProgressHandler progress) {
                return SongCatalog::MetadataIndex(cache, CountPlayableNotes, threads).Load(root, stop, std::move(progress));
            };
            Require(load({}, {}).PatternCount() == 0, "No pattern is usable while the YME they name is broken.");
            const auto brokenAt = std::filesystem::last_write_time(effect);
            WriteTextFile(effect, "Version: 1\n");
            std::filesystem::last_write_time(effect, brokenAt + std::chrono::seconds{2});

            // One catalog whose scan stops after the first song's patterns, then scans again.
            auto catalog = SongCatalog::MetadataIndex(cache, CountPlayableNotes, threads);
            std::stop_source stop;
            const auto stopped = catalog.Load(root, stop.get_token(), [&](const SongCatalogEntry &entry) {
                if (!entry.patterns.empty() && entry.patterns.front().pattern.name == "B")
                    static_cast<void>(stop.request_stop());
            });
            Require(stopped.cancelled, "The scan stops between the songs.");
            for (const auto &repaired : {catalog.Load(root), load({}, {})})
            {
                std::map<std::string, std::optional<std::size_t>> counts;
                for (const auto &song : repaired.songs)
                    for (const auto &pattern : song.patterns)
                        counts[pattern.pattern.name] = pattern.noteCount;
                Require(counts == std::map<std::string, std::optional<std::size_t>>{{"A", 3}, {"B", 6}, {"C", 9}},
                        "Every pattern of a repaired YME is counted again.");
            }
        }
    }

    void TestSongCatalogThreadStop()
    {
        TemporaryDirectory fixture("YOUMUThreadStop");
        const auto root = fixture.Path() / "Songs";
        const auto cache = fixture.Path() / "index.bin";
        WriteMixedSongs(root);
        const auto complete = ScanFresh(root, cache, 1);
        const auto published = static_cast<int>(complete.published.size());
        // Stopped at every tenth published entry, then scanned again by the same catalog and by a new one.
        for (int after = 0; after < published; after += 10)
        {
            std::filesystem::remove(cache);
            auto catalog = SongCatalog::MetadataIndex(cache, CountPlayableNotes, 4);
            std::stop_source stop;
            int seen{};
            const auto stopped = catalog.Load(root, stop.get_token(), [&](const SongCatalogEntry &) {
                Require(seen <= after, "Nothing is published after a stop.");
                if (seen++ == after)
                    static_cast<void>(stop.request_stop());
            });
            Require(stopped.cancelled && stopped.songs.empty() && stopped.diagnostics.empty(),
                    "A stopped scan is a cancelled result without songs or diagnostics.");
            Require(!std::filesystem::exists(cache), "A stopped scan writes no index.");
            const auto again = Scan(catalog, root, cache);
            Require(again == complete, "The scan after a stopped one gives the whole list.");
        }

        // Stopped at any moment by another thread, also while threads read.
        for (int round = 0; round < 60; ++round)
        {
            std::filesystem::remove(cache);
            auto catalog = SongCatalog::MetadataIndex(cache, CountPlayableNotes, 4);
            std::stop_source stop;
            const std::jthread stopper([&stop, round] {
                std::this_thread::sleep_for(std::chrono::microseconds{round * 500});
                static_cast<void>(stop.request_stop());
            });
            const auto result = catalog.Load(root, stop.get_token());
            Require(result.cancelled || result.songs.size() == complete.songs.size(),
                    "A scan is either cancelled or whole.");
            Require(Scan(catalog, root, cache).songs == complete.songs, "The next scan lists every song.");
        }
    }

    // The reading threads are the scan's own: while all of them are busy, the game's second worker still takes a play's
    // load at once, and a scan of another folder after the first one was cancelled.
    void TestSongCatalogScanLeavesWorker()
    {
        TemporaryDirectory fixture("YOUMUScanWorkers");
        const auto root = fixture.Path() / "Songs", other = fixture.Path() / "Other";
        WriteMixedSongs(root);
        WriteSong(other / "Only", "Only");
        WriteTextFile(other / "Only/Chart/Set/only.ymp", PatternText("Only", "", 1));
        constexpr std::size_t Threads = 4;
        std::atomic<std::size_t> reading{};
        std::atomic<bool> release{};
        const SongCatalog::PatternNoteCounter held = [&](const PatternDocument &pattern, const EffectDocument &effects,
                                                         std::stop_token stop) {
            ++reading;
            static_cast<void>(WaitUntil([&] { return release.load(); }));
            return CountPlayableNotes(pattern, effects, stop);
        };
        const auto finish = [](auto &job) {
            using Result = std::remove_cvref_t<decltype(*job.Poll())>;
            std::optional<Result> result;
            Require(WaitUntil([&] { return (result = job.Poll()).has_value(); }), "The load ends.");
            return std::move(*result);
        };
        ChartLoadWorkers workers;
        auto scan = StartChartLoad(workers, [&held, root](std::stop_token stop) {
            return SongCatalog::MetadataIndex(std::nullopt, held, Threads).Load(root, stop);
        });
        const bool allBusy = WaitUntil([&] { return reading == Threads; });
        auto play = StartChartLoad(workers, [chart = root / "Song 0/Chart/A/a.ymp"](std::stop_token stop) {
            return TaikoMode{}.LoadSession(chart, std::nullopt, stop).Succeeded();
        });
        const bool played = finish(play);
        Require(allBusy && played && scan.Busy(), "A play loads while every reading thread of the scan is busy.");

        scan.Cancel();
        auto next = StartChartLoad(workers, [other](std::stop_token stop) {
            return SongCatalog::MetadataIndex(std::nullopt, CountPlayableNotes, Threads).Load(other, stop);
        });
        const auto listed = finish(next);
        release = true;
        Require(!listed.cancelled && listed.songs.size() == 1 && listed.PatternCount() == 1,
                "Another folder is listed before the cancelled scan's threads end.");
    }

    // A file another program holds is reported and the rest is listed; once it is let go, unchanged, the next scan reads
    // it: the index does not remember the failure.
    void TestSongCatalogHeldFiles()
    {
        for (const std::size_t threads : {1, 4})
        {
            TemporaryDirectory fixture("YOUMUHeldFiles");
            const auto root = fixture.Path() / "Songs";
            const auto cache = fixture.Path() / "index.bin";
            constexpr int Songs = 6;
            for (int song = 0; song < Songs; ++song)
            {
                const auto folder = root / std::to_string(song);
                WriteSong(folder, std::to_string(song));
                WriteTextFile(folder / "Chart/Set/a.ymp", PatternText("A", "a.yme", 1));
                WriteTextFile(folder / "Chart/Set/a.yme", "Version: 1\n");
            }
            const auto load = [&] { return SongCatalog::MetadataIndex(cache, CountPlayableNotes, threads).Load(root); };
            {
                const HeldFile music(root / "1/Music/song.ymm"), pattern(root / "2/Chart/Set/a.ymp"),
                    effect(root / "3/Chart/Set/a.yme");
                for (int scan = 0; scan < 2; ++scan)
                {
                    const auto held = load();
                    Require(held.songs.size() == Songs - 1 && held.PatternCount() == Songs - 3,
                            "The other songs and patterns are listed.");
                    const auto unopened = std::ranges::count_if(held.diagnostics, [](const Diagnostic &diagnostic) {
                        return diagnostic.message.starts_with("Unable to open chart file");
                    });
                    Require(unopened == 3, "Each held file is reported once a scan.");
                }
            }
            const auto free = load();
            Require(free.Succeeded() && free.songs.size() == Songs && free.PatternCount() == Songs,
                    "The files are read once nobody holds them.");
            for (const auto &song : free.songs)
                Require(song.patterns.front().noteCount == std::size_t{3}, "Every pattern has its count.");
        }
    }
} // namespace tests
