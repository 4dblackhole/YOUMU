#include "Editing/ChartEditor.h"
#include "EditorScene/Submodules/EditorPatternCreation.h"
#include "Parsing/ChartParser.h"
#include "ScopedTestFolder.h"
#include <Windows.h>
#include <fstream>
#include <iostream>
#include <optional>
#include <variant>
#include <string_view>
#include "../TestFailureReporting.h"
#include "../ChartFixtures.h"

namespace
{
    namespace fs = std::filesystem;

    void Check(bool value, const char *message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    void Write(const fs::path &path, std::string_view text)
    {
        fs::create_directories(path.parent_path());
        std::ofstream stream(path, std::ios::binary);
        stream << text;
        Check(static_cast<bool>(stream), "Fixture write failed.");
    }
    std::string Read(const fs::path &path)
    {
        std::ifstream stream(path, std::ios::binary);
        return {std::istreambuf_iterator<char>{stream}, {}};
    }
    // The created pair; a refusal fails the test with its detail.
    SongCatalogPattern Create(const fs::path &root, const SongCatalogEntry &song, const PatternDocument &draft)
    {
        auto created = TryCreate(root, song, draft);
        if (const auto *failure = std::get_if<CreationFailure>(&created))
            throw std::runtime_error("Create was refused: " + failure->detail);
        return std::get<SongCatalogPattern>(std::move(created));
    }
    std::optional<Failure> Refusal(const fs::path &root, const SongCatalogEntry &song, const PatternDocument &draft)
    {
        const auto created = TryCreate(root, song, draft);
        const auto *failure = std::get_if<CreationFailure>(&created);
        return failure ? std::optional{failure->reason} : std::nullopt;
    }
} // namespace
int main()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        const ScopedTestFolder fixture(fs::absolute("build/new-difficulty-tests"), L"run");
        const auto &root = fixture.Path();
        const auto songFolder = root / L"가수 - 음악";
        const auto music = songFolder / L"Music/음악.ymm";
        Write(music, "Version: 1\nFile: sample.wav\nMusic Name 1: Test\nArtist 1: Test\n");
        // Catalog discovery needs a file; this test does not decode audio.
        const auto sample = songFolder / L"Music/sample.wav";
        Write(sample, "fixture");
        auto parsedMusic = ChartParser{}.ParseMusicFile(music);
        Check(parsedMusic.Succeeded(), "YMM fixture must parse.");
        SongCatalogEntry song{music, sample, parsedMusic.document, {}};
        PatternDocument draft;
        draft.name = "Beginner";
        draft.makers = {PatternMaker{"Tester"}};
        draft.tags = {"new", "chart"};
        const auto created = Create(root, song, draft);
        Check(created.patternPath == songFolder / L"Chart/Tester - Beginner/음악 [Beginner].ymp",
              "A new difficulty goes into Chart/<first maker - difficulty> of the song folder.");
        Check(created.pattern.effectFile == L"음악 [Beginner].yme" &&
                  Read(created.patternPath).find("Music metadata") == std::string::npos,
              "The YMP names its sibling YME and carries no YMM reference.");
        const auto parsed = ChartParser{}.ParsePatternFile(created.patternPath);
        const auto effects = ChartParser{}.ParseEffectFile(*created.effectPath);
        Check(parsed.Succeeded() && effects.Succeeded(), "New pair must parse.");
        auto editor = MakeEditor(parsed.document, effects.document);
        Check(editor.Notes().empty() && parsed.document.timing.empty() && effects.document.commands.empty(),
              "New chart defaults and empty score.");
        Check(parsed.document.baseBpm == 120 && parsed.document.patternOffsetMilliseconds == 0 &&
              parsed.document.mode == "Taiko", "New chart defaults and empty score.");
        Check(editor.Timeline().MeasureLength(0) == Rational{1}, "New chart defaults and empty score.");
        const auto before = Read(created.patternPath);
        Check(Refusal(root, song, draft) == Failure::ExistingFolder && Read(created.patternPath) == before,
              "Never overwrite existing difficulty.");
        for (const auto &name : {"../escape", "", "x/y", "name.", " name", "x\nheader"})
        {
            draft.name = name;
            Check(Refusal(root, song, draft) == Failure::InvalidName, "Unsafe difficulty names must not create files.");
        }
        draft.name = "Invalid";
        draft.baseBpm = -1;
        Check(Refusal(root, song, draft) == Failure::InvalidMetadata, "Invalid metadata leaves no folder.");
        Check(!fs::exists(songFolder / L"Chart/Tester - Invalid"), "Invalid metadata leaves no folder.");
        draft.baseBpm = 120;
        draft.name = "Another";
        song.patterns.push_back(created);
        auto another = Create(root, song, draft);
        Check(another.patternPath.parent_path() == songFolder / L"Chart/Tester - Another",
              "Every difficulty of a song shares its Chart folder.");
        draft.makers.clear();
        draft.name = "No maker";
        Check(Create(root, song, draft).patternPath.parent_path() == songFolder / L"Chart/Unknown - No maker",
              "A chart without a maker uses Unknown in its chart set folder name.");
        const SongCatalogEntry loose{root / L"loose.ymm", sample, parsedMusic.document, {}};
        Check(Refusal(root, loose, draft).has_value(),
              "A YMM outside a song folder's Music folder cannot receive a difficulty.");
        // Metadata typed before Create, including fields the former dialog did not ask for.
        draft.name = "Metadata";
        draft.makers = {PatternMaker{"Tester", "T"}, PatternMaker{"테스터", "Teseuteo"}};
        draft.judgementLevel = 80.25;
        draft.hpLevel = 7.5;
        draft.backgroundFile = "bg.png";
        draft.backgroundOffsetX = 12;
        draft.backgroundOffsetY = -4;
        const auto described = Create(root, song, draft);
        const auto reread = ChartParser{}.ParsePatternFile(described.patternPath);
        Check(reread.Succeeded() && reread.document.judgementLevel == 80.25 && reread.document.hpLevel.Value() == 7.5,
              "Create keeps the judgement and HP levels typed before it.");
        Check(reread.document.backgroundFile == fs::path("bg.png") && reread.document.backgroundOffsetX == 12 &&
              reread.document.backgroundOffsetY == -4, "Create keeps the BG file, its offset and every maker.");
        Check(reread.document.makers == draft.makers, "Create keeps the BG file, its offset and every maker.");
        const auto catalog = SongCatalog{}.Load(root);
        Check(catalog.songs.size() == 1 && catalog.PatternCount() == 4, "New difficulties reload into the catalog.");
        Check(Read(music) == "Version: 1\nFile: sample.wav\nMusic Name 1: Test\nArtist 1: Test\n",
              "The shared YMM must remain untouched.");
        // A write the disk refuses comes back as a reason and leaves nothing; the same draft then creates its pair.
        const auto blockedSong = root / L"Blocked - Song";
        const auto blockedMusic = blockedSong / L"Music/blocked.ymm";
        Write(blockedMusic, "Version: 1\nFile: sample.wav\nMusic Name 1: Blocked\nArtist 1: Test\n");
        Write(blockedSong / L"Chart", "a file where the Chart folder goes");
        const SongCatalogEntry blocked{blockedMusic, sample, ChartParser{}.ParseMusicFile(blockedMusic).document, {}};
        draft.name = "Blocked";
        const auto refusedWrite = TryCreate(root, blocked, draft);
        const auto *writeFailure = std::get_if<CreationFailure>(&refusedWrite);
        const bool refusedForWrite = writeFailure != nullptr && writeFailure->reason == Failure::WriteFailed;
        const bool explained = refusedForWrite && !writeFailure->detail.empty();
        Check(explained && fs::is_regular_file(blockedSong / L"Chart"),
              "A refused write must return its reason and create nothing.");
        fs::remove(blockedSong / L"Chart");
        Check(fs::is_regular_file(Create(root, blocked, draft).patternPath),
              "The same draft must create its pair once the disk takes it.");
        std::cout << "Difficulty creation tests passed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
