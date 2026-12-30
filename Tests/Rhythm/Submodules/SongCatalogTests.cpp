#include "TestSupport.h"
#include "Catalog/ChartHash.h"
#include "Catalog/SongCatalogCacheVersion.h"
#include "Catalog/SongLayout.h"
#include "Catalog/SongsFolderStamp.h"
#include "Mode/PlayGameModeFactory.h"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>
#include <utility>
#include "../../ChartFixtures.h"
#include "Utf8/Utf8.h"

namespace tests
{
    void VerifyMetadataNoteCounts(const std::filesystem::path& songsRoot,
        const std::map<std::filesystem::path, std::size_t>& expected)
    {
        TemporaryDirectory fixture("YOUMULogicalNoteCounts");
        const auto cache = fixture.Path() / "index.bin";
        const auto cold = SongCatalog::MetadataIndex(cache, CountPlayableNotes).Load(songsRoot);
        const auto restored = SongCatalog::MetadataIndex(cache, CountPlayableNotes).Load(songsRoot);
        for (const auto* index : {&cold, &restored})
        {
            Require(index->Succeeded() && index->PatternCount() == expected.size(),
                "Cold and restored indices must retain every validated pattern.");
            for (const auto& song : index->songs)
                for (const auto& pattern : song.patterns)
                    Require(pattern.pattern.notes.empty() &&
                        pattern.noteCount == expected.at(pattern.patternPath),
                        "The disk index must preserve logical counts without retaining note bodies.");
        }
    }

    namespace
    {
        // A song folder as SongLayout places it: Music with a YMM and its audio, one chart set with a YMP and a YME.
        void WriteStampSong(const std::filesystem::path &folder)
        {
            std::filesystem::create_directories(folder / "Music");
            std::filesystem::create_directories(folder / "Chart" / "Set");
            std::ofstream(folder / "Music" / "song.ymm") << "metadata";
            std::ofstream(folder / "Music" / "song.mp3") << "audio";
            std::ofstream(folder / "Chart" / "Set" / "oni.ymp") << "pattern";
            std::ofstream(folder / "Chart" / "Set" / "oni.yme") << "effects";
        }
    } // namespace

    // The Songs folder stamp a screen compares on entry and when the window comes back: equal while nothing changed,
    // different after a song, a chart or a catalog file was removed, restored, added or rewritten.
    void TestSongsFolderStamp()
    {
        TemporaryDirectory fixture("YOUMUSongsFolderStamp");
        const auto songs = fixture.Path() / "Songs";
        WriteStampSong(songs / "A");
        WriteStampSong(songs / "B");
        const auto first = SongsFolderStamp::Take(songs);
        Require(first.EntryCount() > 0 && SongsFolderStamp::Take(songs) == first, "An untouched Songs folder keeps its stamp.");
        // Explorer removes a song folder, then restores it from the Recycle Bin.
        const auto parked = fixture.Path() / "Parked";
        std::filesystem::rename(songs / "B", parked);
        const auto removed = SongsFolderStamp::Take(songs);
        Require(removed != first && removed.EntryCount() < first.EntryCount(), "A removed song changes the stamp.");
        std::filesystem::rename(parked, songs / "B");
        const auto restored = SongsFolderStamp::Take(songs);
        Require(restored != removed && SongsFolderStamp::Take(songs) == restored,
                "A restored song changes the stamp again, and it stays.");
        // One chart deleted inside a chart set, a file rewritten in place, a new song copied in.
        std::filesystem::remove(songs / "A" / "Chart" / "Set" / "oni.ymp");
        const auto chartGone = SongsFolderStamp::Take(songs);
        Require(chartGone != restored, "A chart deleted inside its chart set changes the stamp.");
        std::ofstream(songs / "A" / "Music" / "song.ymm", std::ios::trunc) << "edited metadata, longer";
        const auto rewritten = SongsFolderStamp::Take(songs);
        Require(rewritten != chartGone, "A catalog file rewritten in place (another size) changes the stamp.");
        const auto audio = songs / "B" / "Music" / "song.mp3";
        std::filesystem::last_write_time(audio, std::filesystem::last_write_time(audio) + std::chrono::seconds{5});
        const auto touched = SongsFolderStamp::Take(songs);
        Require(touched != rewritten, "A newer write time alone changes the stamp.");
        WriteStampSong(songs / "C");
        Require(SongsFolderStamp::Take(songs) != touched, "A song copied in changes the stamp.");
        // Missing folders give empty stamps that equal each other.
        const auto missing = SongsFolderStamp::Take(fixture.Path() / "NoSongs");
        Require(missing.EntryCount() == 0 && missing == SongsFolderStamp::Take(fixture.Path() / "AlsoNoSongs"),
                "A missing Songs folder gives an empty stamp.");

        // Time: a stamp of 250 and of 500 songs (each folder listed, no file opened), warm, best of five. The time grows
        // with the song count; a few hundred songs take a few milliseconds.
        const auto timeStamp = [](const std::filesystem::path &root) {
            static_cast<void>(SongsFolderStamp::Take(root));
            auto best = std::chrono::steady_clock::duration::max();
            for (int round = 0; round < 5; ++round)
            {
                const auto start = std::chrono::steady_clock::now();
                static_cast<void>(SongsFolderStamp::Take(root));
                best = std::min(best, std::chrono::steady_clock::now() - start);
            }
            return std::chrono::duration<double, std::milli>(best).count();
        };
        const auto many = fixture.Path() / "Many";
        for (int song = 0; song < 500; ++song)
        {
            WriteStampSong(many / std::to_string(song));
            if (song == 249)
                std::filesystem::copy(many, fixture.Path() / "Half", std::filesystem::copy_options::recursive);
        }
        const double half = timeStamp(fixture.Path() / "Half"), whole = timeStamp(many);
        std::cout << "Songs folder stamp: 250 songs " << half << " ms, 500 songs " << whole << " ms.\n";
        Require(whole < 200.0, "A stamp of 500 songs stays well under a frame hitch the player notices.");
        Require(whole < half * 4.0, "Twice the songs take about twice the time, not more.");
    }

