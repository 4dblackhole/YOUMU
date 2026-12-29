#include "App/SongFolders.h"
#include "Catalog/SongCatalog.h"
#include "GameScene/MusicSelectScene/Submodules/SongSelectionState.h"
#include "Mode/PlayGameModeFactory.h"
#include "TestCases.h"
#include "TestSupport.h"
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tests
{
    namespace
    {
        using Screen = SongFolders::Screen;
        const SongFolderPlaces Places{"C:/Game/Songs", "C:/Game"};

        // The folders' names in order, the one new songs go to in brackets.
        std::wstring Names(const SongFolders &folders)
        {
            std::wstring text;
            for (std::size_t index = 0; index < folders.All().size(); ++index)
            {
                const auto &name = folders.All()[index].name;
                text += (text.empty() ? L"" : L" ") + (index == folders.ImportIndex() ? L"[" + name + L"]" : name);
            }
            return text;
        }
        std::wstring ShownName(const SongFolders &folders, const Screen screen)
        {
            const auto shown = folders.Shown(screen);
            return shown ? folders.All()[*shown].name : L"*";
        }
        SongFolders Three()
        {
            SongFolders folders;
            Require(!folders.Add({L"osu", "D:/osu/Songs"}, Places) && !folders.Add({L"연습", "practice"}, Places),
                    "Folders with their own names and places are taken.");
            return folders;
        }
    } // namespace

    // The player's list of Songs folders: names and places stay apart, and what was chosen follows its folder.
    void TestSongFolders()
    {
        const SongFolders own;
        Require(Names(own) == L"[Songs]" && own.All()[0].path.empty() && !own.Shown(Screen::Gameplay),
                "Without a choice there is the game's own folder, and every folder is shown.");
        Require(Places.Resolve({}) == "C:/Game/Songs" && Places.Resolve("custom/../x") == std::filesystem::path("C:/Game/x").lexically_normal(),
                "An empty path is the own folder and a relative one starts at the executable.");
        const std::pair<std::filesystem::path, std::wstring> named[]{
            {"D:/Charts/Practice", L"Practice"}, {"D:/Charts/Practice/", L"Practice"}, {"E:/", L"E:"}, {{}, L"Songs"}};
        for (const auto &[path, name] : named)
            Require(SongFolders::NameFor(path) == name, "A folder starts with its own name.");
        // A cut in the middle of a character of two units (here at the 64th) drops the character.
        const std::wstring letters(SongFolders::MaximumNameLength - 1, L'a');
        const std::filesystem::path split = L"D:/" + letters + L"\U0001F941 drums";
        Require(SongFolders::NameFor(split) == letters && !SongFolders{}.Add({SongFolders::NameFor(split), split}, Places),
                "A long folder name is cut to one the list takes.");
        Require(Names(SongFolders::Of("D:/Old songs")) == L"[Old songs]", "An earlier Option.ini's folder is the only one.");

        auto folders = Three();
        Require(Names(folders) == L"[Songs] osu 연습", "New folders come last.");
        const auto before = folders;
        const struct
        {
            SongFolder folder;
            SongFolderProblem problem;
        } refused[]{
            {{L"", "D:/a"}, SongFolderProblem::NameEmpty},
            {{L" \u3000\t", "D:/a"}, SongFolderProblem::NameEmpty},
            {{L"OSU", "D:/a"}, SongFolderProblem::NameTaken},
            {{L"  osu ", "D:/a"}, SongFolderProblem::NameTaken},
            {{L"two\nlines", "D:/a"}, SongFolderProblem::NameInvalid},
            {{std::wstring(SongFolders::MaximumNameLength + 1, L'n'), "D:/a"}, SongFolderProblem::NameInvalid},
            {{L"half", L"\xD800"}, SongFolderProblem::PathInvalid},
            {{L"rooted", "/a"}, SongFolderProblem::PathInvalid},
            {{L"same", "d:/OSU/songs/"}, SongFolderProblem::PathTaken},
            {{L"inside", "D:/osu/Songs/123 pack"}, SongFolderProblem::PathTaken},
            {{L"around", "D:/osu"}, SongFolderProblem::PathTaken},
            {{L"own again", "Songs"}, SongFolderProblem::PathTaken},
        };
        for (const auto &[folder, problem] : refused)
            Require(folders.Add(folder, Places) == problem && folders == before, "A folder that cannot be taken changes nothing.");
        Require(!folders.Add({std::wstring(SongFolders::MaximumNameLength, L'n'), "D:/osu/Songs 2"}, Places),
                "The longest name and a place that only starts alike are taken.");
        folders.Remove(3);

        // A rename or a new place keeps the folder's choices; its own name in another case is no clash.
        folders.SetImport(1);
        folders.Show(Screen::Gameplay, 1);
        folders.Show(Screen::Editor, 2);
        Require(!folders.Replace(1, {L"Osu!", "D:/osu/Songs"}, Places) && Names(folders) == L"Songs [Osu!] 연습",
                "A folder is renamed in its place.");
        Require(folders.Replace(1, {L"songs", "D:/osu/Songs"}, Places) == SongFolderProblem::NameTaken &&
                    folders.Replace(1, {L"Osu!", "practice/deeper"}, Places) == SongFolderProblem::PathTaken,
                "It cannot take another folder's name or place.");
        Require(folders.Find(L"OSU!") == 1U && !folders.Find(L"osu"), "Folders are found by name in any case.");
        folders.Move(1, 1);
        Require(Names(folders) == L"Songs 연습 [Osu!]" && ShownName(folders, Screen::Gameplay) == L"Osu!" &&
                    ShownName(folders, Screen::Editor) == L"연습",
                "The choices follow a moved folder, and each screen keeps its own.");
        const auto ends = folders;
        folders.Move(2, 1);
        folders.Move(0, -1);
        Require(folders == ends, "Nothing moves past an end.");
        folders.Remove(1);
        Require(Names(folders) == L"Songs [Osu!]" && ShownName(folders, Screen::Editor) == L"*" &&
                    ShownName(folders, Screen::Gameplay) == L"Osu!",
                "A screen that showed a removed folder shows every folder; the others stay.");
        folders.Remove(1);
        Require(Names(folders) == L"[Songs]" && ShownName(folders, Screen::Gameplay) == L"*",
                "New songs go to the first folder when theirs is removed.");
        folders = SongFolders::Of("D:/Old songs");
        folders.Remove(0);
        Require(folders == SongFolders{}, "After the last one the game's own folder is back.");

        for (std::size_t index = 1; index < SongFolders::MaximumFolders; ++index)
            Require(!folders.Add({L"f" + std::to_wstring(index), "E:/f" + std::to_string(index)}, Places), "Up to the limit folders are taken.");
        Require(folders.Add({L"more", "E:/more"}, Places) == SongFolderProblem::TooMany, "Past it they are refused.");
        for (int problem = 0; problem <= static_cast<int>(SongFolderProblem::TooMany); ++problem)
            Require(!SongFolderProblemText(static_cast<SongFolderProblem>(problem)).empty(), "Every reason has its text.");
    }

    // A folder marked as osu!'s gets no new song and is not offered to the editor; there is always a folder that takes
    // them.
    void TestOsuSongFolders()
    {
        auto folders = Three();
        const auto plain = folders;
        folders.SetImport(1);
        folders.Show(Screen::Gameplay, 1);
        folders.Show(Screen::Editor, 1);
        folders.SetOsu(1, true, Places);
        Require(Names(folders) == L"[Songs] osu \uC5F0\uC2B5" && !folders.TakesNewSongs(1) && folders.TakesNewSongs(2),
                "New songs go to the first folder that takes them.");
        Require(ShownName(folders, Screen::Gameplay) == L"osu" && ShownName(folders, Screen::Editor) == L"*",
                "Only the editor stops showing it.");
        folders.SetImport(1);
        folders.Show(Screen::Editor, 1);
        Require(Names(folders).starts_with(L"[Songs]") && ShownName(folders, Screen::Editor) == L"*",
                "It cannot be chosen for either.");
        // The mark follows a move and a new name, and goes with a new place.
        folders.Move(1, 1);
        Require(!folders.TakesNewSongs(2) && !folders.Replace(2, {L"mine", "d:/OSU/songs/"}, Places) &&
                    !folders.TakesNewSongs(2),
                "The mark stays with the folder.");
        Require(!folders.Replace(2, {L"mine", "E:/other"}, Places) && folders.TakesNewSongs(2),
                "Another place has no mark.");
        folders.SetOsu(2, true, Places);
        folders.SetOsu(2, false, Places);
        Require(folders.TakesNewSongs(2), "The mark can be taken off.");

        folders = plain;
        folders.SetOsu(0, true, Places);
        Require(folders == plain, "The game's own folder is never osu!'s.");
        // The only folder: the game's own comes back under a free name.
        auto alone = SongFolders::Of("D:/osu/Songs");
        alone.SetOsu(0, true, Places);
        Require(Names(alone) == L"Songs [Songs 2]" && alone.All()[1].path.empty(),
                "The own folder is added for new songs.");
        const auto both = alone;
        alone.Remove(1);
        Require(alone == both, "The last folder that takes new songs comes back when it is removed.");
        alone.Remove(0);
        Require(Names(alone) == L"[Songs 2]", "The osu! folder itself goes.");
        auto around = SongFolders::Of("C:/Game");
        around.SetOsu(0, true, Places);
        Require(around.TakesNewSongs(0), "A folder that holds the own one is not marked: both could not be listed.");

        // A full list has no room for the own folder: its last folder for new songs keeps taking them.
        auto full = SongFolders::Of("E:/f0");
        for (std::size_t index = 1; index < SongFolders::MaximumFolders; ++index)
            Require(!full.Add({L"f" + std::to_wstring(index), "E:/f" + std::to_string(index)}, Places),
                    "Up to the limit folders are taken.");
        for (std::size_t index = 0; index < SongFolders::MaximumFolders; ++index)
            full.SetOsu(index, true, Places);
        Require(full.All().size() == SongFolders::MaximumFolders &&
                    full.ImportIndex() == SongFolders::MaximumFolders - 1 && full.TakesNewSongs(full.ImportIndex()),
                "One folder always takes new songs.");
        full.Remove(0);
        full.SetOsu(full.ImportIndex(), true, Places);
        Require(full.All().size() == SongFolders::MaximumFolders && full.ImportFolder().path.empty(),
                "With room the own one does.");
    }

    // The options row that places new songs moves their folder alone; the others keep their lines.
    void TestNewSongsFolder()
    {
        auto alone = SongFolders{};
        Require(!alone.PlaceImport("D:/Charts", Places) && alone == SongFolders::Of("D:/Charts"), "The only folder moves and takes its name there.");
        Require(!alone.PlaceImport({}, Places) && alone == SongFolders{}, "Without a path it is the game's own again.");

        auto folders = Three();
        folders.SetImport(1);
        folders.Show(Screen::Gameplay, 1);
        folders.Show(Screen::Editor, 2);
        Require(!folders.PlaceImport("E:/Charts", Places) && Names(folders) == L"Songs [osu] 연습" && folders.All()[1].path == "E:/Charts",
                "A name the player gave stays, and so do the other folders.");
        Require(ShownName(folders, Screen::Gameplay) == L"osu" && ShownName(folders, Screen::Editor) == L"연습", "So does what is shown.");
        const auto before = folders;
        Require(folders.PlaceImport("Songs/inside", Places) == SongFolderProblem::PathTaken && folders == before,
                "A place inside another folder is refused and changes nothing.");
        Require(!folders.PlaceImport({}, Places) && Names(folders) == L"[Songs] osu 연습" && folders.All() == before.All(),
                "A place another folder has makes that one the folder for new songs.");
        Require(!folders.PlaceImport("c:/game/PRACTICE/", Places) && Names(folders) == L"Songs osu [연습]" && folders.All() == before.All(),
                "However its path is written.");

        // The name of the new place is another folder's: the folder keeps the one it had.
        SongFolders named;
        Require(!named.Add({L"Charts", "D:/a"}, Places) && !named.PlaceImport("E:/charts", Places), "Its new place is taken all the same.");
        Require(Names(named) == L"[Songs] Charts" && named.All()[0].path == "E:/charts", "Two folders never get one name.");
    }

    // Songs of several folders in one list: a shown folder limits it, and folders come and go without losing the rest.
    void TestSongFolderSelection()
    {
        const auto song = [](const std::string &root, const std::string &name)
        {
            SongCatalogEntry entry;
            entry.songsRoot = root;
            entry.metadataPath = root + "/" + name + "/Music/" + name + ".ymm";
            entry.music.names = {name};
            SongCatalogPattern pattern;
            pattern.patternPath = root + "/" + name + "/Chart/x/" + name + ".ymp";
            pattern.pattern.mode = "Taiko";
            entry.patterns = {pattern};
            return entry;
        };
        const auto folder = [](std::vector<SongCatalogEntry> songs)
        {
            SongCatalogLoadResult result;
            result.songs = std::move(songs);
            result.discoveredMusicFiles = result.songs.size();
            return result;
        };
        const auto listed = [](const SongSelectionState &state)
        {
            std::string names;
            for (const auto index : state.VisibleSongs())
                names += state.Catalog().songs[index].music.names.front();
            return names;
        };
        const auto focused = [](const SongSelectionState &state)
        { return state.FocusedSong() ? state.FocusedSong()->music.names.front() : std::string{}; };

        SongCatalogLoadResult away;
        away.missingRoots = {"E:/away"};
        auto merged = MergeCatalogs({folder({song("A", "b"), song("A", "d")}), away, folder({song("B", "a"), song("B", "c")})});
        Require(merged.songs.size() == 4 && merged.discoveredMusicFiles == 4 && !merged.cancelled, "The folders become one catalog.");
        Require(merged.missingRoots == away.missingRoots, "It knows which one is away.");
        std::string order;
        for (const auto &entry : merged.songs)
            order += entry.music.names.front();
        Require(order == "abcd", "Its songs are in one order.");
        SongCatalogLoadResult stopped;
        stopped.cancelled = true;
        Require(MergeCatalogs({folder({song("A", "b")}), stopped}).cancelled, "A stopped folder stops the whole scan.");

        SongSelectionState state;
        state.SetSort(SongSelectionState::SortMode::Title);
        state.FinishCatalog(merged);
        Require(listed(state) == "abcd" && !state.SongFolder(), "Every folder's songs are listed at first.");
        state.SelectVisibleSong(1);
        state.ShowSongFolder("A");
        Require(listed(state) == "bd" && focused(state) == "b", "One folder lists its songs and keeps the focused one.");
        state.ShowSongFolder("B");
        Require(listed(state) == "ac" && focused(state) == "a", "A folder without it starts at its first song.");
        state.SetSearchText(L"b");
        Require(listed(state).empty(), "The search looks in the shown folder only.");
        state.ShowSongFolder(std::nullopt);
        Require(listed(state) == "b", "And in every folder when all are shown.");
        state.SetSearchText({});
        state.ShowSongFolder("E:/away");
        Require(listed(state).empty() && state.FocusedSong() == nullptr && state.SelectedPattern() == nullptr,
                "A folder that is away has no songs.");

        // Songs that arrive while another folder is shown are listed once theirs is.
        state.ShowSongFolder("A");
        state.SelectVisibleSong(1);
        state.MergeCatalogProgress({song("B", "e")});
        Require(listed(state) == "bd" && focused(state) == "d", "Another folder's scan does not move the list.");
        state.ShowSongFolder(std::nullopt);
        Require(listed(state) == "abcde", "Its song is there.");

        // A folder the player removed goes at once; the focus stays, or goes to the place its song had.
        state.SelectVisibleSong(3);
        state.KeepSongFolders(std::array<std::filesystem::path, 2>{"A", "C"});
        Require(listed(state) == "bd" && focused(state) == "d" && state.Catalog().missingRoots.empty(),
                "Only the songs of the folders that are left stay, with the focus.");
        state.KeepSongFolders({});
        Require(listed(state).empty() && state.FocusedSong() == nullptr, "Without a folder nothing is left.");
    }

    // One catalog per folder, as the loader scans them: each lists its own songs, and one that is away keeps its index.
    void TestSongFolderScan()
    {
        const TemporaryDirectory fixture("youmu-song-folders");
        const auto first = fixture.Path() / "First", second = fixture.Path() / "Second";
        const auto write = [](const std::filesystem::path &root, const std::string &name)
        {
            WriteTextFile(root / name / "Music" / "song.ymm", "Version: 1\nMusic Name 1: " + name + "\n");
            WriteTextFile(root / name / "Chart" / "Set" / "chart.ymp",
                          "Version: 1\nPattern Name: P\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n");
        };
        write(first, "b");
        write(second, "a");
        const auto index = fixture.Path() / "second.bin";
        const auto scan = [&]
        {
            auto one = SongCatalog::MetadataIndex(std::nullopt, CountPlayableNotes);
            auto two = SongCatalog::MetadataIndex(index, CountPlayableNotes);
            return MergeCatalogs({one.Load(first), two.Load(second)});
        };
        const auto both = scan();
        Require(both.songs.size() == 2 && both.songs[0].songsRoot == second && both.songs[1].songsRoot == first,
                "Every song knows the folder it was found in.");
        const auto written = std::filesystem::last_write_time(index);
        std::filesystem::rename(second, fixture.Path() / "Unplugged");
        const auto one = scan();
        Require(one.songs.size() == 1 && one.missingRoots == std::vector{second} && !one.diagnostics.empty(),
                "A folder that is gone is named, and the other one is listed.");
        Require(std::filesystem::exists(index) && std::filesystem::last_write_time(index) == written,
                "Its index stays as it was.");
        std::filesystem::rename(fixture.Path() / "Unplugged", second);
        Require(scan().songs.size() == 2, "Back again, its songs are listed.");
    }
} // namespace tests
