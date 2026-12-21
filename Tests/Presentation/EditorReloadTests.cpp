#include "EditorReloadTests.h"
#include "Editing/ChartEditor.h"
#include "EditorScene/Submodules/ComposeAutomationTrack.h"
#include "EditorTestScreen.h"
#include "ScopedTestFolder.h"
#include "TestAssets.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace PhantomCore;

namespace
{
    namespace fs = std::filesystem;

    void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    void Accept(const std::optional<EditorMessage> &refused)
    {
        if (refused)
            throw std::runtime_error(std::string(refused->Describe()));
    }

    // Frames that move the cursor as playback does: each one draws the screen again.
    constexpr int PlayedFrames = 300;
    constexpr double FrameMilliseconds = 1000.0 / 60;

    void Write(const fs::path &path, const std::string &text)
    {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }

    // A Taiko chart of a Don on every quarter note of `measures` measures, naming its YME and its BG.
    [[nodiscard]] PatternDocument Pattern(const int measures)
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.effectFile = "chart.yme";
        pattern.backgroundFile = "bg.png";
        for (int note = 0; note < measures * 4; ++note)
            pattern.notes.push_back({{note / 4, {note % 4, 4}}, 1});
        return pattern;
    }
    // One hit sound volume change at measure 1.
    [[nodiscard]] EffectDocument Effects(const double volume)
    {
        EffectDocument effects;
        EffectCommand point;
        point.kind = MakeEffectKind(EffectCommandType::BusVolume);
        SetEffectBus(point.kind, "HitSound");
        point.position = {1, {}};
        point.beginValue = point.endValue = volume;
        effects.commands.push_back(point);
        return effects;
    }

    [[nodiscard]] double Median(std::vector<double> values)
    {
        std::ranges::sort(values);
        return values[values.size() / 2];
    }
} // namespace

