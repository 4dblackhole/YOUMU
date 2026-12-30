#include "../../ChartFixtures.h"
#include "Catalog/ChartHash.h"
#include "Records/LocalOffsetStore.h"
#include "TestSupport.h"
#include "Utility/SharedFile.h"
#include <Windows.h>
#include <atomic>
#include <format>
#include <thread>

// Files replaced while someone reads them (Utility/SharedFile.h), and the two that the game replaces and reads at once: the
// local offsets and an edited chart.
namespace tests
{
    namespace
    {
        [[nodiscard]] std::string Contents(const std::filesystem::path &path)
        {
            const auto bytes = ReadWholeFile(path);
            Require(bytes.has_value(), "The file is read.");
            return *bytes;
        }
        [[nodiscard]] std::size_t FilesIn(const std::filesystem::path &folder)
        {
            return static_cast<std::size_t>(std::ranges::distance(std::filesystem::directory_iterator(folder)));
        }
        // Another program's handle on a file, with what it lets others do meanwhile.
        [[nodiscard]] FileHandle Hold(const std::filesystem::path &path, const DWORD access, const DWORD share)
        {
            const HANDLE file = CreateFileW(path.c_str(), access, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            Require(file != INVALID_HANDLE_VALUE, "The test opens the file.");
            return FileHandle(file);
        }
        // Runs `body` over and over on another thread until it goes.
        class Repeating final
        {
          public:
            template <class Body> explicit Repeating(Body body)
                : thread_([body = std::move(body)](const std::stop_token stop) { while (!stop.stop_requested()) body(); }) {}

          private:
            std::jthread thread_;
        };
        constexpr DWORD Readers = FILE_SHARE_READ | FILE_SHARE_WRITE; // What std::ifstream shares: no deletion.
    } // namespace

    void TestReplaceWholeFile()
    {
        TemporaryDirectory folder("youmu-replace-file");
        const auto file = folder.Path() / L"옵션.ini", temporary = folder.Path() / L"옵션.ini.tmp";
        Require(!ReadWholeFile(file) && !ReadWholeFile(folder.Path()), "A missing file and a folder are not read.");
        Require(!ReplaceWholeFile(file, {"first ", "", "contents"}) && Contents(file) == "first contents",
                "A file that was not there is made of the pieces in order.");
        Require(!ReplaceWholeFile(file, {}) && Contents(file).empty(), "It may become empty.");
        Require(!ReplaceWholeFile(file, {"old"}) && ReadWholeFile(file, 3) && !ReadWholeFile(file, 2),
                "A file larger than the reader takes is not read.");

        // A reader keeps the file it opened; whoever opens it after finds the new one.
        {
            auto opened = SharedFileReader::Open(file);
            Require(opened && !ReplaceWholeFile(file, {"new contents"}), "A file is replaced while it is read.");
            SharedFileReader &reader = opened.value();
            char bytes[8]{};
            Require(reader.Read(bytes) == 3 && std::string_view(bytes, 3) == "old" && reader.Read(bytes) == 0,
                    "The reader goes on with the old file to its end.");
            Require(Contents(file) == "new contents", "The next reader has the new one.");
        }

        // Refused: the old file stays whole and nothing is left beside it.
        const auto refused = [&](const std::string &what, const DWORD error)
        {
            const auto failure = ReplaceWholeFile(file, {"refused"});
            Require(failure && failure->step == "replace" && failure->error.value() == static_cast<int>(error),
                    what + ": it is refused with the system's reason.");
            Require(Contents(file) == "new contents" && FilesIn(folder.Path()) == 1, what + ": the old file is as it was.");
        };
        {
            const auto held = Hold(file, GENERIC_READ, Readers);
            const auto begun = std::chrono::steady_clock::now();
            refused("A program that shares no deletion", ERROR_SHARING_VIOLATION);
            Require(std::chrono::steady_clock::now() - begun >= std::chrono::milliseconds{15}, "It is tried again before that.");
        }
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
        refused("A read-only file", ERROR_ACCESS_DENIED);
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);

        // What a crash left is overwritten; what another writer has open is not touched.
        WriteTextFile(temporary, "half a fi");
        Require(!ReplaceWholeFile(file, {"after a crash"}) && Contents(file) == "after a crash" && FilesIn(folder.Path()) == 1,
                "A temporary file left by a crash does not stay.");
        WriteTextFile(temporary, "another writer's");
        {
            const auto writer = Hold(temporary, GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_DELETE);
            Require(!ReplaceWholeFile(file, {"second writer"}) && Contents(file) == "second writer", "Two writers do not meet.");
            Require(Contents(temporary) == "another writer's", "Each has its own temporary file.");
        }
        std::filesystem::remove(temporary);
        std::filesystem::create_directory(temporary);
        const auto blocked = ReplaceWholeFile(file, {"blocked"});
        Require(blocked && blocked->step == "create" && Contents(file) == "second writer",
                "Without a temporary file nothing is replaced.");
        std::filesystem::remove(temporary);

        // A file marked for deletion keeps its name until its last handle closes; then the name is free.
        {
            const auto doomed = Hold(file, GENERIC_READ | DELETE, Readers | FILE_SHARE_DELETE);
            FILE_DISPOSITION_INFO gone{TRUE};
            Require(SetFileInformationByHandle(doomed.get(), FileDispositionInfo, &gone, sizeof(gone)) != FALSE,
                    "The file is marked for deletion.");
            const auto failure = ReplaceWholeFile(file, {"late"});
            Require(failure && failure->step == "replace", "A file on its way out is not replaced.");
        }
        Require(FilesIn(folder.Path()) == 0 && !ReplaceWholeFile(file, {"free"}) && Contents(file) == "free",
                "Once it is gone the name is taken again.");

