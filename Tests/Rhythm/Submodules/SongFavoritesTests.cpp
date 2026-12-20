#include "TestSupport.h"
#include "TestCases.h"
#include "Catalog/ChartHash.h"
#include "GameScene/MusicSelectScene/Submodules/SongSelectionState.h"
#include "GameScene/MusicSelectScene/Submodules/SongFavoritesJson.h"
#include "../../SongSelectionEdits.h"
#include "Utf8/Utf8.h"
#include <Windows.h>
#include <iterator>

namespace tests
{
    namespace
    {
        std::string Read(const std::filesystem::path &path)
        {
            std::ifstream file(path, std::ios::binary);
            return {std::istreambuf_iterator<char>{file}, {}};
        }
        SongFavoriteFolder Collection(std::variant<SongFavoriteFolder, std::string> read)
        {
            Require(std::holds_alternative<SongFavoriteFolder>(read), "The collection file reads.");
            return std::get<SongFavoriteFolder>(std::move(read));
        }
        std::uint64_t Joined(std::variant<std::uint64_t, std::string> merged)
        {
            Require(std::holds_alternative<std::uint64_t>(merged), "The collection joins.");
            return std::get<std::uint64_t>(merged);
        }
        std::vector<std::wstring> JsonFiles(const std::filesystem::path &directory)
        {
            std::vector<std::wstring> names;
            for (const auto &entry : std::filesystem::directory_iterator(directory))
                names.push_back(entry.path().filename().wstring());
            std::ranges::sort(names);
            return names;
        }
        std::string CollectionSource(std::string_view name, std::string_view hash)
        {
            return "{\"format\":\"YOUMU collection\",\"version\":1,\"name\":\"" + std::string(name) +
                   "\",\"charts\":[{\"sha256\":\"" + std::string(hash) + "\"}]}";
        }
    }
    void TestSongFavoritesPersistence()
    {
        const TemporaryDirectory fixture("collections-logic");
        const auto &root = fixture.Path();
        const auto directory = root / L"Collections";
        const auto pattern = root / L"天使の夢 한글.ymp";
        WriteTextFile(pattern, "chart bytes must remain untouched");
        const auto hash = TryChartFileHash(pattern).value(), other = ChartBytesHash("other chart").value();
        SongFavorites store(directory);
        Require(!store.Load() && !std::filesystem::exists(directory), "A missing folder loads as empty without creating it.");
        auto values = store.Values();
        // A refused name yields why instead of the id.
        const auto created = [](std::variant<std::uint64_t, std::string> result) { return std::get<std::uint64_t>(result); };
        const auto first = created(values.Create(L" 練習 한글 \"A\" "));
        const auto second = created(values.Create(L"Favorites 🎵"));
        Require(std::holds_alternative<std::string>(values.Create(L"FAVORITES 🎵")),
                "Two collections cannot share a name, whatever the letter case.");
        static_cast<void>(values.SetMembership(first, hash, true, {L"Angel Dream", L"Takahashi", L"Oni"}));
        static_cast<void>(values.SetMembership(second, hash, true));
        static_cast<void>(values.SetMembership(second, other, true));
        Require(!store.Save(values), "Save Unicode collections.");
        Require(JsonFiles(directory) == std::vector<std::wstring>{L"Favorites 🎵.json", L"練習 한글 _A_.json"},
                "Each collection is its own file named after it; quotation marks become '_'.");
        const auto serialized = Read(directory / L"練習 한글 _A_.json");
        Require(serialized.find("\"format\": \"YOUMU collection\"") != std::string::npos &&
                serialized.find("\"sha256\": \"" + hash + "\"") != std::string::npos,
                "A collection file names its format and lists charts by SHA-256.");
        Require(serialized.find("\\\"A\\\"") != std::string::npos && serialized.find("\"pattern\": \"Oni\"") != std::string::npos,
                "The writer escapes quotation marks and keeps chart labels.");
        SongFavorites reload(directory);
        Require(!reload.Load() && reload.Values().folders.size() == 2, "Collections load from their files.");
        const auto *named = reload.Values().FindName(L"練習 한글 \"A\"");
        Require(named && named->charts.at(hash) == SongCollectionChart{L"Angel Dream", L"Takahashi", L"Oni"},
                "Names, membership and labels round-trip across instances.");
        Require(reload.Values().FindName(L"favorites 🎵")->charts.size() == 2, "A chart can be in several collections.");

        values = store.Values();
        static_cast<void>(values.Rename(first, L"Renamed"));
        Require(!store.Save(values) && JsonFiles(directory) == std::vector<std::wstring>{L"Favorites 🎵.json", L"Renamed.json"},
                "Renaming writes the new file and removes the old one.");
        static_cast<void>(values.Rename(first, L"RENAMED"));
        Require(!store.Save(values) && JsonFiles(directory).size() == 2, "A change of letter case keeps one file.");
        values.Remove(first);
        Require(created(values.Create(L"New")) > second && !store.Save(values), "Deletion keeps other collections and never reuses ids.");
        Require(JsonFiles(directory) == std::vector<std::wstring>{L"Favorites 🎵.json", L"New.json"} &&
                Read(pattern) == "chart bytes must remain untouched", "Deleting removes the file; charts are never rewritten.");

        values = store.Values();
        const auto valid = Read(directory / L"Favorites 🎵.json");
        values.nextId = 0;
        Require(store.Save(values).has_value() && Read(directory / L"Favorites 🎵.json") == valid, "An invalid candidate writes nothing.");
        values = store.Values();
        static_cast<void>(values.SetMembership(second, other, false));
        HANDLE lock = CreateFileW((directory / L"Favorites 🎵.json").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        Require(lock != INVALID_HANDLE_VALUE, "Lock a collection file for the write-failure regression.");
        const bool saved = !store.Save(values);
        CloseHandle(lock);
        Require(!saved && Read(directory / L"Favorites 🎵.json") == valid, "A failed replacement keeps the collection file.");
        Require(store.Values().FindName(L"Favorites 🎵")->charts.contains(other), "After a failed save the store shows the files on disk.");

        // A file that cannot be read is reported, left alone and never written over.
        WriteTextFile(directory / L"broken.json", "{");
        Require(store.Load().has_value() && store.LoadWarning().has_value() && store.Values().folders.size() == 2,
                "An unreadable file is skipped and named; the other collections still load.");
        values = store.Values();
        static_cast<void>(values.Create(L"broken"));
        Require(!store.Save(values) && Read(directory / L"broken.json") == "{" && std::filesystem::exists(directory / L"broken (2).json"),
                "A new collection takes another file name instead of the unreadable one.");

        // Two files with one name are one collection; the next save folds them into one file.
        WriteTextFile(directory / L"copy.json", CollectionSource("NEW", ChartBytesHash("shared chart").value()));
        Require(store.Load().has_value() && store.Values().FindName(L"New")->charts.contains(ChartBytesHash("shared chart").value()),
                "A dropped-in copy with the same name joins the collection.");
        Require(!store.Save(store.Values()) && !std::filesystem::exists(directory / L"copy.json") &&
                Collection(SongFavorites::ReadCollectionFile(directory / L"New.json")).charts.size() == 1,
                "Saving keeps the joined charts in one file and removes the copy.");

        // Export and import go through the same file format; a same-named import merges.
        const auto exported = root / L"Shared.json";
        Require(!SongFavorites::WriteCollectionFile(exported, *store.Values().FindName(L"Favorites 🎵")), "A collection exports.");
        auto imported = Collection(SongFavorites::ReadCollectionFile(exported));
        Require(imported.name == L"Favorites 🎵" && imported.charts.size() == 2, "An exported collection reads back.");
        values = store.Values();
        imported.charts.emplace(ChartBytesHash("friend's chart").value(), SongCollectionChart{L"Song", L"", L"Hard"});
        const auto mergedId = Joined(values.Merge(imported));
        Require(mergedId == second && values.Find(second)->charts.size() == 3, "Importing a collection with the same name merges it.");
        imported.name = L"From a friend";
        Require(Joined(values.Merge(imported)) != second && values.FindName(L"From a friend"), "Importing a new name adds a collection.");

        // Failures come back as values, and the next good call works as if nothing had happened.
        const auto missing = SongFavorites::ReadCollectionFile(root / L"Missing.json");
        Require(std::get_if<std::string>(&missing) && std::get<std::string>(missing) == "Cannot open Missing.json.",
                "A missing collection file is reported by name.");
        WriteTextFile(root / L"Damaged.json", "{\"format\":");
        const auto damaged = SongFavorites::ReadCollectionFile(root / L"Damaged.json");
        Require(std::get_if<std::string>(&damaged) && std::get<std::string>(damaged) == InvalidCollectionFile,
                "A damaged collection file is refused with the collection-file message.");
        Require(Collection(SongFavorites::ReadCollectionFile(exported)).charts.size() == 2, "A good file still reads after them.");
        const auto before = values.folders.size();
        imported.name = L"  ";
        const auto refusedName = values.Merge(imported);
        Require(std::holds_alternative<std::string>(refusedName) && values.folders.size() == before,
                "A collection whose name the game refuses does not join and changes nothing.");
        imported.name = L"Third";
        Require(Joined(values.Merge(imported)) != second && values.folders.size() == before + 1, "A good name joins after a refused one.");
        auto unwritable = imported;
        unwritable.charts.emplace("not a hash", SongCollectionChart{});
        const auto refusedFile = root / L"Unwritable.json";
        Require(SongFavorites::WriteCollectionFile(refusedFile, unwritable) == std::string(InvalidCollectionFile) &&
                    !std::filesystem::exists(refusedFile),
                "A collection that cannot be written leaves no file.");
        Require(!SongFavorites::WriteCollectionFile(refusedFile, imported) && std::filesystem::exists(refusedFile),
                "A good collection writes after a refused one.");
        const auto stored = store.Values();
        auto invalidValues = stored;
        invalidValues.folders.front().charts.emplace("not a hash", SongCollectionChart{});
        Require(store.Save(invalidValues) == std::string(InvalidCollectionFile) && store.Values().folders.size() == stored.folders.size(),
                "Invalid collections are not saved and the stored ones stay.");
        Require(!store.Save(stored), "Saving good collections works after a refused save.");

        Require(SongFavorites::CollectionFileStem(L"a/b:c*?") == L"a_b_c__" && SongFavorites::CollectionFileStem(L"CON") == L"_CON",
                "File names avoid characters and device names Windows does not allow.");
        Require(SongFavorites::CollectionFileStem(L"Mix...") == L"Mix" && SongFavorites::CollectionFileStem(L" .") == L"Collection",
                "File names drop trailing dots and never end up empty.");

        const auto valid64 = std::string(64, 'a');
        const std::vector<std::string> invalid{
            "{", CollectionSource("A", "xyz"),
            "{\"format\":\"YOUMU collection\",\"version\":2,\"name\":\"A\",\"charts\":[]}",
            "{\"format\":\"other\",\"version\":1,\"name\":\"A\",\"charts\":[]}",
            "{\"format\":\"YOUMU collection\",\"version\":1,\"version\":1,\"name\":\"A\",\"charts\":[]}",
            "{\"format\":\"YOUMU collection\",\"version\":1,\"name\":\"A\",\"charts\":[],\"extra\":0}",
            "{\"format\":\"YOUMU collection\",\"version\":1,\"name\":\"\\uD800\",\"charts\":[]}",
            "{\"format\":\"YOUMU collection\",\"version\":1,\"name\":\"\xFF\",\"charts\":[]}",
            "{\"format\":\"YOUMU collection\",\"version\":1,\"name\":\"\",\"charts\":[]}",
            "{\"format\":\"YOUMU collection\",\"version\":1,\"name\":\"A\",\"charts\":[{\"title\":\"no hash\"}]}",
            "{\"format\":\"YOUMU collection\",\"version\":1,\"name\":\"A\",\"charts\":[],}"};
        for (const auto &source : invalid)
        {
            Require(!ReadSongCollectionJson(source), "Malformed or future-version collection files are refused.");
        }
        const auto escaped = ReadSongCollectionJson("{\"charts\":[{\"sha256\":\"" + std::string(64, 'A') +
                                                    "\"}],\"name\":\"\\uD83C\\uDFB5\\uD55C\",\"version\":1,\"format\":\"YOUMU collection\"}");
        Require(escaped && escaped->name == L"🎵한" && escaped->charts.contains(valid64),
                "Member order, surrogate pairs and upper-case hashes are accepted.");
        Require(ReadSongCollectionJson("\xEF\xBB\xBF" + CollectionSource("A", valid64)).has_value(), "A UTF-8 byte order mark is skipped.");
    }

    void TestSongFavoritesMigration()
    {
        const TemporaryDirectory fixture("collections-migration");
        const auto &root = fixture.Path();
        const auto directory = root / L"Collections", legacy = root / L"favorites.json";
        const auto chartA = root / L"Songs/A 한글.ymp", chartB = root / L"Songs/B.ymp";
        WriteTextFile(chartA, "chart A");
        WriteTextFile(chartB, "chart B");
        const auto key = [](const std::filesystem::path &path)
        {
            auto text = utf8::GenericPathToUtf8Lossy(std::filesystem::absolute(path).lexically_normal());
            std::ranges::transform(text, text.begin(), [](char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch; });
            return text;
        };
        const auto source = "{\"version\":1,\"nextId\":4,\"folders\":["
                            "{\"id\":1,\"name\":\"Practice\",\"patterns\":[\"" + key(chartA) + "\",\"" + key(root / L"Songs/gone.ymp") + "\"]},"
                            "{\"id\":3,\"name\":\"\\uD55C\\uAE00\",\"patterns\":[\"" + key(chartB) + "\"]}]}";
        WriteTextFile(legacy, source);
        // A collection already in the folder with the same name (another letter case) takes the old folder's charts.
        WriteTextFile(directory / L"mine.json", CollectionSource("practice", ChartBytesHash("chart C").value()));
        SongFavorites store(directory, legacy);
        Require(!store.Load(), "favorites.json moves into the collections folder.");
        const auto *practice = store.Values().FindName(L"Practice");
        Require(practice && practice->charts.size() == 2 && practice->charts.contains(TryChartFileHash(chartA).value()),
                "Old favorites find their charts by file hash and join a collection of the same name.");
        const auto *korean = store.Values().FindName(L"한글");
        Require(korean && korean->charts.contains(TryChartFileHash(chartB).value()),
                "Every old folder becomes a collection.");
        Require(!std::filesystem::exists(legacy) && Read(root / L"favorites.v1.json") == source,
                "favorites.json is kept unchanged as favorites.v1.json, missing charts included.");
        Require(std::filesystem::exists(directory / L"한글.json"), "Moved folders are written as collection files.");
        Require(!store.Load() && !std::filesystem::exists(root / L"favorites.v1 (2).json") && store.Values().folders.size() == 2,
                "The move happens once.");

        WriteTextFile(legacy, "{ not json");
        Require(store.Load().has_value() && std::filesystem::exists(legacy) && store.Values().folders.size() == 2,
                "An unreadable favorites.json stays where it is and is reported.");
    }

    void TestSongFavoriteSelection()
    {
        SongSelectionState state;
        SongCatalogEntry song, other, empty;
        song.music.names = {"Angel Dream"};
        song.patterns.resize(3);
        for (std::size_t i = 0; i < 3; ++i)
        {
            song.patterns[i].patternPath = std::filesystem::path{"build"} / (std::to_string(i) + ".ymp");
            song.patterns[i].chartHash = ChartBytesHash(std::to_string(i)).value();
            song.patterns[i].noteCount = i * 100;
        }
        other.music.names = {"Other"};
        other.patterns = {song.patterns[1]};
        other.patterns[0].patternPath = "build/other.ymp";
        other.patterns[0].chartHash = ChartBytesHash("other").value();
        EditCatalog(state, [&](auto &catalog) { catalog.songs = {song, other, empty}; });
        SongFavoritesValues values;
        const auto first = std::get<std::uint64_t>(values.Create(L"Practice"));
        const auto second = std::get<std::uint64_t>(values.Create(L"Empty"));
        static_cast<void>(values.SetMembership(first, *song.patterns[0].chartHash, true));
        static_cast<void>(values.SetMembership(first, *song.patterns[2].chartHash, true));
        static_cast<void>(values.SetMembership(first, *other.patterns[0].chartHash, true));
        Require(values.NameProblem(L"practice").has_value() && values.NameProblem(L"practice", second).has_value(),
                "A name another collection has is taken, whatever its letter case.");
        Require(!values.NameProblem(L"practice", first) && !values.NameProblem(L"Free"),
                "A collection may keep its own name, and a new name is free.");
        Require(!state.SaveFavorites(values), "Seed favorite selection.");
        Require(!state.FavoriteFolder() && state.VisibleSongs().size() == 3, "All is chosen at first.");
        state.SelectFavoriteFolder(first);
        Require(state.FavoriteFolder() == first && state.VisibleSongs().size() == 2, "A chosen collection lists its songs.");
        state.SelectFavoriteFolder(std::nullopt);
        Require(!state.FavoriteFolder() && state.VisibleSongs().size() == 3, "Choosing All lists every song again.");
        state.SelectFavoriteFolder(first);
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{0, 1} &&
                    state.VisiblePatternIndices(0) == std::vector<std::size_t>{0, 2}, "Folder shows only member patterns and their songs.");
        state.MoveDifficultyFocus(1);
        Require(state.PatternIndex() == 2, "Folder navigation skips hidden original indices.");
        state.SelectPattern(1);
        Require(state.PatternIndex() == 2, "Nonmember patterns cannot be selected.");
        EditFilter(state, [&](auto &filter) { filter.notes.minimum = 150; });
        state.SetSearchText(L"angel dream");
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs() == std::vector<std::size_t>{0} &&
                    state.VisiblePatternIndices(0) == std::vector<std::size_t>{2}, "Folder, metadata search and numeric filter combine with AND.");
        state.SelectFavoriteFolder(second);
        state.RebuildVisibleSongs();
        Require(state.VisibleSongs().empty(), "Empty folder has no invented results.");
        values.Remove(second);
        Require(!state.SaveFavorites(values), "Remove selected folder.");
        state.SetFilter({});
        state.SetSearchText({});
        state.RebuildVisibleSongs();
        Require(!state.FavoriteFolder() && state.VisibleSongs().size() == 3 && state.VisiblePatternCount(0) == 3,
                "Deleting the active folder returns to All and restores songs without patterns.");
        Require(state.Catalog().songs[0].patterns.size() == 3, "Favorites never destructively trim the source catalog.");
    }
}