void TestEditorReload(const EngineServices &services, TextCatalog &texts)
{
    const ScopedTestFolder fixture(fs::temp_directory_path() / L"youmu-editor-reload", L"song");
    const auto song = fixture.Path() / L"Test - Reload";
    const auto ymm = song / L"Music/reload.ymm";
    const auto ymp = song / L"Chart/Tester - Reload/chart.ymp";
    const auto yme = ymp.parent_path() / L"chart.yme";
    const auto bg = song / L"BG/bg.png";
    Write(ymm, "Version: 1\nFile: sample.wav\nMusic Name 1: Reload\nArtist 1: Test\n");
    Write(song / L"Music/sample.wav", "fixture");
    Write(ymp, ChartEditor::WritePattern(Pattern(8)));
    Write(yme, ChartEditor::WriteEffects(Effects(.5)));
    GameplayLaunchRequest request;
    request.mode = "Taiko";
    request.patternPath = ymp;
    request.effectPath = yme;
    request.songsRoot = fixture.Path();

    const BuiltInAssets assets = InstallTestAssets();
    SkinSetSelection skin{assets};
    const UiFonts fonts{assets};
    const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
    auto state = std::make_unique<EditorWorkspace>(skin, request);
    state->Initialize();
    const auto screen = std::make_unique<EditorTestScreen>(services, texts, std::move(state), skin, *theme);
    EditorWorkspace &workspace = screen->State();
    const auto background = [&screen] { return screen->View().Areas().background; };
    const auto reload = [&screen] { screen->Chord(VK_LCONTROL, 'L'); };
    Check(workspace.ChartFileLooks() == 1 && !background() &&
              workspace.ChartFiles().musicMetadata == ymm.lexically_normal(),
          "On entry the chart's files are looked for once: the YMM is found and the BG it names is not there.");

    // Playback draws every frame and looks on disk in none of them.
    workspace.SelectTab(EditorTab::Compose);
    screen->Frame();
    const auto looks = workspace.ChartFileLooks();
    std::vector<double> frames;
    for (int frame = 0; frame < PlayedFrames; ++frame)
    {
        const auto begin = std::chrono::steady_clock::now();
        Accept(workspace.Seek(frame * FrameMilliseconds));
        screen->Frame();
        screen->Render();
        frames.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
    }
    std::cout << "Editor reload: played frame median " << Median(frames) << " ms over " << PlayedFrames << " frames, "
              << workspace.ChartFileLooks() - looks << " looks for files." << std::endl;
    Check(workspace.ChartFileLooks() == looks, "Frames that play look for no file.");
    reload();
    Check(workspace.ChartFileLooks() == looks + 1, "Ctrl+L looks for the files once.");

    // A BG put in or taken out outside the editor shows after Ctrl+L, not before.
    Write(bg, "picture");
    screen->Frame();
    Check(!background(), "A BG put in outside waits for Ctrl+L.");
    reload();
    Check(background().has_value() && fs::equivalent(*background(), bg), "Ctrl+L shows the BG put in outside.");
    // Written again under the same name, the picture is read again; without a change it is not.
    workspace.SelectTab(EditorTab::Metadata);
    screen->Frame();
    screen->Render();
    auto loads = screen->ImageLoads();
    reload();
    screen->Render();
    Check(screen->ImageLoads() == loads, "Ctrl+L leaves a BG that did not change as it was read.");
    Write(bg, "another picture");
    fs::last_write_time(bg, fs::last_write_time(bg) + std::chrono::seconds{2});
    reload();
    screen->Render();
    Check(screen->ImageLoads() > loads, "A BG written again under the same name is read again after Ctrl+L.");
    fs::remove(bg);
    reload();
    Check(!background(), "Ctrl+L takes away a BG removed outside.");

    // The YMP and YME changed outside are read again: their notes and effects, no Undo back to the old ones, and the
    // effect tracks and the display memory of the new document.
    const auto generation = workspace.DocumentKey().generation;
    Write(ymp, ChartEditor::WritePattern(Pattern(12)));
    Write(yme, ChartEditor::WriteEffects(Effects(.8)));
    reload();
    const auto read = ChartEditor::WritePattern(workspace.Document().Pattern());
    Check(workspace.Document().Notes().size() == 48 && !workspace.Document().Dirty() &&
              workspace.DocumentKey().generation == generation + 1,
          "Ctrl+L reads the YMP changed outside as a new document.");
    workspace.Undo();
    Check(ChartEditor::WritePattern(workspace.Document().Pattern()) == read, "Nothing to undo after Ctrl+L.");
    const auto &track = workspace.AutomationTrack(EffectCommandType::BusVolume, "HitSound", false);
    const RhythmTime later = workspace.Document().Timeline().Compile({2, {}});
    Check(track.commands.size() == 1 && TrackValueAt(track, workspace.DisplayValues(), later, 1) == .8 &&
              workspace.DisplayValues().Error(workspace.Document()).empty(),
          "The effect tracks and the display values follow the document read again.");

    // Unsaved edits: Ctrl+L asks; Esc keeps them, Discard reads the files.
    Accept(workspace.AddNote({0, {1, 8}}, 2));
    const auto edited = ChartEditor::WritePattern(workspace.Document().Pattern());
    Write(ymp, ChartEditor::WritePattern(Pattern(4)));
    // The alert's scrim is in the overlay layer; a closed one is hidden there with its entry.
    const auto alertOpen = [&screen] {
        for (const Visual2DNode *at = &screen->Node("Alert.Overlay"); at != nullptr; at = at->Parent())
            if (!at->IsVisible())
                return false;
        return true;
    };
    reload();
    Check(alertOpen(), "Ctrl+L asks before it drops unsaved edits.");
    screen->Frame();
    screen->Key(VK_ESCAPE);
    Check(!alertOpen() && workspace.Document().Dirty() &&
              ChartEditor::WritePattern(workspace.Document().Pattern()) == edited,
          "Esc keeps the unsaved edits and the files are not read.");
    reload();
    Check(alertOpen(), "Ctrl+L asks again.");
    screen->Frame();
    // Discard is the alert's first button, apart at its left.
    screen->Press(screen->Node("Alert.Button0"));
    Check(!workspace.Document().Dirty() && workspace.Document().Notes().size() == 16,
          "Discard drops the edits and reads the files again.");

    // A file that does not read leaves the document as it was and says why.
    const auto kept = workspace.DocumentKey();
    Write(ymp, "[Metadata]\nBase BPM: 120\n[Difficulty]\nMode: Mania\n");
    reload();
    Check(workspace.DocumentKey() == kept && workspace.Document().Notes().size() == 16 &&
              !(workspace.Status() == EditorMessage{}),
          "A YMP that does not read keeps the document and shows why in the status line.");

    std::cout << "Editor reload: files looked for on entry and Ctrl+L only (" << workspace.ChartFileLooks()
              << " looks); BG in, rewritten and out; YMP/YME read again, asked first with unsaved edits, kept on a "
                 "bad file passed."
              << std::endl;
}