    void TestSongCatalog(const std::filesystem::path &songsRoot)
    {
        const SongCatalogLoadResult catalog = SongCatalog{CountPlayableNotes}.Load(songsRoot);
        if (!catalog.Succeeded())
        {
            for (const Diagnostic &diagnostic : catalog.diagnostics)
            {
                if (diagnostic.severity == DiagnosticSeverity::Error)
                {
                    std::cerr << utf8::PathToUtf8Lossy(diagnostic.location.file) << ':'
                              << diagnostic.location.line << ": " << diagnostic.message << '\n';
                }
            }
        }
        Require(catalog.Succeeded(), "The copied RPG song catalog must parse without errors.");
        Require(catalog.discoveredMusicFiles >= 1 &&
                    catalog.songs.size() == catalog.discoveredMusicFiles,
                "Every discovered YMM music entry must appear in SONG LIST.");
        Require(catalog.discoveredPatternFiles >= 4 &&
                    catalog.PatternCount() == catalog.discoveredPatternFiles,
                "All bundled and optional local YMP patterns must be associated with their songs.");
        TaikoMode taiko;
        std::map<std::filesystem::path, std::size_t> expectedCounts;
        bool checkedAngelDream = false;
        for (const SongCatalogEntry &song : catalog.songs)
        {
            Require(song.audioPath.empty() || std::filesystem::is_regular_file(song.audioPath),
                    "A song's audio path is empty (no background sound) or names a file.");
            const bool angelDream = song.metadataPath.filename() == "Takahashi yoko - Angel Dream Handshaking.ymm";
            if (angelDream)
            {
                constexpr std::array RequiredPatterns{"angeldream [measure test].ymp",
                                                      "angeldream [test].ymp", "angeldream.ymp",
                                                      "angeldream [all notes test].ymp"};
                for (const std::string_view required : RequiredPatterns)
                {
                    Require(
                        std::ranges::any_of(song.patterns,
                                            [required](const SongCatalogPattern &pattern) {
                                                return pattern.patternPath.filename() == required;
                                            }),
                        "The bundled AngelDream catalog must include every test pattern.");
                }
                checkedAngelDream = true;
            }
            for (const SongCatalogPattern &pattern : song.patterns)
            {
                if (angelDream)
                {
                    const std::string_view maker =
                        pattern.pattern.makers.empty() ? std::string_view{} : pattern.pattern.makers.front().name;
                    Require(pattern.effectPath.has_value() &&
                            pattern.effectPath->parent_path() == pattern.patternPath.parent_path() &&
                            pattern.effectPath->stem() == pattern.patternPath.stem(),
                            "Each AngelDream difficulty must own a YMP/YME pair in a Maker - Difficulty chart set.");
                    Require(pattern.patternPath.parent_path().filename() ==
                                SongLayout::FolderName(maker, pattern.pattern.name),
                            "Each AngelDream difficulty must own a YMP/YME pair in a Maker - Difficulty chart set.");
                }
                TemporaryDirectory saved("youmu-catalog-save");
                auto copy = pattern.pattern;
                copy.sourcePath = saved.Path() / pattern.patternPath.filename();
                EffectDocument effect;
                if (pattern.effectPath)
                    effect = ChartParser{}.ParseEffectFile(*pattern.effectPath).document;
                auto editing = MakeEditor(copy, effect);
                RequireSaved(editing.Save());
                const auto reloaded = ChartParser{}.ParsePatternFile(copy.sourcePath);
                Require(reloaded.Succeeded() &&
                            ChartEditor::WritePattern(reloaded.document) ==
                                ChartEditor::WritePattern(editing.Pattern()),
                        "Every provided chart must save/reload without source-data loss (using a "
                        "temporary copy).");
                if (pattern.patternPath.filename() == "Rapbit - Saika [test].ymp")
                {
                    const auto timeline = MakeTimeline(pattern.pattern);
                    const RhythmTime firstChange =
                        timeline.Compile({1, Rational{1, 8}});
                    const RhythmTime secondChange =
                        timeline.Compile({1, Rational{2, 8}});
                    const RhythmTime finalChange =
                        timeline.Compile({1, Rational{18, 8}});
                    const RhythmTime nextBarline =
                        timeline.Compile({2, Rational{0, 1}});
                    Require(secondChange - firstChange == RhythmDuration{166'667} &&
                                finalChange < nextBarline,
                            "Saika's 20/8 measure must keep every BPM anchor at its absolute N/D "
                            "position.");
                }
                ModeLoadResult loaded =
                    taiko.LoadSession(pattern.patternPath, pattern.effectPath);
                Require(loaded.Succeeded() && loaded.session->Gear().LaneCount() == 1,
                        "Every copied Taiko pattern must create one playable Lane.");
                const auto count = loaded.session->PlayableNoteCount();
                Require(pattern.noteCount == count,
                    "Catalog counts must equal actual logical note objects, including long notes.");
                expectedCounts.emplace(pattern.patternPath, count);
            }
        }
        VerifyMetadataNoteCounts(songsRoot, expectedCounts);
        Require(checkedAngelDream, "The catalog test must exercise the bundled AngelDream song.");
        std::cout << "Catalog verified: " << catalog.songs.size() << " songs, "
                  << catalog.PatternCount() << " patterns.\n";
    }

    void TestSongCatalogIsolatesInvalidFiles()
    {
        TemporaryDirectory fixture("YOUMUCatalogValidation");
        const std::filesystem::path valid = fixture.Path() / "Valid";
        const std::string chart = "Pattern Name: Valid\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n";
        WriteTextFile(valid / "Music/valid.ymm", "Version: 1\nFile: valid.mp3\nMusic Name 1: Valid\n");
        WriteTextFile(valid / "Music/valid.mp3", "audio-placeholder");
        // A leftover reference line from the old layout is an unknown field, not a link.
        WriteTextFile(valid / "Chart/Set/valid.ymp", "Version: 1\nMusic metadata: Music/other.ymm\n" + chart);
        WriteTextFile(valid / "Chart/Set/invalid.ymp", "Version: nope\n" + chart);
        WriteTextFile(valid / "Chart/loose.ymp", "Version: 1\n" + chart);
        WriteTextFile(fixture.Path() / "Invalid/Music/invalid.ymm", "Version: nope\nMusic Name 1: Invalid\n");
        WriteTextFile(fixture.Path() / "Invalid/Chart/Set/orphan.ymp", "Version: 1\n" + chart);
        WriteTextFile(fixture.Path() / "Double/Music/a.ymm", "Version: 1\nFile: a.mp3\nMusic Name 1: A\n");
        WriteTextFile(fixture.Path() / "Double/Music/b.ymm", "Version: 1\nFile: a.mp3\nMusic Name 1: B\n");
        WriteTextFile(fixture.Path() / "Double/Music/a.mp3", "audio-placeholder");
        WriteTextFile(fixture.Path() / "Empty/Chart/Set/orphan.ymp", "Version: 1\n" + chart);
        WriteTextFile(fixture.Path() / "Patterns/old/old.ymp", "Version: 1\nMusic metadata: Music/valid.ymm\n" + chart);
        WriteTextFile(fixture.Path() / "loose.ymm", "Version: 1\nFile: valid.mp3\nMusic Name 1: Loose\n");

        const SongCatalogLoadResult catalog = SongCatalog{CountPlayableNotes}.Load(fixture.Path());
        Require(!catalog.Succeeded() && catalog.discoveredMusicFiles == 4 &&
                    catalog.discoveredPatternFiles == 4,
                "Catalog discovery must retain diagnostics and source counts for invalid files.");
        Require(catalog.songs.size() == 1 && catalog.PatternCount() == 1 &&
                    catalog.songs.front().patterns.front().patternPath == valid / "Chart/Set/valid.ymp",
                "Invalid YMM/YMP files must be isolated from otherwise playable catalog entries "
                "(songs=" +
                    std::to_string(catalog.songs.size()) +
                    ", patterns=" + std::to_string(catalog.PatternCount()) + ").");
        const auto reported = [&catalog](DiagnosticSeverity severity, const std::filesystem::path &file,
                                         std::string_view text)
        {
            return std::ranges::any_of(catalog.diagnostics, [&](const Diagnostic &diagnostic) {
                return diagnostic.severity == severity && diagnostic.location.file == file &&
                       diagnostic.message.find(text) != std::string::npos;
            });
        };
        Require(reported(DiagnosticSeverity::Error, fixture.Path() / "Double/Music", "more than one YMM") &&
                    reported(DiagnosticSeverity::Error, fixture.Path() / "Empty/Music", "needs one YMM"),
                "A song folder must hold exactly one YMM in its Music folder.");
        Require(reported(DiagnosticSeverity::Warning, fixture.Path() / "Patterns", "not a song folder") &&
                    reported(DiagnosticSeverity::Warning, valid / "Chart/loose.ymp", "outside a chart set folder") &&
                    reported(DiagnosticSeverity::Warning, valid / "Chart/Set/valid.ymp", "Unknown pattern field"),
                "Files outside the song folder layout are skipped with a warning, never joined by reference.");
    }

    // A file of another format version leaves the list with an error that names the version: a YMM takes its song, a YMP
    // or its YME takes the pattern. The disk index keeps the error, and the version put right brings the file back.
    void TestSongCatalogFormatVersions()
    {
        TemporaryDirectory fixture("YOUMUCatalogVersions");
        const auto root = fixture.Path() / "Songs";
        const auto set = root / "Song/Chart/Set";
        const auto newerMusic = root / "Newer/Music/song.ymm";
        const auto newerPattern = set / "newer.ymp", newerEffect = set / "newer.yme";
        const std::string chart = "Mode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n";
        WriteTextFile(root / "Song/Music/song.ymm", "Version: 1\nMusic Name 1: Song\n");
        WriteTextFile(set / "good.ymp", chart);
        WriteTextFile(newerPattern, "Version: 2\n" + chart);
        WriteTextFile(set / "effect.ymp", "Version: 1\nEffect file: newer.yme\n" + chart);
        WriteTextFile(newerEffect, "Version: 2\n");
        WriteTextFile(newerMusic, "Version: 2\nMusic Name 1: Newer\n");
        WriteTextFile(root / "Newer/Chart/Set/chart.ymp", "Version: 1\n" + chart);

        const auto load = [&] {
            return SongCatalog::MetadataIndex(fixture.Path() / "index.bin", CountPlayableNotes).Load(root);
        };
        for (const char *pass : {"the first scan", "the disk index"})
        {
            const auto catalog = load();
            Require(catalog.songs.size() == 1 && catalog.PatternCount() == 1 &&
                        catalog.songs.front().patterns.front().patternPath == set / "good.ymp",
                    std::string("Only the files of this version are listed by ") + pass);
            const auto reported = [&](const std::filesystem::path &file, const std::string &format) {
                return std::ranges::any_of(catalog.diagnostics, [&](const Diagnostic &diagnostic) {
                    return diagnostic.severity == DiagnosticSeverity::Error && diagnostic.location.file == file &&
                           diagnostic.message == format + " format version 2 is not supported; this game reads version 1.";
                });
            };
            Require(reported(newerMusic, "YMM") && reported(newerPattern, "YMP") && reported(newerEffect, "YME"),
                    std::string("Each refused file names its version in ") + pass);
        }
        const auto rewrite = [](const std::filesystem::path &file, const std::string &text) {
            const auto before = std::filesystem::last_write_time(file);
            WriteTextFile(file, text);
            std::filesystem::last_write_time(file, before + std::chrono::seconds{2});
        };
        rewrite(newerMusic, "Version: 1\nMusic Name 1: Newer\n");
        rewrite(newerPattern, "Version: 1\n" + chart);
        rewrite(newerEffect, "Version: 1\n");
        const auto fixed = load();
        Require(fixed.Succeeded() && fixed.songs.size() == 2 && fixed.PatternCount() == 4,
                "Files of this version come back to the list.");
    }

    void TestSongLayout()
    {
        const std::filesystem::path song = std::filesystem::path("Songs") / "Artist - Title";
        Require(SongLayout::SongFolderOfPattern(song / "Chart/Maker - Oni/a.ymp") == song &&
                SongLayout::SongFolderOfPattern(song / "chart/Maker - Oni/a.ymp") == song &&
                !SongLayout::SongFolderOfPattern(song / "Patterns/Maker - Oni/a.ymp"),
                "A pattern belongs to the song folder two levels above its chart set folder.");
        Require(!SongLayout::SongFolderOfPattern(song / "Chart/a.ymp") && !SongLayout::SongFolderOfPattern({}),
                "A pattern belongs to the song folder two levels above its chart set folder.");
        Require(SongLayout::SongFolderOfMusic(song / "Music/a.ymm") == song &&
                    !SongLayout::SongFolderOfMusic(song / "a.ymm"),
                "A YMM belongs to the song folder that holds its Music folder.");
        Require(SongLayout::BackgroundPathOfPattern(song / "Chart/Set/a.ymp", "bg1.png") == song / "BG/bg1.png" &&
                    !SongLayout::BackgroundPathOfPattern(song / "Chart/Set/a.ymp", {}) &&
                    !SongLayout::BackgroundPathOfPattern("a.ymp", "bg1.png"),
                "Backgrounds resolve inside the song folder's BG folder.");
        Require(!SongLayout::BackgroundPath(std::nullopt, "bg1.png"), "Outside a song folder there is no background.");
        Require(SongLayout::FolderName("Konpaku Sariel", "Dream") == "Konpaku Sariel - Dream" &&
                SongLayout::FolderName("", " Oni ") == "Unknown - Oni" &&
                SongLayout::FolderName("A/B", "C:D?.") == "A_B - C_D_",
                "Folder names join the first two labels and replace characters a filename cannot hold.");
        // Windows opens a device in place of a file of these names, in any case, also with anything after a dot.
        for (const auto &[text, name] : {std::pair{"NUL", "NUL_"}, {"nul", "nul_"}, {"Con. Brio", "Con_. Brio"},
                                         {"aux .x", "aux_ .x"}, {"COM1", "COM1_"}, {"lpt9.a.b", "lpt9_.a.b"},
                                         {"COM0", "COM0"}, {"COM10", "COM10"}, {"Contra", "Contra"}, {"A. CON", "A. CON"},
                                         {"CON Brio", "CON Brio"}, {"", "Unknown"}})
            Require(SongLayout::FileNamePart(text) == name, "A filename must not be a Windows device's.");
        Require(SongLayout::FolderName("Con", "Oni") == "Con - Oni" &&
                    SongLayout::FolderName("Con. Brio", "Oni") == "Con_. Brio - Oni",
                "Only a folder name that starts a device's is changed.");
        Require(SongLayout::FolderName("\xEC\x95\x84", "\xEA\xB3\xA1") == std::filesystem::path(L"\uC544 - \uACE1"),
                "Folder names join the first two labels and replace characters a filename cannot hold.");

        TemporaryDirectory fixture("YOUMUSongLayout");
        const auto folder = fixture.Path() / "Song";
        using Metadata = SongLayout::Metadata;
        const Metadata missing{SongLayout::MetadataProblem::Missing};
        Require(SongLayout::FindMusicMetadata(folder) == missing && SongLayout::FindMusicMetadata({}) == missing &&
                    SongLayout::FindMusicMetadataOfPattern("a.ymp") == missing,
                "A folder without a Music folder has no YMM.");
        WriteTextFile(folder / "Music/audio.mp3", "audio-placeholder");
        WriteTextFile(folder / "Music/Nested/other.ymm", "Version: 1\n");
        Require(SongLayout::FindMusicMetadata(folder) == missing,
                "Only a YMM directly inside Music counts.");
        WriteTextFile(folder / "Music/Song.YMM", "Version: 1\n");
        const auto found = SongLayout::FindMusicMetadataOfPattern(folder / "Chart/Set/a.ymp");
        Require(found == Metadata{folder / "Music" / "Song.YMM"},
                "A pattern finds its song's YMM from its own path.");
        WriteTextFile(folder / "Music/second.ymm", "Version: 1\n");
        Require(SongLayout::FindMusicMetadata(folder) == Metadata{SongLayout::MetadataProblem::Multiple},
                "Two YMM files make the song ambiguous.");
    }
    // The background sound is optional: a song without one stays in the list with everything else it has.
    void TestSongCatalogWithoutAudio()
    {
        TemporaryDirectory fixture("YOUMUCatalogWithoutAudio");
        const auto root = fixture.Path() / "Songs";
        const auto cache = fixture.Path() / "Cache" / "index.bin";
        const std::string chart = "Version: 1\nPattern Name: Oni\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n";
        const auto song = [&](const std::string &name, const std::string &fileLine) {
            WriteTextFile(root / name / "Music/song.ymm", "Version: 1\n" + fileLine + "Music Name 1: " + name + "\n");
            WriteTextFile(root / name / "Chart/Set/oni.ymp", chart);
        };
        song("NoLine", "");
        song("EmptyLine", "File: \n");
        song("Missing", "File: gone.mp3\n");
        song("Folder", "File: folder.mp3\n");
        std::filesystem::create_directories(root / "Folder/Music/folder.mp3");
        song("Sounding", "File: song.mp3\n");
        WriteTextFile(root / "Sounding/Music/song.mp3", "audio-placeholder");
        const auto verify = [&](const SongCatalogLoadResult &catalog) {
            Require(catalog.Succeeded() && catalog.songs.size() == 5 && catalog.PatternCount() == 5,
                    "A song without a background sound stays in the list and is no error.");
            for (const auto &entry : catalog.songs)
                Require(entry.audioPath.empty() == (entry.music.names.front() != "Sounding"),
                        "Only a file that is there becomes the song's background sound.");
            const auto isSoundWarning = [](const Diagnostic &diagnostic) {
                return diagnostic.severity == DiagnosticSeverity::Warning &&
                       diagnostic.message.find("no background sound") != std::string::npos;
            };
            const auto warned = [&](const std::filesystem::path &file) {
                return std::ranges::count_if(catalog.diagnostics, [&](const Diagnostic &diagnostic) {
                    return diagnostic.location.file == file && isSoundWarning(diagnostic);
                });
            };
            Require(warned(root / "Missing/Music/gone.mp3") == 1 && warned(root / "Folder/Music/folder.mp3") == 1,
                    "A named file that is not there is a warning.");
            Require(std::ranges::count_if(catalog.diagnostics, isSoundWarning) == 2,
                    "A song that names no file is not warned about.");
        };
        const auto load = [&] {
            const SongCatalog::PatternNoteCounter countNotes =
                [](const PatternDocument &pattern, const EffectDocument &effects, std::stop_token stop) {
                    return CountPlayableNotes(pattern, effects, stop);
                };
            return SongCatalog::MetadataIndex(cache, countNotes).Load(root);
        };
        verify(load());
        verify(load()); // Restored from the disk index.

        // The file can come and go without the YMM changing; the list follows it each time.
        const auto gone = root / "Missing/Music/gone.mp3";
        const auto missingSong = [&] {
            const auto catalog = load();
            return std::ranges::find_if(catalog.songs, [](const auto &entry) {
                       return entry.music.names.front() == "Missing";
                   })->audioPath;
        };
        WriteTextFile(gone, "audio-placeholder");
        Require(missingSong() == gone, "A background sound added later joins its song.");
        std::filesystem::remove(gone);
        Require(missingSong().empty(), "A background sound removed later leaves its song.");
    }

    // Song filter Length: the span from the first note to the last note entry, kept in the list index.
    void TestSongCatalogChartLength()
    {
        TemporaryDirectory fixture("YOUMUChartLength");
        const auto root = fixture.Path() / "Songs";
        const auto cache = fixture.Path() / "Cache" / "index.bin";
        const auto set = root / "Song/Chart/Set";
        WriteTextFile(root / "Song/Music/song.ymm", "Version: 1\nFile: song.mp3\nMusic Name 1: Title\n");
        WriteTextFile(root / "Song/Music/song.mp3", "audio-placeholder");
        WriteTextFile(set / "long.ymp", "Version: 1\nPattern Name: Long\nMode: Taiko\n"
                                        "Base BPM: 120\n[Pattern]\n1/4,1,0\n--\n2/4,1,0\n");
        WriteTextFile(set / "empty.ymp", "Version: 1\nPattern Name: Empty\nMode: Taiko\n"
                                         "Base BPM: 120\n[Pattern]\n");
        WriteTextFile(set / "early.ymp", "Version: 1\nPattern Name: Early\nMode: Taiko\n"
                                         "Pattern Offset: -5000\nBase BPM: 120\n[Pattern]\n1/4,1,0\n");
        const auto lengths = [](const SongCatalogLoadResult &result)
        {
            std::map<std::string, std::optional<double>> found;
            for (const auto &entry : result.songs.front().patterns)
                found[entry.pattern.name] = entry.chartLengthSeconds;
            return found;
        };
        const auto ends = [](const SongCatalogLoadResult &result)
        {
            std::map<std::string, std::optional<double>> found;
            for (const auto &entry : result.songs.front().patterns)
                found[entry.pattern.name] = entry.chartEndSeconds;
            return found;
        };
        const SongCatalog::PatternNoteCounter countNotes = [](const PatternDocument &pattern, const EffectDocument &effects,
                                                              std::stop_token stop) { return CountPlayableNotes(pattern, effects, stop); };
        const auto load = [&] { return SongCatalog::MetadataIndex(cache, countNotes).Load(root); };
        const auto catalog = load();
        const auto first = lengths(catalog);
        // 4/4 at 120 BPM: a quarter is 0.5 s, so beat 2 of measure 1 to beat 3 of measure 2 is 2.5 s.
        Require(first.size() == 3 && first.at("Long") && std::abs(*first.at("Long") - 2.5) < 1e-9,
                "Chart length spans the notes; a pattern without notes has no length.");
        Require(!first.at("Empty"), "Chart length spans the notes; a pattern without notes has no length.");
        // The song's length is where its last note is, from timer 0: 4 quarters + 2 quarters.
        const auto firstEnds = ends(catalog);
        Require(firstEnds.at("Long") && std::abs(*firstEnds.at("Long") - 3.0) < 1e-9 && !firstEnds.at("Empty"),
                "The song length is the last note's time; a pattern without notes has none.");
        Require(firstEnds.at("Early") && *firstEnds.at("Early") == 0.0,
                "A chart that ends before timer 0 has length zero, never a negative one.");
        const auto restored = load();
        Require(lengths(restored) == first && ends(restored) == firstEnds,
                "The disk index restores chart lengths and ends.");
    }

    // The list index keeps each pattern's Preview Time, and its absence.
    void TestSongCatalogPreviewTime()
    {
        TemporaryDirectory fixture("YOUMUPreviewTime");
        const auto root = fixture.Path() / "Songs";
        const auto cache = fixture.Path() / "Cache" / "index.bin";
        const auto set = root / "Song/Chart/Set";
        WriteTextFile(root / "Song/Music/song.ymm", "Version: 1\nFile: song.mp3\nMusic Name 1: Title\n");
        WriteTextFile(root / "Song/Music/song.mp3", "audio-placeholder");
        WriteTextFile(set / "preview.ymp", "Version: 1\nPattern Name: Preview\nMode: Taiko\nPreview Time: 61234\n"
                                           "Base BPM: 120\n[Pattern]\n1/4,1,0\n");
        WriteTextFile(set / "plain.ymp", "Version: 1\nPattern Name: Plain\nMode: Taiko\n"
                                         "Base BPM: 120\n[Pattern]\n1/4,1,0\n");
        const auto previews = [](const SongCatalogLoadResult &result)
        {
            std::map<std::string, std::optional<std::int64_t>> found;
            for (const auto &entry : result.songs.front().patterns)
                found[entry.pattern.name] = entry.pattern.previewMilliseconds;
            return found;
        };
        const auto load = [&] { return SongCatalog::MetadataIndex(cache, CountPlayableNotes).Load(root); };
        const auto cold = previews(load());
        Require(cold.size() == 2 && cold.at("Preview") == 61234 && !cold.at("Plain"),
                "The catalog lists each pattern's Preview Time.");
        Require(previews(load()) == cold, "The disk index restores Preview Time and its absence.");
    }

    void TestSongCatalogIndex()
    {
        TemporaryDirectory fixture("YOUMUIndex");
        const auto root = fixture.Path() / L"Songs-한글";
        const auto cache = fixture.Path() / "Cache" / "index.bin";
        const auto song = root / L"\uACE1 \uD3F4\uB354";
        const auto pattern = song / "Chart/Set/valid.ymp", effect = song / "Chart/Set/valid.yme";
        WriteTextFile(song / "Music/valid.ymm", "Version: 1\nFile: valid.mp3\nMusic Name 1: Title\n");
        WriteTextFile(song / "Music/valid.mp3", "audio-placeholder");
        WriteTextFile(effect, "Version: 1\n");
        std::string source = "Version: 1\nEffect file: valid.yme\n"
            "Romanized Pattern Maker: R\nPattern Maker 1: A\nPattern Maker 2: B\nRomanized Pattern Maker 2: S\n"
            "BG: sky.png\nPattern Name: Valid\nMode: Taiko\nBase BPM: 120\nJudgeLevel: 40.37\n[Time Signature]\n1/4,#bpm 250\n1/4,#bpm 180\n[Pattern]\n0/1,1,0\n";
        WriteTextFile(pattern, source);
        std::size_t countCalculations{};
        const SongCatalog::PatternNoteCounter countNotes = [&](const PatternDocument& pattern,
            const EffectDocument& effects, std::stop_token stop)
        {
            ++countCalculations;
            return CountPlayableNotes(pattern, effects, stop);
        };
        const auto load = [&] { return SongCatalog::MetadataIndex(cache, countNotes).Load(root); };
        const auto first = load();
        Require(first.Succeeded() && first.PatternCount() == 1 &&
                first.songs.front().patterns.front().pattern.notes.empty(),
                "The metadata index must preserve list metadata and counts without retaining note bodies.");
        Require(first.songs.front().patterns.front().noteCount == 1 &&
                first.songs.front().patterns.front().bpmRange == std::pair{120.0, 180.0} &&
                first.songs.front().patterns.front().pattern.judgementLevel == JudgeLevel{40.37},
                "The metadata index must preserve list metadata and counts without retaining note bodies.");
        Require(std::filesystem::file_size(cache) > 24, "The index must be persisted outside source songs.");
        auto unsupported = ChartParser{}.ParsePatternFile(pattern).document;
        unsupported.mode = "UnsupportedRegressionMode";
        Require(!CountPlayableNotes(unsupported),
            "Unsupported modes must not publish a fabricated logical note count.");
        const auto savedAt = std::filesystem::last_write_time(cache);
        const auto restored = load();
        Require(restored.PatternCount() == 1 &&
                restored.songs.front().patterns.front().bpmRange == std::pair{120.0, 180.0} &&
                restored.songs.front().patterns.front().pattern.judgementLevel == JudgeLevel{40.37},
                "A new catalog instance must reuse the disk index without rewriting it.");
        Require(std::filesystem::last_write_time(cache) == savedAt,
                "A new catalog instance must reuse the disk index without rewriting it.");
        for (const auto *catalog : {&first, &restored})
            Require(catalog->songs.front().folder == song && catalog->songs.front().songsRoot == root &&
                        catalog->songs.front().patterns.front().backgroundPath == song / "BG/sky.png",
                    "The list says where the song folder and the background are, read or from the index.");
        const std::vector<PatternMaker> makers{{"A", "R"}, {"B", "S"}};
        Require(first.songs.front().patterns.front().pattern.makers == makers &&
                restored.songs.front().patterns.front().pattern.makers == makers,
                "The index keeps every maker with their romanized name.");
        std::ifstream read(pattern, std::ios::binary);
        Require(std::string(std::istreambuf_iterator<char>(read), {}) == source,
                "Reading a chart in the old line order leaves its file as it is.");
        read.close();
        // Collections find charts by the SHA-256 of the pattern file; the index keeps it.
        Require(ChartBytesHash("abc").value() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
                "Chart hashes are SHA-256 in lowercase hex.");
        Require(first.songs.front().patterns.front().chartHash == TryChartFileHash(pattern) &&
                restored.songs.front().patterns.front().chartHash == ChartBytesHash(source).value(),
                "A pattern carries its file hash, also when it comes from the disk index.");
        const auto readVersion = [&](std::streamoff offset)
        {
            std::ifstream file(cache, std::ios::binary);
            file.seekg(offset);
            std::uint32_t value{};
            file.read(reinterpret_cast<char *>(&value), sizeof(value));
            return value;
        };

        const auto beforeEffectChange = countCalculations;
        const auto oldEffectTime = std::filesystem::last_write_time(effect);
        WriteTextFile(effect, "Version: 1\n\n");
        std::filesystem::last_write_time(effect, oldEffectTime + std::chrono::seconds{2});
        Require(load().songs.front().patterns.front().noteCount == 1 &&
            countCalculations == beforeEffectChange + 1,
            "A changed YME must invalidate the logical note count even when the YMP is unchanged.");

        const auto beforeEdit = std::filesystem::last_write_time(pattern);
        source.replace(source.find("Pattern Name: Valid"), 19, "Pattern Name: Other");
        WriteTextFile(pattern, source);
        std::filesystem::last_write_time(pattern, beforeEdit + std::chrono::seconds{2});
        const auto edited = load();
        Require(edited.songs.front().patterns.front().pattern.name == "Other",
            "Same-size source edits must invalidate cached metadata by modification time.");
        Require(edited.songs.front().patterns.front().chartHash == ChartBytesHash(source).value(),
            "An edited chart gets the hash of its new bytes.");
        {
            std::fstream file(cache, std::ios::binary | std::ios::in | std::ios::out);
            file.seekp(12); // Parser revision, independent of the payload checksum.
            const std::uint32_t obsolete = 0;
            file.write(reinterpret_cast<const char *>(&obsolete), sizeof(obsolete));
        }
        Require(load().PatternCount() == 1 && readVersion(12) == SongCatalogParserRevision,
            "An obsolete parser revision must rebuild from source and replace the obsolete header.");
        {
            std::fstream file(cache, std::ios::binary | std::ios::in | std::ios::out);
            file.seekp(8);
            const std::uint32_t obsolete = 0;
            file.write(reinterpret_cast<const char *>(&obsolete), sizeof(obsolete));
        }
        Require(load().PatternCount() == 1 && readVersion(8) == SongCatalogCacheSchema,
            "An obsolete cache storage schema must be disposable independently of parser revisions.");
        WriteTextFile(cache, "damaged cache");
        Require(load().PatternCount() == 1 && std::filesystem::file_size(cache) > 24,
            "A truncated cache must be rebuilt without losing playable songs.");
        {
            std::fstream file(cache, std::ios::binary | std::ios::in | std::ios::out);
            file.seekp(24);
            file.put('!');
        }
        Require(load().PatternCount() == 1, "A checksum mismatch must rebuild the disk cache.");
        const auto directoryTarget = fixture.Path() / "CacheDirectory";
        std::filesystem::create_directory(directoryTarget);
        Require(SongCatalog::MetadataIndex(directoryTarget, CountPlayableNotes).Load(root).PatternCount() == 1 &&
            std::filesystem::is_directory(directoryTarget),
            "An unusable cache path must preserve both source loading and an existing directory.");
        {
            // Without an index file the catalog still reads the songs, scan after scan, and writes nothing.
            auto memoryOnly = SongCatalog::MetadataIndex(std::nullopt, CountPlayableNotes);
            Require(memoryOnly.Load(root).PatternCount() == 1 && memoryOnly.Load(root).PatternCount() == 1,
                    "A catalog without an index file reads the songs on every scan.");
        }
        WriteTextFile(effect, "Version: invalid\n");
        const auto invalid = load();
        Require(invalid.PatternCount() == 0 && !invalid.Succeeded(),
            "A changed invalid YME must invalidate the cached pattern's availability.");
        Require(load().diagnostics.size() == invalid.diagnostics.size(),
            "Cached parser errors must survive a process-style catalog restart.");
        std::filesystem::remove(pattern);
        Require(load().discoveredPatternFiles == 0 && load().PatternCount() == 0,
            "Deleted patterns must disappear from a persistent index.");
        Require(SongCatalog{CountPlayableNotes}.Load(root).songs.size() == 1,
            "The full-document catalog API must remain available independently of the list index.");
    }

    // A file that cannot be hashed is a value: no chart hash, or the words an import error shows.
    void TestChartFileHashFailures()
    {
        TemporaryDirectory fixture("YOUMUHashFailures");
        const auto audio = fixture.Path() / "audio.ogg";
        const auto missing = AudioFileHash(audio);
        const auto *failure = std::get_if<HashFailure>(&missing);
        Require(failure && failure->message == "Cannot open the audio file to hash it." && !TryChartFileHash(audio),
                "A missing file has no hash, and the import says why.");
        WriteTextFile(audio, "audio bytes");
        const auto present = AudioFileHash(audio);
        Require(std::holds_alternative<std::string>(present) &&
                    std::get<std::string>(present) == ChartBytesHash("audio bytes").value() &&
                    TryChartFileHash(audio) == ChartBytesHash("audio bytes").value(),
                "The same file hashes once it exists.");
    }

    // An index that passes its checksum but does not hold together is dropped: the songs come from their files and
    // the index is written again.
    void TestSongCatalogIndexDamage()
    {
        TemporaryDirectory fixture("YOUMUIndexDamage");
        const auto root = fixture.Path() / "Songs";
        const auto cache = fixture.Path() / "index.bin";
        const auto song = root / "Song";
        const auto pattern = song / "Chart/Set/valid.ymp";
        WriteTextFile(song / "Music/valid.ymm", "Version: 1\nFile: valid.mp3\nMusic Name 1: Title\n");
        WriteTextFile(song / "Music/valid.mp3", "audio-placeholder");
        WriteTextFile(pattern, "Version: 1\nPattern Name: Valid\nMode: Taiko\nBase BPM: 120\nJudgeLevel: 40.37\n"
                               "[Pattern]\n0/1,1,0\n");
        std::size_t counted{};
        const SongCatalog::PatternNoteCounter countNotes = [&](const PatternDocument &document,
                                                               const EffectDocument &effects, std::stop_token stop) {
            ++counted;
            return CountPlayableNotes(document, effects, stop);
        };
        const auto load = [&] { return SongCatalog::MetadataIndex(cache, countNotes).Load(root); };
        const auto readAll = [&cache] {
            std::ifstream file(cache, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(file), {});
        };
        // Rewrites the payload after the 24-byte header and the checksum over it, as WriteIndex does.
        constexpr std::size_t header = 24, checksumAt = 16;
        const auto damage = [&](const auto &change) {
            auto bytes = readAll();
            std::string payload = bytes.substr(header);
            change(payload);
            std::uint64_t checksum = 14695981039346656037ULL;
            for (const unsigned char byte : payload)
                checksum = (checksum ^ byte) * 1099511628211ULL;
            bytes.replace(checksumAt, sizeof(checksum), reinterpret_cast<const char *>(&checksum), sizeof(checksum));
            bytes.replace(header, std::string::npos, payload);
            std::ofstream file(cache, std::ios::binary | std::ios::trunc);
            file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        };
        const auto hash = TryChartFileHash(pattern).value();
        const auto verify = [&](const std::string &what) {
            const auto before = counted;
            const auto rebuilt = load();
            const auto &entry = rebuilt.songs.front().patterns.front();
            const bool sameEntry =
                entry.chartHash == hash && std::abs(entry.pattern.judgementLevel.Value() - 40.37) < 1e-9;
            Require(rebuilt.PatternCount() == 1 && sameEntry && counted == before + 1,
                    "A damaged index is read again from the song files: " + what);
            Require(load().PatternCount() == 1 && counted == before + 1,
                    "The index is written again after a damaged one: " + what);
        };
        Require(load().PatternCount() == 1 && counted == 1, "The first scan writes the index.");

        damage([&hash](std::string &payload) { payload[payload.find(hash)] = 'z'; });
        verify("a chart hash that is not hex");
        // The root path is the payload's first text: a 4-byte length, then its UTF-8.
        damage([](std::string &payload) { payload[4] = static_cast<char>(0xFF); });
        verify("a path that is not UTF-8");
        damage([](std::string &payload) {
            const double valid = 40.37, invalid = 0.5;
            const std::string_view from(reinterpret_cast<const char *>(&valid), sizeof(valid));
            const std::string_view to(reinterpret_cast<const char *>(&invalid), sizeof(invalid));
            payload.replace(payload.find(from), to.size(), to);
        });
        verify("a JudgeLevel outside 1..100");
        damage([](std::string &payload) { payload.resize(payload.size() - 3); });
        verify("a payload cut short under a matching checksum");

        // NTFS takes a name with an unpaired surrogate, which has no UTF-8 form: the scan still lists the songs, and
        // the index, which cannot hold that path, is not written.
        std::filesystem::remove(cache);
        WriteTextFile(song / L"Chart/Set/odd\xD800.ymp", "Version: 1\nPattern Name: Odd\nMode: Taiko\nBase BPM: 120\n"
                                                          "[Pattern]\n0/1,1,0\n");
        Require(load().PatternCount() >= 1 && !std::filesystem::exists(cache),
                "A path the index cannot hold leaves the index unwritten and the songs listed.");
    }

    // One scan opens a YME once: its note count, availability and hash are of the same bytes. The counter rewrites the
    // YME while the scan counts, so a second read in the same scan would show the new bytes.
    void TestSongCatalogReadsEffectOnce()
    {
        TemporaryDirectory fixture("YOUMUEffectOnce");
        const auto root = fixture.Path() / "Songs";
        const auto cache = fixture.Path() / "Cache" / "index.bin";
        const auto set = root / "Song/Chart/Set";
        const auto effect = set / "shared.yme";
        const std::string original = "Version: 1\n", rewritten = "Version: 1\n\n", invalid = "Version: invalid\n";
        WriteTextFile(root / "Song/Music/song.ymm", "Version: 1\nMusic Name 1: Title\n");
        WriteTextFile(set / "a.ymp", "Version: 1\nEffect file: shared.yme\nPattern Name: A\nMode: Taiko\n"
                                     "Base BPM: 120\n[Pattern]\n0/1,1,0\n");
        WriteTextFile(effect, original);
        // Each writing is newer than the last, so a scan sees it whatever the clock's step.
        auto effectTime = std::filesystem::last_write_time(effect);
        const auto writeEffect = [&](const std::string &text) {
            WriteTextFile(effect, text);
            effectTime += std::chrono::seconds{2};
            std::filesystem::last_write_time(effect, effectTime);
        };
        std::size_t counted{};
        std::optional<std::string> writeWhileCounting;
        const SongCatalog::PatternNoteCounter countNotes = [&](const PatternDocument &document,
                                                               const EffectDocument &effects, std::stop_token stop) {
            ++counted;
            if (const auto text = std::exchange(writeWhileCounting, std::nullopt))
                writeEffect(*text);
            return CountPlayableNotes(document, effects, stop);
        };
        const auto load = [&] { return SongCatalog::MetadataIndex(cache, countNotes).Load(root); };
        const auto effectHashes = [](const SongCatalogLoadResult &result) {
            std::map<std::string, std::string> hashes;
            for (const auto &pattern : result.songs.front().patterns)
                hashes[pattern.pattern.name] = pattern.effectHash.value_or("none");
            return hashes;
        };
        const auto hashOf = [](const std::string &text) { return ChartBytesHash(text).value(); };

        writeWhileCounting = rewritten;
        const auto first = load();
        Require(first.Succeeded() && counted == 1 && first.songs.front().patterns.front().noteCount == 1,
                "The first scan counts the notes once.");
        Require(effectHashes(first) == std::map<std::string, std::string>{{"A", hashOf(original)}},
                "The YME's hash is of the bytes the notes were counted with.");
        const auto second = load();
        Require(counted == 2 && effectHashes(second).at("A") == hashOf(rewritten),
                "The next scan reads the YME that was rewritten during the last one.");
        Require(ChartVersionOf(first.songs.front().patterns.front()) !=
                    ChartVersionOf(second.songs.front().patterns.front()),
                "The rewritten YME gives the pattern a new chart version.");
        Require(effectHashes(load()) == effectHashes(second) && counted == 2, "An unchanged YME is not counted again.");

        // A second pattern on the same YME, added while the index already holds the YME without its body.
        WriteTextFile(set / "b.ymp", "Version: 1\nEffect file: shared.yme\nPattern Name: B\nMode: Taiko\n"
                                     "Base BPM: 120\n[Pattern]\n0/1,1,0\n1/2,1,0\n");
        const auto shared = load();
        Require(shared.PatternCount() == 2 && counted == 3 && shared.songs.front().patterns.back().noteCount == 2,
                "Only the added pattern is counted.");
        Require(effectHashes(shared) ==
                    std::map<std::string, std::string>{{"A", hashOf(rewritten)}, {"B", hashOf(rewritten)}},
                "Patterns that share a YME have the same YME hash.");

        // The YME breaks, then is repaired: its pattern leaves and comes back with its count.
        std::filesystem::remove(set / "b.ymp");
        writeEffect(invalid);
        const auto broken = load();
        Require(broken.PatternCount() == 0 && !broken.Succeeded() && counted == 3,
                "A pattern whose YME cannot be used is not listed, and nothing is counted with it.");
        writeEffect(original);
        const auto repaired = load();
        Require(repaired.Succeeded() && repaired.PatternCount() == 1 && counted == 4,
                "A repaired YME brings its pattern back, counted again.");
        Require(repaired.songs.front().patterns.front().noteCount == 1 &&
                    effectHashes(repaired).at("A") == hashOf(original),
                "A repaired YME brings its pattern back with its count and hash.");
    }

    // The scan's time grows with the song count: without an index every file is read, with one only the folders are.
    void TestSongCatalogScale()
    {
        constexpr int Songs = 200;
        TemporaryDirectory fixture("YOUMUCatalogScale");
        const auto whole = fixture.Path() / "Whole", half = fixture.Path() / "Half";
        for (int song = 0; song < Songs; ++song)
        {
            const auto folder = whole / std::to_string(song);
            WriteTextFile(folder / "Music/song.ymm", "Version: 1\nMusic Name 1: Title " + std::to_string(song) + "\n");
            for (const std::string chart : {"a", "b"})
            {
                WriteTextFile(folder / "Chart" / chart / "chart.yme", "Version: 1\n");
                WriteTextFile(folder / "Chart" / chart / "chart.ymp",
                              "Version: 1\nEffect file: chart.yme\nPattern Name: " + chart +
                                  "\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n1/4,2,0\n");
            }
            if (song == Songs / 2 - 1)
                std::filesystem::copy(whole, half, std::filesystem::copy_options::recursive);
        }
        const auto cache = fixture.Path() / "index.bin";
        const auto time = [&cache](const std::filesystem::path &root, const bool indexed, const int songs) {
            auto best = std::chrono::steady_clock::duration::max();
            for (int round = 0; round < 4; ++round)
            {
                if (!indexed)
                    std::filesystem::remove(cache);
                const auto start = std::chrono::steady_clock::now();
                const auto result = SongCatalog::MetadataIndex(cache, CountPlayableNotes).Load(root);
                best = std::min(best, std::chrono::steady_clock::now() - start);
                Require(result.Succeeded() && result.PatternCount() == static_cast<std::size_t>(songs) * 2,
                        "Every song of the folder is listed.");
            }
            return std::chrono::duration<double, std::milli>(best).count();
        };
        const double coldHalf = time(half, false, Songs / 2), warmHalf = time(half, true, Songs / 2);
        const double cold = time(whole, false, Songs), warm = time(whole, true, Songs);
        std::cout << "Song catalog: " << Songs / 2 << " songs " << coldHalf << " ms (indexed " << warmHalf << "), " << Songs
                  << " songs " << cold << " ms (indexed " << warm << ").\n";
        Require(cold < coldHalf * 4.0 && warm < warmHalf * 4.0, "Twice the songs take about twice the time, not more.");
    }
} // namespace tests