        const auto moved = folder.Path() / L"moved.ini";
        WriteTextFile(moved, "replaced");
        {
            const auto reading = SharedFileReader::Open(file), readingTarget = SharedFileReader::Open(moved);
            Require(!MoveFileOver(file, moved) && Contents(moved) == "free" && FilesIn(folder.Path()) == 1,
                    "A file moves over another while both are read.");
        }
        Require(MoveFileOver(file, moved).value() == ERROR_FILE_NOT_FOUND && Contents(moved) == "free",
                "A missing file moves nothing.");
    }

    // Several writers and readers of one file: every reader finds one writer's whole contents, always.
    void TestReplaceFromManyThreads()
    {
        TemporaryDirectory folder("youmu-replace-threads");
        const auto file = folder.Path() / "shared.txt";
        constexpr int Writers = 4, Rounds = 150;
        const auto contents = [](const int writer) { return std::string(3'000U * static_cast<std::size_t>(writer + 1), static_cast<char>('a' + writer)); };
        const auto initial = contents(0);
        Require(!ReplaceWholeFile(file, {initial}), "The file is made.");
        std::atomic<int> refused{}, broken{};
        {
            const auto read = [&]
            {
                const auto bytes = ReadWholeFile(file);
                const bool whole = bytes && !bytes->empty() && *bytes == contents(bytes->front() - 'a');
                broken += whole ? 0 : 1;
            };
            const Repeating first(read), second(read);
            std::vector<std::jthread> writers;
            for (int writer = 0; writer < Writers; ++writer)
                writers.emplace_back([&, own = contents(writer)] {
                    for (int round = 0; round < Rounds; ++round)
                        refused += ReplaceWholeFile(file, {own}) ? 1 : 0;
                });
        }
        Require(refused == 0, std::format("{} replacements were refused.", refused.load()));
        Require(broken == 0, std::format("{} readers found no file or a part of one.", broken.load()));
        Require(FilesIn(folder.Path()) == 1, "No temporary file is left.");
    }

    // The play Scene changes offsets while a scan or another Scene reads them.
    void TestLocalOffsetSetWhileRead()
    {
        TemporaryDirectory folder("youmu-offsets-read");
        const LocalOffsetStore store(folder.Path() / "LocalOffsets.txt");
        constexpr int Charts = 40, Changes = 1'500;
        std::vector<ChartSighting> charts;
        for (int index = 0; index < Charts; ++index)
            charts.push_back({folder.Path() / std::format("chart{}.ymp", index), std::format("{:064x}", index + 1)});
        const ChartSighting kept{folder.Path() / "kept.ymp", std::string(64, 'f')};
        Require(!store.Set(kept, 77), "One offset stays the same throughout.");
        int refused = 0;
        std::atomic<int> missed{};
        {
            const Repeating reader([&] { missed += store.Get(kept) == 77 ? 0 : 1; });
            const Repeating scan([&] { static_cast<void>(store.See(charts)); });
            for (int change = 0; change < Changes; ++change)
                refused += store.Set(charts[change % Charts], change % 900 + 1) ? 1 : 0;
        }
        Require(refused == 0, std::format("{} of {} changes were refused.", refused, Changes));
        Require(missed == 0, std::format("{} reads did not find the offset.", missed.load()));
        for (int change = Changes - Charts; change < Changes; ++change)
            Require(store.Get(charts[change % Charts]) == change % 900 + 1, "Every last change is kept.");
    }

    // An offset file that cannot be read is not written over with the one offset that changed.
    void TestLocalOffsetUnreadable()
    {
        TemporaryDirectory folder("youmu-offsets-unreadable");
        const auto file = folder.Path() / "LocalOffsets.txt";
        const LocalOffsetStore store(file);
        const ChartSighting first{folder.Path() / "a.ymp", std::string(64, 'a')}, second{folder.Path() / "b.ymp", std::string(64, 'b')};
        Require(!store.Set(first, 15), "An offset is there.");
        {
            const auto held = Hold(file, GENERIC_READ, FILE_SHARE_DELETE); // Others may replace it but not read it.
            Require(store.Set(second, 20).has_value() && store.See({&second, 1}).has_value(), "A change says why it failed.");
        }
        Require(store.Get(first) == 15 && store.Get(second) == 0, "The offsets are as they were.");
    }

    // The song list, the difficulties and the editor's analysis read a chart while the editor saves it.
    void TestChartSaveWhileRead()
    {
        TemporaryDirectory folder("youmu-chart-save-read");
        PatternDocument pattern;
        pattern.sourcePath = folder.Path() / L"한글 악보.ymp";
        auto editor = MakeEditor(pattern);
        RequireSaved(editor.Save());
        const auto chart = editor.Pattern().sourcePath, effects = editor.Effects().sourcePath;
        constexpr int Saves = 300;
        int refused = 0;
        std::string reason;
        {
            const auto read = [&]
            {
                static_cast<void>(ChartParser{}.ParsePatternFile(chart));
                static_cast<void>(TryChartFileHash(chart));
                static_cast<void>(ChartParser{}.ParseEffectFile(effects));
            };
            const Repeating first(read), second(read);
            for (int save = 0; save < Saves; ++save)
            {
                auto header = editor.Pattern();
                header.name = std::format("Save {}", save);
                RequireEdit(editor.ReplaceHeader(header));
                const auto failure = editor.Save();
                refused += failure ? 1 : 0;
                reason = failure ? failure->message : reason;
            }
        }
        Require(refused == 0, std::format("{} of {} saves were refused: {}", refused, Saves, reason));
        Require(ChartParser{}.ParsePatternFile(chart).document.name == std::format("Save {}", Saves - 1), "The last save is there.");
        Require(FilesIn(folder.Path()) == 2, "Only the chart's two files are left.");
    }
} // namespace tests
