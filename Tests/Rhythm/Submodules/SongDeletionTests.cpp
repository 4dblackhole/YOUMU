#include "TestSupport.h"
#include "TestCases.h"
#include "GameFlow/SongDeletion.h"
#include <Windows.h>

namespace tests
{
    void TestSongDeletionPlan()
    {
        const TemporaryDirectory fixture("song-deletion");
        const auto root = fixture.Path() / L"Songs";
        const auto folder = root / L"Artist - Title";
        WriteTextFile(folder / L"Music/title.ymm", "Version: 1\n");
        // Set1 holds two charts that share one YME; Set2 holds a single chart with its own YME.
        for (const auto *file : {L"Chart/Set1/hard.ymp", L"Chart/Set1/oni.ymp", L"Chart/Set1/shared.yme",
                                 L"Chart/Set2/easy.ymp", L"Chart/Set2/easy.yme"})
            WriteTextFile(folder / file, "chart");
        SongCatalogEntry song;
        song.metadataPath = folder / L"Music/title.ymm";
        const auto chart = [&](const wchar_t *pattern, const wchar_t *effect) {
            SongCatalogPattern entry;
            entry.patternPath = folder / pattern;
            entry.effectPath = folder / effect;
            return entry;
        };
        song.patterns = {chart(L"Chart/Set1/hard.ymp", L"Chart/Set1/shared.yme"),
                         chart(L"Chart/Set1/oni.ymp", L"Chart/Set1/shared.yme"),
                         chart(L"Chart/Set2/easy.ymp", L"Chart/Set2/easy.yme")};

        // A plan that is refused holds why instead of the paths.
        const auto planned = [](auto plan) { return std::get<SongDeletion>(plan); };
        const auto hard = planned(PlanDifficultyDeletion(song, 0, root));
        Require(!hard.wholeSong && hard.paths == std::vector<std::filesystem::path>{folder / L"Chart/Set1/hard.ymp"},
                "A YME another chart still uses stays when one difficulty goes.");
        const auto easy = planned(PlanDifficultyDeletion(song, 2, root));
        Require(easy.paths == std::vector<std::filesystem::path>{folder / L"Chart/Set2"},
                "A chart set left empty goes as one folder.");
        Require(DeletionListing(easy, root) == L"Artist - Title/Chart/Set2/", "The listing shows paths under Songs.");
        WriteTextFile(folder / L"Chart/Set2/notes.txt", "user file");
        Require(planned(PlanDifficultyDeletion(song, 2, root)).paths.size() == 2,
                "Other files in the chart set keep the folder; only the chart's files go.");

        const auto whole = planned(PlanSongDeletion(song, root));
        Require(whole.wholeSong && whole.paths == std::vector<std::filesystem::path>{folder}, "A song goes as its folder.");
        // Letter case does not decide what is inside Songs.
        std::wstring upper = root.wstring();
        CharUpperBuffW(upper.data(), static_cast<DWORD>(upper.size()));
        Require(planned(PlanSongDeletion(song, upper)).paths.size() == 1, "Songs is compared without letter case.");

        const auto refused = [&](auto plan) { return std::holds_alternative<std::string>(plan()); };
        SongCatalogEntry outside = song;
        outside.metadataPath = fixture.Path() / L"Elsewhere/Music/title.ymm";
        Require(refused([&] { return PlanSongDeletion(outside, root); }), "A song outside Songs is never deleted.");
        SongCatalogEntry osu = song;
        osu.osu = true;
        Require(refused([&] { return PlanSongDeletion(osu, root); }) &&
                    refused([&] { return PlanDifficultyDeletion(osu, 0, root); }),
                "An osu! song's files are never deleted.");
        SongCatalogEntry rootSong = song;
        rootSong.metadataPath = root / L"Music/title.ymm";
        Require(refused([&] { return PlanSongDeletion(rootSong, root); }), "The Songs folder itself is never deleted.");
        Require(refused([&] { return PlanDifficultyDeletion(song, 3, root); }), "A missing difficulty is refused.");

        // The catalog could not read Set1's oni.ymp, so it lists hard alone: whether oni names shared.yme is not known,
        // and the YME stays.
        const std::vector<std::filesystem::path> hardAlone{folder / L"Chart/Set1/hard.ymp"};
        SongCatalogEntry unread = song;
        unread.patterns.erase(unread.patterns.begin() + 1);
        Require(planned(PlanDifficultyDeletion(unread, 0, root)).paths == hardAlone,
                "A YME stays when a chart file the catalog did not read sits in the same folder.");
        std::filesystem::rename(folder / L"Chart/Set1/oni.ymp", folder / L"Chart/Set1/ONI.YMP");
        Require(planned(PlanDifficultyDeletion(unread, 0, root)).paths == hardAlone,
                "Letter case of the extension does not decide what is a chart file.");
        // A folder is no chart file, whatever its name: the YME goes with its last chart, and the folder keeps the
        // chart set.
        std::filesystem::remove(folder / L"Chart/Set1/ONI.YMP");
        std::filesystem::create_directory(folder / L"Chart/Set1/notes.ymp");
        Require(planned(PlanDifficultyDeletion(unread, 0, root)).paths ==
                    std::vector<std::filesystem::path>{folder / L"Chart/Set1/hard.ymp", folder / L"Chart/Set1/shared.yme"},
                "A folder named like a chart keeps no YME.");
        std::filesystem::remove(folder / L"Chart/Set1/notes.ymp");
        Require(planned(PlanDifficultyDeletion(unread, 0, root)).paths ==
                    std::vector<std::filesystem::path>{folder / L"Chart/Set1"},
                "With no other chart file left the YME goes with its chart, as one folder.");
        // A chart the catalog did not read in another chart set says nothing about this one's YME.
        WriteTextFile(folder / L"Chart/Set2/broken.ymp", "not a chart");
        Require(planned(PlanDifficultyDeletion(unread, 0, root)).paths ==
                    std::vector<std::filesystem::path>{folder / L"Chart/Set1"},
                "Only the difficulty's own folder is looked at.");
        // A chart set folder that is not there holds no chart file, read or unread.
        SongCatalogEntry gone = song;
        gone.patterns = {chart(L"Chart/Gone/easy.ymp", L"Chart/Gone/easy.yme")};
        Require(planned(PlanDifficultyDeletion(gone, 0, root)).paths ==
                    std::vector<std::filesystem::path>{folder / L"Chart/Gone/easy.ymp", folder / L"Chart/Gone/easy.yme"},
                "A missing folder holds no unread chart.");
        Require(std::filesystem::exists(folder / L"Chart/Set1/hard.ymp"), "Planning deletes nothing.");
    }
}
