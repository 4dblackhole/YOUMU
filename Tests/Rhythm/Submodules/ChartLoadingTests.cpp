#include "TestSupport.h"
#include "GameFlow/ChartLoadJob.h"
#include "GameScene/MusicSelectScene/Submodules/SongSelectionState.h"
#include "Mode/PlayGameModeFactory.h"
#include <atomic>
#include <future>
#include <thread>

namespace tests
{
    namespace
    {
        template<class Result> Result WaitForLoad(ChartLoadJob<Result>& job)
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
            while (std::chrono::steady_clock::now() < deadline)
            {
                if (auto result = job.Poll()) return std::move(*result);
                std::this_thread::yield();
            }
            throw std::runtime_error("Chart load worker did not complete.");
        }
    }

    // Cancelling is an expected outcome (Parsing/LoadCancellation.h): a cancelled load returns a result marked as
    // cancelled, never a chart diagnostic and never an exception. Checks sit between the stages of a load.
    void TestChartLoadCancellation()
    {
        std::stop_source cancellation;
        static_cast<void>(cancellation.request_stop());
        const auto stop = cancellation.get_token();
        PatternDocument pattern;
        pattern.mode = "Taiko";
        const auto created = TaikoMode{}.CreateSession(pattern, {}, stop);
        Require(created.cancelled && !created.session && created.diagnostics.empty(),
                "A cancelled session build returns a cancelled result without a session or diagnostics.");
        Require(!CountPlayableNotes(pattern, {}, stop).has_value(), "A cancelled note count has no count.");
        const auto loaded = TaikoMode{}.LoadSession("missing.ymp", {}, stop);
        Require(loaded.cancelled && loaded.diagnostics.empty(),
                "Loading cancellation must not become a chart diagnostic (here: a missing file).");
        const auto missing = TaikoMode{}.LoadSession("missing.ymp");
        Require(!missing.cancelled && !missing.diagnostics.empty(),
                "A missing chart without cancellation is a diagnostic, reported without an exception.");

        TemporaryDirectory fixture("YOUMUCatalogProgress");
        const auto root = fixture.Path() / "Songs";
        WriteTextFile(root / "Song/Music/song.ymm", "Version: 1\nFile: song.mp3\nMusic Name 1: Song\n");
        WriteTextFile(root / "Song/Music/song.mp3", "audio-placeholder");
        WriteTextFile(root / "Song/Chart/Set/chart.ymp", "Version: 1\nPattern Name: Chart\n"
            "Mode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n");
        const auto cache = fixture.Path() / "index.bin";
        std::vector<SongCatalogEntry> progress;
        auto catalog = SongCatalog::MetadataIndex(cache, CountPlayableNotes);
        const auto complete = catalog.Load(root, {}, [&](SongCatalogEntry entry)
        {
            progress.push_back(std::move(entry));
        });
        Require(complete.PatternCount() == 1 && progress.size() == 2 && progress[0].patterns.empty(),
                "Publish metadata first and only validated, counted patterns afterward.");
        Require(progress[1].patterns.size() == 1 && progress[1].patterns[0].noteCount == 1,
                "Publish metadata first and only validated, counted patterns afterward.");
        std::ifstream beforeFile(cache, std::ios::binary);
        const std::string before{std::istreambuf_iterator<char>{beforeFile}, {}};
        beforeFile.close();
        std::stop_source duringProgress;
        const auto stoppedAfterMetadata = SongCatalog::MetadataIndex(cache, CountPlayableNotes).Load(root,
            duringProgress.get_token(), [&](SongCatalogEntry entry)
            {
                Require(entry.patterns.empty(), "Cancellation after metadata must prevent pattern publication.");
                static_cast<void>(duringProgress.request_stop());
            });
        Require(stoppedAfterMetadata.cancelled, "A scan cancelled during progress returns a cancelled catalog.");
        std::ifstream afterFile(cache, std::ios::binary);
        const std::string after{std::istreambuf_iterator<char>{afterFile}, {}};
        Require(before == after, "Canceled loading must preserve the previously committed index.");
        std::stop_source duringCount;
        const auto canceledCache = fixture.Path() / "cancelled.bin";
        const auto counter = [&](const PatternDocument& document, const EffectDocument& effects,
                                 std::stop_token token)
        {
            static_cast<void>(duringCount.request_stop());
            return CountPlayableNotes(document, effects, token);
        };
        const auto stoppedInCount = SongCatalog::MetadataIndex(canceledCache, counter).Load(root, duringCount.get_token());
        Require(stoppedInCount.cancelled, "A scan cancelled while counting notes returns a cancelled catalog.");
        Require(!std::filesystem::exists(canceledCache), "A canceled note compilation must not commit an index.");
        for (const auto& file : std::filesystem::directory_iterator(fixture.Path()))
            Require(file.path().extension() != ".tmp", "Canceled cache writes must not leave temporary files.");
    }

    void TestChartLoadJobLifetime()
    {
        // The test owns its workers, as the game client does; they outlive every job below.
        ChartLoadWorkers workers;
        const auto started = std::make_shared<std::promise<void>>();
        auto began = started->get_future();
        const auto release = std::make_shared<std::promise<void>>();
        const auto gate = release->get_future().share();
        const auto observedStop = std::make_shared<std::promise<bool>>();
        auto stopped = observedStop->get_future();
        auto job = StartChartLoad(workers, [started, gate, observedStop](std::stop_token stop)
        {
            started->set_value();
            gate.wait();
            observedStop->set_value(stop.stop_requested());
            return 7;
        });
        const bool beganInTime = began.wait_for(std::chrono::seconds{5}) == std::future_status::ready;
        const auto start = std::chrono::steady_clock::now();
        job.Cancel();
        const auto elapsed = std::chrono::steady_clock::now() - start;
        release->set_value();
        Require(beganInTime && elapsed < std::chrono::seconds{1} && !job.Busy(),
            "Cancel must release the caller without waiting for its running worker.");
        Require(stopped.wait_for(std::chrono::seconds{5}) == std::future_status::ready && stopped.get(),
            "Canceled work must receive its stop signal while owning its copied data.");
        auto success = StartChartLoad(workers, [](std::stop_token) { return 42; });
        Require(WaitForLoad(success) == 42 && !success.Busy(), "Polling must deliver one owned result.");
        auto failure = StartChartLoad(workers, [](std::stop_token) -> int { throw std::runtime_error("load failure"); });
        bool propagated = false;
        try { static_cast<void>(WaitForLoad(failure)); }
        catch (const std::runtime_error& error) { propagated = std::string_view(error.what()) == "load failure"; }
        Require(propagated && !failure.Busy(), "Worker failures must be delivered once through Poll.");
    }

    void TestSongCatalogProgressSelection()
    {
        SongSelectionState state;
        state.SetCatalogLoading(true);
        SongCatalogEntry song;
        song.metadataPath = "song.ymm";
        song.music.names = {"Song"};
        state.MergeCatalogProgress({song});
        Require(state.VisibleSongs().size() == 1 && state.Catalog().PatternCount() == 0,
            "A metadata-only song is visible before its first pattern.");
        SongCatalogPattern first;
        first.patternPath = "first.ymp";
        first.pattern.mode = "Taiko";
        song.patterns = {first};
        state.MergeCatalogProgress({song});
        SongCatalogPattern second = first;
        second.patternPath = "second.ymp";
        song.patterns = {second};
        state.MergeCatalogProgress({song});
        state.SelectPattern(1);
        state.SetLaunchError(SongSelectionState::LaunchErrorKind::Pattern, "retained error");
        SongCatalogEntry other;
        other.metadataPath = "other.ymm";
        other.music.names = {"Other"};
        state.MergeCatalogProgress({other, song});
        Require(state.CatalogLoading() && state.Catalog().PatternCount() == 2 && state.PatternIndex() == 1,
                "Progress must preserve selection/errors and deduplicate patterns.");
        Require(state.Error() && state.Error()->detail == "retained error",
                "Progress must preserve selection/errors and deduplicate patterns.");
        SongCatalogLoadResult finished;
        song.patterns = {second, first};
        finished.songs = {other, song};
        state.FinishCatalog(std::move(finished));
        const auto index = state.VisibleSongs()[state.FocusedPosition()];
        Require(!state.CatalogLoading() && index == 1 && state.PatternIndex() == 0,
            "Final catalog sorting must preserve selected metadata and pattern paths.");
    }

    // A scan after songs were removed outside the game (Explorer): the focus stays where the removed song or chart was.
    void TestSongCatalogRemovedSelection()
    {
        const auto chart = [](const char *path) {
            SongCatalogPattern pattern;
            pattern.patternPath = path;
            pattern.pattern.mode = "Taiko";
            return pattern;
        };
        const auto song = [&](const char *metadata, const char *name, std::vector<SongCatalogPattern> patterns) {
            SongCatalogEntry entry;
            entry.metadataPath = metadata;
            entry.music.names = {name};
            entry.patterns = std::move(patterns);
            return entry;
        };
        const auto catalog = [](std::vector<SongCatalogEntry> songs) {
            SongCatalogLoadResult result;
            result.songs = std::move(songs);
            return result;
        };
        const auto a = song("a.ymm", "A", {chart("a1.ymp")});
        const auto b = song("b.ymm", "B", {chart("b1.ymp"), chart("b2.ymp"), chart("b3.ymp")});
        const auto c = song("c.ymm", "C", {chart("c1.ymp"), chart("c2.ymp")});
        const auto focused = [](const SongSelectionState &state) {
            const auto *const song = state.FocusedSong();
            const auto *const pattern = state.SelectedPattern();
            return std::pair{song ? song->music.names.front() : std::string{},
                             pattern ? pattern->patternPath.string() : std::string{}};
        };
        SongSelectionState state;
        state.FinishCatalog(catalog({a, b, c}));
        state.SelectVisibleSong(1);
        state.SelectPattern(2);
        Require(focused(state) == std::pair{std::string{"B"}, std::string{"b3.ymp"}}, "B's third chart is focused.");
        // The focused chart goes: the same song keeps the focus at that row (now the last chart).
        state.FinishCatalog(catalog({a, song("b.ymm", "B", {chart("b1.ymp"), chart("b2.ymp")}), c}));
        Require(focused(state) == std::pair{std::string{"B"}, std::string{"b2.ymp"}},
                "A removed chart leaves the focus on its song's chart at that row.");
        // The focused song goes: the song after it takes its place, on its first chart.
        state.FinishCatalog(catalog({a, c}));
        Require(focused(state) == std::pair{std::string{"C"}, std::string{"c1.ymp"}},
                "A removed song leaves the focus on the song after it.");
        // The last song goes: the focus goes to the one before it, which is now last.
        state.FinishCatalog(catalog({a}));
        Require(focused(state) == std::pair{std::string{"A"}, std::string{"a1.ymp"}},
                "A removed last song leaves the focus on the new last song.");
        // Restored songs: the focused song stays focused wherever it now sorts.
        state.FinishCatalog(catalog({a, b, c}));
        Require(focused(state).first == "A", "Restored songs keep the focus on the song that had it.");
        state.FinishCatalog(catalog({}));
        Require(state.FocusedSong() == nullptr && state.VisibleSongs().empty(), "No songs left: nothing is focused.");
        state.FinishCatalog(catalog({a, b}));
        Require(focused(state).first == "A", "From an empty list the first song is focused.");
    }

    // After an osu! import the list moves to the first placed chart once a scan lists it (CONV-01.13).
    void TestSongCatalogImportFocus()
    {
        const auto chart = [](const char *path) {
            SongCatalogPattern pattern;
            pattern.patternPath = path;
            pattern.pattern.mode = "Taiko";
            return pattern;
        };
        const auto song = [&](const char *metadata, const char *name, std::vector<SongCatalogPattern> patterns) {
            SongCatalogEntry entry;
            entry.metadataPath = metadata;
            entry.music.names = {name};
            entry.patterns = std::move(patterns);
            return entry;
        };
        const auto catalog = [](std::vector<SongCatalogEntry> songs) {
            SongCatalogLoadResult result;
            result.songs = std::move(songs);
            return result;
        };
        const auto focused = [](const SongSelectionState &state) {
            const auto *const song = state.FocusedSong();
            const auto *const pattern = state.SelectedPattern();
            return std::pair{song ? song->music.names.front() : std::string{},
                             pattern ? pattern->patternPath.string() : std::string{}};
        };
        const auto a = song("Songs/a/Music/a.ymm", "A", {chart("Songs/a/Chart/x/a1.ymp")});
        const auto c = song("Songs/c/Music/c.ymm", "C", {chart("Songs/c/Chart/x/c1.ymp")});
        // A new song: its metadata comes first, then its charts one by one; the request names it lexically differently.
        SongSelectionState state;
        state.FinishCatalog(catalog({a, c}));
        state.SetCatalogLoading(true);
        state.FocusWhenListed("Songs/./n/Music/n.ymm", "Songs/n/Chart/y/../x/n2.ymp");
        Require(focused(state).first == "A", "Nothing moves before the scan lists the imported song.");
        state.MergeCatalogProgress({song("Songs/n/Music/n.ymm", "N", {})});
        Require(focused(state).first == "N", "The imported song is focused as soon as it is listed.");
        state.MergeCatalogProgress({song("Songs/n/Music/n.ymm", "N", {chart("Songs/n/Chart/x/n1.ymp")})});
        state.MergeCatalogProgress({song("Songs/n/Music/n.ymm", "N", {chart("Songs/n/Chart/x/n2.ymp")})});
        Require(focused(state) == std::pair{std::string{"N"}, std::string{"Songs/n/Chart/x/n2.ymp"}},
                "The imported chart is selected when its chart arrives.");
        state.MergeCatalogProgress({c});
        state.FinishCatalog(catalog({a, c, song("Songs/n/Music/n.ymm", "N",
                                                {chart("Songs/n/Chart/x/n1.ymp"), chart("Songs/n/Chart/x/n2.ymp")})}));
        Require(focused(state).second == "Songs/n/Chart/x/n2.ymp", "The finished scan keeps the imported chart.");

        // The user moves first: the request is dropped and the scan does not pull the focus away.
        state.FinishCatalog(catalog({a, c}));
        state.FocusWhenListed("Songs/n/Music/n.ymm", "Songs/n/Chart/x/n1.ymp");
        state.SelectVisibleSong(1);
        state.MergeCatalogProgress({song("Songs/n/Music/n.ymm", "N", {chart("Songs/n/Chart/x/n1.ymp")})});
        Require(focused(state).first == "C", "A focus the user chose during the scan stays.");

        // A chart joining a song already listed: the song is focused at once, then the chart when the scan lists it.
        // The search hid every song; it is cleared so the song shows.
        state.FinishCatalog(catalog({a, c}));
        state.SetSearchText(L"zzz");
        Require(state.VisibleSongs().empty(), "The search hides every song.");
        state.FocusWhenListed("Songs/c/Music/c.ymm", "Songs/c/Chart/y/c2.ymp");
        const auto listedChart = std::pair{std::string{"C"}, std::string{"Songs/c/Chart/x/c1.ymp"}};
        Require(state.SearchText().empty() && focused(state) == listedChart,
                "A hidden song clears the search and is focused on its listed chart.");
        state.MergeCatalogProgress({song("Songs/c/Music/c.ymm", "C", {chart("Songs/c/Chart/y/c2.ymp")})});
        Require(focused(state).second == "Songs/c/Chart/y/c2.ymp", "The joined chart is selected when it arrives.");

        // A finished scan without the chart (refused when read) ends the request: a later scan does not jump.
        state.FinishCatalog(catalog({a, c}));
        state.SelectVisibleSong(0);
        state.FocusWhenListed("Songs/m/Music/m.ymm", "Songs/m/Chart/x/m1.ymp");
        state.FinishCatalog(catalog({a, c}));
        state.FinishCatalog(catalog({a, c, song("Songs/m/Music/m.ymm", "M", {chart("Songs/m/Chart/x/m1.ymp")})}));
        Require(focused(state).first == "A", "A request the finished scan could not answer is dropped.");

        // Imports one after another (stress): each lands on its own chart while the list grows to 300 songs.
        constexpr int Imports = 300;
        state.FinishCatalog(catalog({a, c}));
        bool everyImportFocused = true;
        for (int index = 0; index < Imports; ++index)
        {
            const auto folder = "Songs/s" + std::to_string(index);
            SongCatalogEntry entry;
            entry.metadataPath = folder + "/Music/s.ymm";
            entry.music.names = {"S" + std::to_string(index)};
            SongCatalogPattern pattern;
            pattern.patternPath = folder + "/Chart/x/s.ymp";
            pattern.pattern.mode = "Taiko";
            entry.patterns = {pattern};
            state.FocusWhenListed(entry.metadataPath, pattern.patternPath);
            state.MergeCatalogProgress({entry});
            everyImportFocused = everyImportFocused && focused(state).second == pattern.patternPath.string();
        }
        Require(everyImportFocused && state.VisibleSongs().size() == Imports + 2,
                "Every import in a row is focused and every song stays listed.");
    }
}
