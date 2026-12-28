#include "Catalog/ChartHash.h"
#include "TestSupport.h"
#include <Windows.h>
#include <limits>
#include "../../ChartFixtures.h"

namespace tests
{
    namespace
    {
        std::string ReadFile(const std::filesystem::path &path)
        {
            std::ifstream file(path, std::ios::binary);
            return {std::istreambuf_iterator<char>(file), {}};
        }

        class RenameLock final
        {
          public:
            explicit RenameLock(const std::filesystem::path &path)
                : handle_(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr))
            {
                Require(handle_ != INVALID_HANDLE_VALUE, "Could not lock save target for regression test.");
            }
            ~RenameLock()
            {
                CloseHandle(handle_);
            }
            RenameLock(const RenameLock &) = delete;
            RenameLock &operator=(const RenameLock &) = delete;

          private:
            HANDLE handle_;
        };
    } // namespace

    void TestChartSaveFailureRecovery()
    {
        TemporaryDirectory folder("chart-save-recovery");
        PatternDocument pattern;
        pattern.sourcePath = folder.Path() / L"한글 악보.ymp";
        auto editor = MakeEditor(pattern);
        RequireEdit(editor.AddNote({0, {}}, 1));
        RequireSaved(editor.Save());
        const auto effectPath = editor.Effects().sourcePath;
        const auto originalPattern = ReadFile(pattern.sourcePath), originalEffect = ReadFile(effectPath);
        RequireEdit(editor.AddNote({1, {}}, 2));
        // Both files have an edit, or the save would not touch the other.
        auto zones = editor.Effects();
        zones.commands = ChartParser{}.ParseEffect("[Zone]\n1,0/1,#Highlight ON\n").document.commands;
        RequireEdit(editor.Replace(editor.Pattern(), zones));
        const auto revision = editor.Revision();
        for (const auto &lockedPath : {pattern.sourcePath, effectPath})
        {
            bool rejected = false;
            {
                // A file another program holds is an expected failure: Save returns it.
                RenameLock lock(lockedPath);
                const auto refusal = editor.Save();
                rejected = refusal && refusal->message.starts_with("Could not replace the chart files: ");
            }
            Require(rejected && editor.Dirty() && editor.Revision() == revision,
                    "Failed installation must preserve dirty state and revision.");
            Require(ReadFile(pattern.sourcePath) == originalPattern && ReadFile(effectPath) == originalEffect,
                    "Failure backing up either target must restore both original files.");
            for (auto target : {pattern.sourcePath, effectPath})
            {
                target += L".editor.tmp";
                Require(!std::filesystem::exists(target), "Failed saves must remove their own staging files.");
            }
        }
        auto recovery = pattern.sourcePath;
        recovery += L".editor.tmp";
        WriteTextFile(recovery, "existing recovery data");
        bool refused = false;
        try
        {
            RequireSaved(editor.Save());
        }
        catch (const std::runtime_error &)
        {
            refused = true;
        }
        Require(refused && ReadFile(recovery) == "existing recovery data",
                "A save must preserve recovery files created before the transaction.");
        std::filesystem::remove(recovery);
        RequireSaved(editor.Save());
        Require(!editor.Dirty() && ChartParser{}.ParsePatternFile(pattern.sourcePath).document.notes.size() == 2,
                "A save must succeed after its transient failure is resolved.");
        pattern = editor.Pattern();
        pattern.effectFile = pattern.sourcePath.filename();
        RequireEdit(editor.Replace(pattern, editor.Effects()));
        const auto aliased = editor.Save();
        Require(aliased &&
                    aliased->message == "YMP, YME, YMM and their recovery files must have distinct save paths." &&
                    ChartParser{}.ParsePatternFile(pattern.sourcePath).Succeeded(),
                "YMP/YME aliasing must not overwrite the score.");
    }

    // A chart without tags reads back without tags: an empty Tags line would read back as one empty tag.
    void TestPatternWithoutTags()
    {
        TemporaryDirectory folder("chart-without-tags");
        PatternDocument pattern;
        pattern.sourcePath = folder.Path() / "untagged.ymp";
        auto editor = MakeEditor(pattern);
        RequireEdit(editor.AddNote({0, {}}, 1));
        const auto savedTags = [&editor, &pattern]
        {
            RequireSaved(editor.Save());
            const auto read = ChartParser{}.ParsePatternFile(pattern.sourcePath);
            Require(read.Succeeded() && read.document.notes.size() == 1, "The saved chart must load.");
            return read.document.tags;
        };
        const auto setTags = [&editor](std::vector<std::string> tags)
        {
            auto edited = editor.Pattern();
            edited.tags = std::move(tags);
            RequireEdit(editor.Replace(edited, editor.Effects()));
        };
        const std::vector<std::string> none, two{"one", "two"};
        Require(savedTags() == none, "A new chart without tags must read back without tags.");
        setTags(two);
        Require(savedTags() == two, "Tags must read back as written.");
        setTags(none);
        Require(savedTags() == none, "A chart whose tags were removed must read back without tags.");
        editor.Undo();
        Require(savedTags() == two, "Undo must bring the tags back into the file.");
        // The empty line of files saved before stays as its file has it.
        const auto old = ChartParser{}.ParsePattern("Tags: \n");
        Require(ChartEditor::WritePattern(old.document).find("\nTags: \n") != std::string::npos,
                "An empty Tags line that a file already has must stay.");
    }

    // A negative delay on the closed end of the last measure overwrites up to that line. With every measure in use no
    // measure starts there, so the line is the end of the last one.
    void TestDelayToLastMeasureLine()
    {
        const auto build = [](const std::int64_t measures, const double delay)
        {
            PatternDocument pattern;
            pattern.baseBpm = 120;
            pattern.timing = {{{measures - 1, {1, 1}}, TimingDirectiveType::DelayMilliseconds, delay}};
            return MakeTimeline(pattern);
        };
        // Measures of 2 s each: -5 s removes the last two and half of the one before.
        for (const auto measures : {std::int64_t{4}, MaximumMeasureCount - 1, MaximumMeasureCount})
        {
            const auto timeline = build(measures, -5'000);
            const RhythmTime end{measures * 2'000'000 - 5'000'000};
            const auto &spans = timeline.MeasureSpans();
            Require(static_cast<std::int64_t>(spans.size()) == measures, "Every measure must keep its span.");
            const auto cut = spans[spans.size() - 3], removed = spans[spans.size() - 2], last = spans.back();
            Require(cut.wholeNotes == .5L && cut.end == end, "The measure the delay reaches keeps its first half.");
            Require(removed.wholeNotes == 0 && last.wholeNotes == 0, "The measures the delay removes have no length.");
            Require(last.begin == end && last.end == end, "The last measure is where the delay moves the clock.");
            Require(removed.sourceBegin == MusicalPosition{measures, {}} &&
                        last.sourceBegin == MusicalPosition{measures, {}},
                    "A removed measure's line is shown at the chart's last line.");
        }
        // As a file: the chart loads, and its session plays the note that is left.
        std::string text = "[Metadata]\nBase BPM: 120\n[Difficulty]\nMode: Taiko\n[Time Signature]\n";
        for (std::int64_t i = 1; i < MaximumMeasureCount; ++i)
            text += "--\n";
        const auto parsed = ChartParser{}.ParsePattern(text + "1/1, #delay -5000\n[Pattern]\n0/1,1,0\n");
        Require(parsed.Succeeded() && parsed.document.notes.size() == 1,
                "A chart of 100,000 measures with a delay on its last line must load.");
        auto play = TaikoMode{}.CreateSession(parsed.document);
        Require(play.Succeeded() && play.session->Gear().Lanes().front().Notes().size() == 1,
                "A chart of 100,000 measures with a delay on its last line must play.");
    }

    // The song's YMM in the editor (EDIT-01.25, FMT-01.19): each change of its values is one edit, saved with the
    // chart as one transaction, and the file is written only while its values differ from the file's.
    void TestChartSongEdits()
    {
        TemporaryDirectory folder("chart-song-edits");
        const auto musicPath = folder.Path() / L"Music" / L"\uace1.ymm";
        const std::string mizutama = "\xE6\xB0\xB4\xE7\x8E\x89"; // U+6C34 U+7389
        const std::string original = "Version: 1\nFile: audio.mp3\nMusic Name 1: " + mizutama +
                                     "\nRomanized Music Name: Mizutama\nArtist Count: 2\nArtist Vocal: Nanahira\n"
                                     "Romanized Artist:\nArtist 2: Camellia\nTags: a,b\n";
        WriteTextFile(musicPath, original);
        const auto read = ChartParser{}.ParseMusicFile(musicPath);
        Require(read.Succeeded() && read.document.artistRoles == std::vector<std::string>{"Vocal", ""},
                "An artist key's words are its role; a number is no role.");
        PatternDocument pattern;
        pattern.sourcePath = folder.Path() / L"Chart" / L"x" / L"song [Easy].ymp";
        auto editor = MakeEditor(pattern);
        auto refusedWithout = editor.ReplaceMusic(read.document);
        Require(refusedWithout.has_value(), "A chart opened without its YMM has no song values to edit.");
        editor.OpenMusic(read.document);
        Require(!editor.Dirty() && !editor.CanUndo(), "Opening the YMM is no edit.");
        RequireSaved(editor.Save());
        const auto effectPath = editor.Effects().sourcePath;
        Require(ReadFile(musicPath) == original, "A save leaves a YMM whose values did not change as its file has it.");

        // One edit: Undo and Redo bring the values back, and a copy or a chart edit keeps them.
        auto music = *editor.Music();
        music.names = {"Mizutama", mizutama};
        music.romanizedName.clear();
        music.artistRoles = {"Vocal", "Composer"};
        RequireEdit(editor.ReplaceMusic(music));
        Require(editor.Dirty() && editor.Music()->names.front() == "Mizutama", "A song edit is an unsaved edit.");
        editor.Undo();
        Require(!editor.Dirty() && editor.Music()->names.front() == mizutama, "Undo restores the song values.");
        editor.Redo();
        RequireEdit(editor.AddNote({0, {}}, 1));
        const ChartEditor copy = editor;
        Require(editor.Music() == copy.Music() && editor.Music()->names.front() == "Mizutama",
                "A chart edit and a copy keep the song values.");

        // Refused values change nothing.
        const auto revision = editor.Revision();
        const auto refuses = [&](MusicDocument edited) { return editor.ReplaceMusic(std::move(edited)).has_value(); };
        auto climbing = *editor.Music(), rooted = *editor.Music(), broken = *editor.Music(), comma = *editor.Music();
        auto colonRole = *editor.Music();
        colonRole.artistRoles = {"Vo:cal", ""};
        climbing.audioFile = L"../other.mp3";
        rooted.audioFile = folder.Path() / L"other.mp3";
        broken.names = {"two\nlines"};
        comma.tags = {"a,b"};
        Require(refuses(climbing) && refuses(rooted), "An audio path outside the Music folder is refused.");
        Require(refuses(broken) && refuses(comma), "A line break and a comma in a tag are refused.");
        Require(refuses(colonRole), "A colon in an artist's role is refused.");
        Require(editor.Revision() == revision && editor.Music()->names.front() == "Mizutama",
                "A refused song edit changes nothing.");

        // A failed save keeps all three files as they were; each has an edit here, or the save would not touch it.
        RequireEdit(editor.AddNote({0, {}}, 1));
        auto zones = editor.Effects();
        zones.commands = ChartParser{}.ParseEffect("[Zone]\n1,0/1,#Highlight ON\n").document.commands;
        RequireEdit(editor.Replace(editor.Pattern(), zones));
        const auto originalPattern = ReadFile(pattern.sourcePath), originalEffect = ReadFile(effectPath);
        for (const auto &lockedPath : {pattern.sourcePath, effectPath, musicPath})
        {
            bool rejected = false;
            {
                RenameLock lock(lockedPath);
                const auto refusal = editor.Save();
                rejected = refusal && refusal->message.starts_with("Could not replace the chart files: ");
            }
            Require(rejected && editor.Dirty(), "A save that cannot replace a file is refused and stays unsaved.");
            Require(ReadFile(pattern.sourcePath) == originalPattern && ReadFile(effectPath) == originalEffect &&
                        ReadFile(musicPath) == original,
                    "A failed save restores the YMP, the YME and the YMM.");
            auto staged = musicPath;
            staged += L".editor.tmp";
            Require(!std::filesystem::exists(staged), "A failed save removes the YMM's staged copy.");
        }
        RequireSaved(editor.Save());
        const std::string written = "Version: 1\nFile: audio.mp3\nMusic Name 1: Mizutama\nRomanized Music Name: \n"
                                    "Music Name 2: " + mizutama +
                                    "\nArtist Vocal: Nanahira\nRomanized Artist: \nArtist Composer: Camellia\n"
                                    "Tags: a,b\n";
        Require(!editor.Dirty() && ReadFile(musicPath) == written,
                "The YMM is saved with the chart: roles kept, the romanized line under the first name.");

        // Back to the saved values: nothing to write. A new audio file changes what the audio analysis reads.
        music = *editor.Music();
        music.audioFile = L"audio (TV size).mp3";
        const auto audioRevision = editor.AudioSourceRevision();
        RequireEdit(editor.ReplaceMusic(music));
        Require(editor.AudioSourceRevision() != audioRevision, "A new audio file asks for a new analysis.");
        editor.Undo();
        RequireSaved(editor.Save());
        Require(ReadFile(musicPath) == written, "Undoing a song edit leaves the YMM as saved.");

        // A song without tags keeps no Tags line: an empty one would read back as one empty tag.
        music = *editor.Music();
        music.tags.clear();
        RequireEdit(editor.ReplaceMusic(music));
        Require(editor.Music()->tags.empty(), "A song without tags reads back without tags.");
        RequireSaved(editor.Save());
        Require(ReadFile(musicPath).find("Tags") == std::string::npos, "A song without tags has no Tags line.");
        editor.Undo();
        RequireSaved(editor.Save());
        Require(ReadFile(musicPath) == written, "Undo brings the tags back into the YMM.");

        // Saving one song edit after another (stress).
        for (int index = 0; index < 100; ++index)
        {
            music = *editor.Music();
            music.romanizedName = "Mizutama " + std::to_string(index);
            RequireEdit(editor.ReplaceMusic(music));
            RequireSaved(editor.Save());
        }
        const auto last = ChartParser{}.ParseMusicFile(musicPath);
        Require(last.Succeeded() && last.document.romanizedName == "Mizutama 99" && !editor.Dirty(),
                "Every song edit in a row is saved.");
    }

    // A save writes only the files whose content an edit changed (EDIT-01.30). The files here are older ones: the editor
    // would write each of them differently, so a needless write shows.
    void TestSaveLeavesUnchangedFiles()
    {
        TemporaryDirectory folder("save-unchanged");
        const auto music = folder.Path() / "Music/song.ymm", chart = folder.Path() / "Chart/x/song.ymp",
                   effect = folder.Path() / "Chart/x/song.yme";
        const std::string song = "File: audio.mp3\nMusic Name 1: Song\n",
                          score = "Effect file: song.yme\nPattern Name: Oni\nMode: Taiko\nBase BPM: 120\nHP: 9.00\n[Pattern]\n0/1,1,0\n",
                          zones = "[Zone]\n1, 0/4, #Highlight ON\n";
        const auto reset = [&] {
            WriteTextFile(music, song);
            WriteTextFile(chart, score);
            WriteTextFile(effect, zones);
        };
        const ChartParser parser;
        const auto open = [&] {
            auto editor = MakeEditor(parser.ParsePatternFile(chart).document, parser.ParseEffectFile(effect).document);
            editor.OpenMusic(parser.ParseMusicFile(music).document);
            return editor;
        };
        const auto kept = [](const std::filesystem::path &path, const std::string &bytes) { return ReadFile(path) == bytes; };
        const auto allKept = [&] { return kept(music, song) && kept(chart, score) && kept(effect, zones); };
        const auto bytesVersion = [&] { return ChartVersionOf(TryChartFileHash(chart).value(), TryChartFileHash(effect).value()); };
        reset();
        {
            auto editor = open();
            Require(ChartEditor::WritePattern(editor.Pattern()) != score, "The fixture is not in the editor's form.");
            Require(!editor.SavedChartVersion(), "A save that writes neither chart file gives no version.");
            RequireSaved(editor.Save());
            Require(allKept() && !editor.Dirty(), "A save without an edit leaves every file.");
            RequireEdit(editor.AddNote({1, {}}, 2));
            editor.Undo();
            RequireSaved(editor.Save());
            Require(allKept() && editor.CanRedo(), "An Undo back to the opened chart leaves every file and the Redo.");
            // The same values typed again: an edit, and nothing to write.
            auto header = editor.Pattern();
            for (const std::string name : {"Other", "Oni"})
            {
                header.name = name;
                RequireEdit(editor.ReplaceHeader(header));
            }
            Require(editor.Dirty() && !editor.SavedChartVersion(), "Typing the old name again is an edit without a change.");
            RequireSaved(editor.Save());
            Require(allKept() && !editor.Dirty(), "Saving it leaves every file and clears the unsaved mark.");
            editor.Undo();
            Require(editor.Dirty(), "An Undo from there is unsaved again.");
        }
        {
            auto editor = open();
            auto named = *editor.Music();
            named.romanizedName = "Song R";
            RequireEdit(editor.ReplaceMusic(named));
            Require(!editor.SavedChartVersion(), "A song edit does not change the chart's version.");
            RequireSaved(editor.Save());
            Require(!kept(music, song) && kept(chart, score) && kept(effect, zones), "A song edit writes the YMM alone.");
        }
        reset();
        {
            auto editor = open();
            RequireEdit(editor.AddNote({1, {}}, 2));
            const auto version = editor.SavedChartVersion();
            RequireSaved(editor.Save());
            Require(!kept(chart, score) && kept(effect, zones) && kept(music, song), "A note edit writes the YMP alone.");
            Require(version && version == bytesVersion(), "The version told before is that of the files after.");
            editor.Undo();
            RequireSaved(editor.Save());
            Require(parser.ParsePatternFile(chart).document.notes.size() == 1, "An Undo past the save is written.");
        }
        reset();
        {
            auto editor = open();
            auto effects = editor.Effects();
            effects.hitSounds["1"] = "don.wav";
            RequireEdit(editor.Replace(editor.Pattern(), effects));
            const auto version = editor.SavedChartVersion();
            RequireSaved(editor.Save());
            Require(kept(chart, score) && !kept(effect, zones) && kept(music, song), "An effect edit writes the YME alone.");
            Require(version && version == bytesVersion(), "The version told before is that of the files after.");
        }
        // Files changed or deleted outside while the editor is open.
        reset();
        {
            auto editor = open();
            const std::string outside = score + "1/4,2,0\n";
            WriteTextFile(chart, outside);
            RequireSaved(editor.Save());
            Require(kept(chart, outside), "A save without an edit leaves a file changed outside.");
            RequireEdit(editor.AddNote({1, {}}, 2));
            RequireSaved(editor.Save());
            Require(!kept(chart, outside) && parser.ParsePatternFile(chart).document.notes.size() == 2, "A save with an edit writes the editor's chart.");
        }
        for (const auto &gone : {chart, effect})
        {
            reset();
            auto editor = open();
            std::filesystem::remove(gone);
            Require(editor.SavedChartVersion().has_value(), "A file that is gone is one to write.");
            RequireSaved(editor.Save());
            Require(std::filesystem::exists(gone) && (kept(chart, score) || kept(effect, zones)), "A save brings back the file that is gone and leaves the other.");
            Require(open().Notes().size() == 1 && parser.ParseEffectFile(effect).document.commands.size() == 1, "It holds the chart as it was open.");
        }
        // A chart without a YME gets none from a save without an edit, and one from its first edit.
        const auto alone = folder.Path() / "Chart/x/alone.ymp", aloneEffect = folder.Path() / "Chart/x/alone.yme";
        const std::string plain = "Pattern Name: Alone\nMode: Taiko\n[Pattern]\n0/1,1,0\n";
        WriteTextFile(alone, plain);
        auto editor = MakeEditor(parser.ParsePatternFile(alone).document);
        RequireSaved(editor.Save());
        Require(kept(alone, plain) && !std::filesystem::exists(aloneEffect) && editor.Pattern().effectFile.empty(), "No YME is made for a chart without an edit.");
        RequireEdit(editor.AddNote({1, {}}, 2));
        RequireSaved(editor.Save());
        Require(std::filesystem::exists(aloneEffect) && editor.Pattern().effectFile == "alone.yme", "The first edit's save makes the YME.");
        // Saving again and again (stress): the files are not touched once.
        const auto written = std::filesystem::last_write_time(alone);
        for (int turn = 0; turn < 300; ++turn)
        {
            if (turn % 3 == 0)
            {
                RequireEdit(editor.AddNote({2 + turn, {}}, 1));
                editor.Undo();
            }
            RequireSaved(editor.Save());
        }
        Require(std::filesystem::last_write_time(alone) == written && editor.Pattern().notes.size() == 2, "300 saves without a change write nothing.");
    }

    // A YMP that names no YME, beside a YME of its name (made by hand, or left by another chart): the save keeps that file
    // and writes its own under the next free name.
    void TestSaveKeepsUnnamedEffectFile()
    {
        TemporaryDirectory folder("chart-unnamed-yme");
        const auto taken = folder.Path() / L"\uace1 [Oni].yme", alsoTaken = folder.Path() / L"\uace1 [Oni] (2).yme",
                   written = folder.Path() / L"\uace1 [Oni] (3).yme";
        const std::string byHand = "[HitSounds]\nkept by hand = 1\n", other = "another file";
        WriteTextFile(taken, byHand);
        WriteTextFile(alsoTaken, other);
        const auto kept = [&] { return ReadFile(taken) == byHand && ReadFile(alsoTaken) == other; };
        PatternDocument pattern;
        pattern.sourcePath = folder.Path() / L"\uace1 [Oni].ymp";
        pattern.name = "Before";
        auto editor = MakeEditor(pattern);
        pattern.name = "After";
        RequireEdit(editor.Replace(pattern, editor.Effects()));
        EffectDocument effects = editor.Effects();
        effects.commands = ChartParser{}.ParseEffect("[Zone]\n1,0/1,#Highlight ON\n").document.commands;
        RequireEdit(editor.Replace(editor.Pattern(), effects));
        const auto planned = editor.SavedChartVersion();
        RequireSaved(editor.Save());
        Require(kept(), "A save must keep the YME files its YMP does not name.");
        Require(editor.Pattern().effectFile == written.filename() && editor.Effects().sourcePath == written,
                "The chart takes the first free name.");
        const auto reopened = ChartParser{}.ParsePatternFile(pattern.sourcePath);
        Require(reopened.Succeeded() && reopened.document.effectFile == written.filename(), "The YMP names the new YME.");
        const auto read = ChartParser{}.ParseEffectFile(folder.Path() / reopened.document.effectFile);
        Require(read.Succeeded() && read.document.commands.size() == 1, "The new YME holds the chart's effects.");
        const auto bytes = [&](const std::filesystem::path &path) { return ChartBytesHash(ReadFile(path)).value(); };
        Require(planned && planned == ChartVersionOf(bytes(pattern.sourcePath), bytes(written)),
                "The version told before the save is that of the files it writes.");

        // The next saves, an Undo of the first edits included, write the same file.
        RequireEdit(editor.AddNote({0, {}}, 1));
        RequireSaved(editor.Save());
        for (int step = 0; step < 3; ++step)
            editor.Undo();
        RequireSaved(editor.Save());
        Require(editor.Pattern().effectFile == written.filename() && editor.Pattern().name == "Before",
                "Undo keeps the name the first save gave.");
        const auto files = std::distance(std::filesystem::directory_iterator(folder.Path()), {});
        Require(kept() && files == 4, "Later saves make no further file.");

        // Without such a file the name is the YMP's own, as ever.
        PatternDocument alone;
        alone.sourcePath = folder.Path() / "alone.ymp";
        auto first = MakeEditor(alone);
        RequireSaved(first.Save());
        Require(first.Pattern().effectFile == "alone.yme" && std::filesystem::exists(folder.Path() / "alone.yme"),
                "A free name is the YMP's own.");
    }

    void TestChartSavePathCollisions()
    {
        const std::array<std::pair<const wchar_t *, const wchar_t *>, 9> names{{
            {L"score.ymp", L"score.ymp"},
            {L"score.ymp", L"score.ymp.editor.tmp"},
            {L"score.ymp", L"score.ymp.editor.bak"},
            {L"score.ymp.editor.tmp", L"score.ymp"},
            {L"score.ymp.editor.bak", L"score.ymp"},
            {L"score.ymp", L"SCORE.YMP"},
            {L"score.ymp", L"SCORE.YMP.EDITOR.TMP"},
            {L"score.ymp", L"SCORE.YMP.EDITOR.BAK"},
            {L"score.ymp", L"./score.ymp.editor.bak"}}};
        const auto check = [](const PatternDocument &pattern)
        {
            const auto original = ReadFile(pattern.sourcePath);
            auto editor = MakeEditor(pattern);
            RequireEdit(editor.AddNote({0, {}}, 1));
            const auto revision = editor.Revision();
            const auto refusal = editor.Save();
            const bool refused =
                refusal && refusal->message == "YMP, YME, YMM and their recovery files must have distinct save paths.";
            Require(refused && editor.Dirty() && editor.Revision() == revision,
                    "Save-path aliases must be rejected before changing files, dirty state or document.");
            Require(ReadFile(pattern.sourcePath) == original && editor.Pattern().notes.size() == 1,
                    "Save-path aliases must be rejected before changing files, dirty state or document.");
            editor.Undo();
            Require(editor.Pattern().notes.empty(), "A rejected save must preserve undo history.");
            editor.Redo();
            Require(editor.Pattern().notes.size() == 1, "A rejected save must preserve redo history.");
        };
        for (const auto &[source, effect] : names)
        {
            TemporaryDirectory folder("save-path-alias");
            PatternDocument pattern;
            pattern.sourcePath = folder.Path() / source;
            pattern.effectFile = effect;
            WriteTextFile(pattern.sourcePath, "preserved source bytes");
            check(pattern);
            Require(std::distance(std::filesystem::directory_iterator(folder.Path()),
                                  std::filesystem::directory_iterator{}) == 1,
                    "Refusing a nonexistent alias must not create a YME or recovery file.");
        }
        for (const auto suffix : {L"", L".editor.tmp", L".editor.bak"})
        {
            TemporaryDirectory folder("save-hardlink-alias");
            PatternDocument pattern;
            pattern.sourcePath = folder.Path() / L"score.ymp";
            pattern.effectFile = "effects.yme";
            WriteTextFile(pattern.sourcePath, "preserved hardlink bytes");
            auto alias = folder.Path() / pattern.effectFile;
            alias += suffix;
            std::filesystem::create_hard_link(pattern.sourcePath, alias);
            check(pattern);
            Require(ReadFile(alias) == "preserved hardlink bytes", "Existing recovery aliases must be preserved.");
        }
    }

    // Files without a Version line, saved from the editor, name the version the game reads and open again.
    void TestSavedChartFormatVersions()
    {
        TemporaryDirectory folder("saved-format-versions");
        const auto musicPath = folder.Path() / "Music" / "song.ymm";
        const auto patternPath = folder.Path() / "Chart" / "x" / "song.ymp";
        const auto effectPath = folder.Path() / "Chart" / "x" / "song.yme";
        WriteTextFile(musicPath, "File: audio.mp3\nMusic Name 1: Before\n");
        WriteTextFile(patternPath, "Effect file: song.yme\nPattern Name: Before\nMode: Taiko\nBase BPM: 120\n"
                                   "[Pattern]\n0/1,1,0\n");
        WriteTextFile(effectPath, "[Zone]\n1, 0/4, #Highlight ON\n");
        const ChartParser parser;
        const auto music = parser.ParseMusicFile(musicPath);
        const auto pattern = parser.ParsePatternFile(patternPath);
        const auto effects = parser.ParseEffectFile(effectPath);
        Require(music.Succeeded() && pattern.Succeeded() && effects.Succeeded(), "Files without a Version line are read.");
        auto editor = MakeEditor(pattern.document, effects.document);
        editor.OpenMusic(music.document);
        // Twice: what the first save wrote is itself read, edited and written again.
        for (const std::string name : {"After", "Again"})
        {
            auto song = *editor.Music();
            song.names = {name};
            RequireEdit(editor.ReplaceMusic(song));
            auto header = editor.Pattern();
            header.name = name;
            auto zones = editor.Effects();
            zones.hitSounds["1"] = name + ".wav";
            RequireEdit(editor.Replace(header, zones));
            RequireSaved(editor.Save());
            for (const auto &path : {musicPath, patternPath, effectPath})
                Require(ReadFile(path).starts_with("Version: 1\n"), "A saved chart file starts with its format version.");
            const auto savedMusic = parser.ParseMusicFile(musicPath);
            const auto savedPattern = parser.ParsePatternFile(patternPath);
            const auto savedEffects = parser.ParseEffectFile(effectPath);
            Require(savedMusic.Succeeded() && savedMusic.document.names == std::vector{name}, "A saved YMM opens again.");
            Require(savedPattern.Succeeded() && savedPattern.document.name == name &&
                        savedPattern.document.notes.size() == 1,
                    "A saved YMP opens again.");
            Require(savedEffects.Succeeded() && savedEffects.document.commands.size() == 1, "A saved YME opens again.");
        }
    }

    void TestChartParserBoundaries()
    {
        ChartParser parser;
        const auto music = parser.ParseMusic("\xEF\xBB\xBFVersion: 1\nFile: music.wav\nTypo: value\n");
        Require(music.Succeeded() && music.diagnostics.size() == 1,
                "BOM must preserve the first field and unknown fields must carry line-numbered warnings.");
        Require(music.diagnostics.front().severity == DiagnosticSeverity::Warning &&
                music.diagnostics.front().location.line == 3,
                "BOM must preserve the first field and unknown fields must carry line-numbered warnings.");
        const auto pattern = parser.ParsePattern("\xEF\xBB\xBFVersion: 1\nBase BPM: 120\nTypo: value\n");
        Require(pattern.Succeeded() && pattern.diagnostics.size() == 1,
                "YMP must share BOM handling and unknown-field diagnostics.");
        Require(parser.ParseEffect("\xEF\xBB\xBFVersion: 1\n").Succeeded(), "YME must share BOM handling.");
        TemporaryDirectory folder("unicode-chart");
        const auto missing = folder.Path() / L"없는 채보.ymp";
        const auto missingPattern = parser.ParsePatternFile(missing);
        Require(!missingPattern.Succeeded() && missingPattern.diagnostics.front().location.file == missing &&
                !parser.ParseMusicFile(missing).Succeeded(),
                "Missing Unicode files must return diagnostics without throwing ANSI conversion errors.");
        Require(!parser.ParseEffectFile(missing).Succeeded(),
                "Missing Unicode files must return diagnostics without throwing ANSI conversion errors.");
        for (const auto *name : {L"이름 없는 곡", L"다른 곡"})
        {
            const auto musicFolder = folder.Path() / name / "Music";
            WriteTextFile(musicFolder / (std::wstring(name) + L".ymm"), "File: music.wav\n");
            WriteTextFile(musicFolder / "music.wav", "test-only file existence fixture");
        }
        Require(SongCatalog{}.Load(folder.Path()).songs.size() == 2,
                "Catalog sorting must support Unicode filename fallbacks without a title.");

        Require(ParseMusicalPosition("99999,0/1", 0) &&
                    !ParseMusicalPosition("100000,0/1", 0) &&
                    !ParseMusicalPosition("9223372036854775807,0/1", 0),
                "Musical positions must enforce the 100,000-measure limit before allocation.");
        Require(parser.ParseEffect("[Zone]\n100000,0/1,#Highlight ON\n").Succeeded() &&
                    !parser.ParseEffect("[Zone]\n100001,0/1,#Highlight ON\n").Succeeded() &&
                    !parser.ParseEffect("[Speed]\n1,0/1,Area,100001,0/1,#ScrollSpeed,From=1,To=2,Curve=Linear\n")
                         .Succeeded(),
                "YME point and area positions must enforce the one-based limit.");
        std::string text = "[Pattern]\n";
        for (std::int64_t i = 1; i < MaximumMeasureCount; ++i)
            text += "--\n";
        const auto last = parser.ParsePattern(text + "0/1,1,0\n");
        Require(last.Succeeded() && last.document.notes.size() == 1,
                "YMP implicit measures must accept the last valid measure.");
        // Past the limit the rest of the section is ignored with one Warning on the separator; the file still loads.
        const auto over = parser.ParsePattern(text + "--\n0/1,1,0\n--\n0/1,1,0\n");
        const bool warned = std::ranges::count_if(over.diagnostics, [](const Diagnostic &diagnostic) {
                                const bool warning = diagnostic.severity == DiagnosticSeverity::Warning;
                                return warning && diagnostic.location.line == MaximumMeasureCount + 1;
                            }) == 1;
        Require(over.Succeeded() && warned && over.document.notes.empty(),
                "YMP lines past the measure limit must be ignored with a Warning on the separator.");
        PatternDocument huge;
        huge.notes.push_back({{std::numeric_limits<std::int64_t>::max(), {}}});
        const auto giantNote = MusicalTimeline::TryCreate(huge);
        const auto *noteRejection = std::get_if<TimelineRejection>(&giantNote);
        Require(noteRejection && noteRejection->error.message == "A note must use a measure in 0..99,999.",
                "Programmatic documents must reject giant measures before reserve/arithmetic.");
        huge.notes.clear();
        huge.timing.push_back({{std::numeric_limits<std::int64_t>::max(), {}}, TimingDirectiveType::Bpm, 120});
        const auto giantDirective = MusicalTimeline::TryCreate(huge);
        Require(std::holds_alternative<TimelineRejection>(giantDirective),
                "Programmatic timing must enforce the same limit before reserve.");
        EffectDocument invalidEffect;
        EffectCommand command;
        command.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
        command.position.measure = MaximumMeasureCount;
        command.beginValue = command.endValue = 1;
        invalidEffect.commands.push_back(command);
        PatternDocument effectPattern;
        effectPattern.mode = "Taiko";
        Require(!TaikoMode{}.CreateSession(effectPattern, invalidEffect).Succeeded(),
                "Programmatic effects must not author notes at the exclusive end sentinel.");
        invalidEffect.commands.clear();
        invalidEffect.hitSounds.emplace("1", "sound.wav");
        invalidEffect.hitSoundChanges.push_back({{MaximumMeasureCount, {}}, "1", 1});
        Require(!TaikoMode{}.CreateSession(effectPattern, invalidEffect).Succeeded(),
                "Programmatic hit-sound points must enforce the same limit.");
    }

    void TestChartPartialEdits()
    {
        auto editor = MakeEditor(PatternDocument{});
        RequireEdit(editor.AddNote({1, {}}, 1));
        RequireEdit(editor.AddNote({2, {}}, 11, MusicalPosition{3, {}}));
        const auto sourceRevision = editor.AudioSourceRevision();
        const auto noteId = editor.Notes().front().note.sourceOrder;
        RequireEdit(editor.ReplaceTiming({{{0, {}}, TimingDirectiveType::Bpm, 240},
                                          {{1, {}}, TimingDirectiveType::DelayMilliseconds, -100}}));
        Require(editor.Notes().front().timing == RhythmTime{900'000} &&
                editor.Notes().front().note.sourceOrder == noteId && editor.AudioSourceRevision() == sourceRevision,
                "Partial timing edits must preserve note IDs/sources and rebuild exact time queries.");
        Require(NotesInTimeRange(editor, RhythmTime{900'000}, RhythmTime{900'000}).size() == 1,
                "Partial timing edits must preserve note IDs/sources and rebuild exact time queries.");
        const auto revision = editor.Revision();
        bool rejected = false;
        try
        {
            RequireEdit(editor.ReplaceTiming({{{0, {}}, TimingDirectiveType::Bpm, -1}}));
        }
        catch (const std::invalid_argument &)
        {
            rejected = true;
        }
        Require(rejected && editor.Revision() == revision &&
                    editor.Notes().front().timing == RhythmTime{900'000},
                "Failed timing edits must preserve caches and revision.");
        EffectDocument effects;
        EffectCommand speed;
        speed.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
        speed.beginValue = speed.endValue = .5;
        effects.commands.push_back(speed);
        RequireEdit(editor.ReplaceEffects(effects));
        Require(editor.Notes().front().scrollMultiplier == .5 && editor.AudioSourceRevision() == sourceRevision &&
                NotesInMeasures(editor, 2, 3).size() == 2,
                "Partial effect edits must keep time indices/pairs and update note speed.");
        Require(editor.Notes().front().timing == RhythmTime{900'000},
                "Partial effect edits must keep time indices/pairs and update note speed.");
        const auto effectRevision = editor.Revision();
        effects.commands.front().endValue = 0;
        rejected = false;
        try
        {
            RequireEdit(editor.ReplaceEffects(effects));
        }
        catch (const std::invalid_argument &)
        {
            rejected = true;
        }
        Require(rejected && editor.Revision() == effectRevision && editor.Notes().front().scrollMultiplier == .5,
                "Failed effects must preserve the owning tree and lookup pointers.");
        auto copy = editor;
        RequireEdit(editor.ReplaceEffects({}));
        Require(EffectValueOf(copy, EffectCommandType::NoteSpeed, {2, {}}) == .5 &&
                    EffectValueOf(editor, EffectCommandType::NoteSpeed, {2, {}}) == 1,
                "Effect transactions and copies must not leave dangling lookup pointers.");
    }
} // namespace tests
