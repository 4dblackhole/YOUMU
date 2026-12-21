#include "EditorEditStressTests.h"
#include "EditorScene/Submodules/ComposeAutomationTrack.h"
#include "EditorScene/Submodules/Modes/EditorModeFactory.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoEditorTool.h"
#include "EditorTestScreen.h"
#include "Parsing/ChartParser.h"
#include "TestAssets.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include "../ChartFixtures.h"

using namespace PhantomCore;

namespace
{
    void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    // A long chart with many effects: notes on every eighth, a note speed change on every beat and a hit sound
    // volume on every measure, and one BPM change.
    constexpr int Measures = 520;
    constexpr int NotesPerMeasure = 8;
    constexpr int SpeedChangesPerMeasure = 4;
    constexpr int BpmChangeMeasure = 200;
    constexpr int AreaEvery = 10, AreaLength = 4;
    // A hit sound change on every beat, Don and Kat in turn.
    constexpr int HitSoundChangesPerMeasure = 4;
    // The rows Shift+click takes: the note speed changes of these measures (YME counts measures from 1).
    constexpr std::int64_t FirstDeleted = 70, LastDeleted = 500;
    constexpr int Rounds = 6;
    // A 60 Hz frame is 16.7 ms, and an edit and the frame that shows it must fit in one on a PC four times as slow as
    // the ones the tests run on. The median of each kind of edit must stay under half a frame here, leaving room for
    // a busy PC.
    constexpr double FrameMilliseconds = 1000.0 / 60;
    constexpr double MedianBudgetMilliseconds = FrameMilliseconds / 2;
    // Playback: the cursor moves one frame's time each frame from this measure on.
    constexpr std::int64_t PlayedFromMeasure = 100;
    constexpr int PlayedFrames = 120;
    // A range drag held still: the pointer stays on its grid tick this many frames.
    constexpr int HeldFrames = 60;
    // How many times the play sounds of the Audio tab (the preview's cues) are built.
    constexpr int PreviewBuilds = 5;

    [[nodiscard]] PatternDocument LongPattern()
    {
        std::string text = "Version: 1\n[Metadata]\nPattern Name: Stress\nBase BPM: 180\n[Difficulty]\nMode: Taiko\n"
                           "[Time Signature]\n0/1, #bpm 180\n";
        for (int measure = 0; measure < BpmChangeMeasure; ++measure)
            text += "--\n";
        text += "0/1, #bpm 240\n[Pattern]\n";
        for (int measure = 0; measure < Measures; ++measure)
        {
            for (int note = 0; note < NotesPerMeasure; ++note)
                text += std::to_string(note) + "/" + std::to_string(NotesPerMeasure) + ", " +
                        std::to_string(1 + note % 2) + ", 0, \n";
            text += "--\n";
        }
        auto parsed = ChartParser{}.ParsePattern(text, "stress.ymp");
        Check(parsed.Succeeded(), "The long pattern parses.");
        return parsed.document;
    }

    [[nodiscard]] EffectDocument ManyEffects()
    {
        std::string speed = "[Speed]\n", sounds = "[Sounds]\n";
        for (int measure = 1; measure <= Measures; ++measure)
        {
            for (int change = 0; change < SpeedChangesPerMeasure; ++change)
                speed += std::to_string(measure) + ", " + std::to_string(change) + "/" +
                         std::to_string(SpeedChangesPerMeasure) + ", #NoteSpeed, Value=" +
                         std::to_string(1 + (measure + change) % 7 * .125) + "\n";
            sounds += std::to_string(measure) + ", 0/1, #Volume HitSound, Value=" +
                      std::to_string(.5 + measure % 4 * .125) + "\n";
        }
        // Tick sound volume Areas: curves for the graphs between the point changes.
        for (int measure = 1; measure < Measures; measure += AreaEvery)
            sounds += std::to_string(measure) + ", 0/1, Area, " + std::to_string(measure + AreaLength) +
                      ", 0/1, #Volume TickSound, From=0.2, To=0.9, Curve=Linear\n";
        auto parsed = ChartParser{}.ParseEffect("Version: 1\n" + speed + sounds, "stress.yme");
        Check(parsed.Succeeded(), "The many effects parse.");
        auto effects = std::move(parsed.document);
        effects.hitSounds = {{"don", "don.wav"}, {"kat", "kat.wav"}};
        for (int measure = 0; measure < Measures; ++measure)
            for (int change = 0; change < HitSoundChangesPerMeasure; ++change)
            {
                const int key = 1 + change % 2;
                effects.hitSoundChanges.push_back(
                    {{measure, {change, HitSoundChangesPerMeasure}}, key == 1 ? "don" : "kat", key});
            }
        return effects;
    }

    using Clock = std::chrono::steady_clock;
    [[nodiscard]] double Milliseconds(const Clock::time_point from)
    {
        return std::chrono::duration<double, std::milli>(Clock::now() - from).count();
    }
    [[nodiscard]] double Median(std::vector<double> values)
    {
        std::ranges::sort(values);
        return values[values.size() / 2];
    }

    // One kind of edit: the time of each edit together with the frame that shows it.
    struct Timed
    {
        std::string name;
        std::vector<double> milliseconds;
    };

    // Every note of the document in time order: the same pointers after an edit mean the notes were kept.
    [[nodiscard]] std::vector<const CompiledPatternNote *> AllNotes(const IEditorDocument &document)
    {
        std::vector<const CompiledPatternNote *> notes;
        document.NotesInTimeRange(RhythmTime{-1'000'000'000}, RhythmTime{1'000'000'000'000}, notes);
        return notes;
    }
    // A track's value at `time` read the long way, every command up to it in turn: TrackValueAt must agree.
    [[nodiscard]] double LinearTrackValue(const ComposeAutomationTrack &track, EditorDisplayValues &values,
                                          const RhythmTime time, const double fallback)
    {
        double value = fallback;
        for (std::size_t i = 0; i < track.commands.size() && track.spans[i].first <= time; ++i)
        {
            const auto [begin, end] = track.spans[i];
            const auto &command = *track.commands[i];
            const bool inArea = command.endPosition.has_value() && time < end;
            if (inArea && end > begin)
                value = values.CurveValueAt(track.document, command,
                                            std::clamp(static_cast<double>((time - begin).count()) /
                                                           static_cast<double>((end - begin).count()),
                                                       0.0, 1.0));
            else
                value = command.endPosition ? command.endValue : command.beginValue;
        }
        return value;
    }

    // The track the workspace lends (built at the frame that drew it, or now) is the one a build from the document as it
    // is now makes: the lent tracks follow every edit.
    [[nodiscard]] bool LentAsBuilt(EditorWorkspace &workspace, const EffectCommandType type, const std::string_view target)
    {
        const auto &lent = workspace.AutomationTrack(type, target, target.empty());
        const auto built = BuildAutomationTrack(workspace.Document(), type, target, target.empty());
        return lent.commands == built.commands && lent.spans == built.spans;
    }

    [[nodiscard]] std::vector<double> Speeds(const IEditorDocument &document)
    {
        std::vector<double> speeds;
        for (const auto &note : document.Notes())
            speeds.push_back(note.scrollMultiplier);
        return speeds;
    }
}

void TestEditorEditStress(const EngineServices &services, TextCatalog &texts)
{
    const BuiltInAssets assets = InstallTestAssets();
    SkinSetSelection skin{assets};
    const UiFonts fonts{assets};
    const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
    auto state = std::make_unique<EditorWorkspace>(skin, CreateEditorMode("Taiko"),
                                                   MakeEditorPtr(LongPattern(), ManyEffects()));
    state->Initialize();
    const auto screen = std::make_unique<EditorTestScreen>(services, texts, std::move(state), skin, *theme);
    EditorWorkspace &workspace = screen->State();
    const IEditorDocument &document = workspace.Document();
    workspace.SelectTab(EditorTab::Compose);
    workspace.OpenPanel(EditorPanel::ScrollSpeed);
    screen->Frame();
    screen->Render();

    // The first or last speed change row of a measure.
    const auto rowAt = [&document](const std::int64_t measure, const bool last)
    {
        const auto &commands = document.Effects().commands;
        std::optional<std::size_t> found;
        for (std::size_t row = 0; row < commands.size(); ++row)
            if (commands[row].position.measure == measure - 1 && (last || !found))
                found = row;
        Check(found.has_value(), "The measure has speed changes.");
        return *found;
    };
    std::vector<Timed> timed{{"Delete", {}}, {"Undo", {}}, {"Redo", {}}};
    const auto step = [&](Timed &into, const auto &edit)
    {
        const auto from = Clock::now();
        edit();
        screen->Frame();
        screen->Render();
        into.milliseconds.push_back(Milliseconds(from));
    };
    const auto notes = AllNotes(document);
    const auto speeds = Speeds(document);
    const auto effects = ChartEditor::WriteEffects(document.Effects());
    const std::size_t count = document.Effects().commands.size();
    std::string deleted;
    for (int round = 0; round < Rounds; ++round)
    {
        Check(!workspace.SelectListRow(rowAt(FirstDeleted, false), false, false), "The first row is chosen.");
        Check(!workspace.SelectListRow(rowAt(LastDeleted, true), false, true), "Shift takes the rows between.");
        step(timed[0], [&] { Check(!workspace.DeleteSelection(), "Delete removes the rows."); });
        const auto expected = count - static_cast<std::size_t>((LastDeleted - FirstDeleted + 1) * SpeedChangesPerMeasure);
        Check(document.Effects().commands.size() == expected, "Delete removes the speed changes of the measures.");
        Check(AllNotes(document) == notes && Speeds(document) != speeds,
              "Deleting effects keeps the notes and changes their speeds.");
        Check(LentAsBuilt(workspace, EffectCommandType::NoteSpeed, {}), "The lent track follows the Delete.");
        if (round == 0)
            deleted = ChartEditor::WriteEffects(document.Effects());
        step(timed[1], [&] { workspace.Undo(); });
        Check(ChartEditor::WriteEffects(document.Effects()) == effects && Speeds(document) == speeds,
              "Undo brings the effects and the notes' speeds back exactly.");
        Check(AllNotes(document) == notes, "Undo of effects keeps the notes.");
        Check(LentAsBuilt(workspace, EffectCommandType::NoteSpeed, {}), "The lent track follows the Undo.");
        step(timed[2], [&] { workspace.Redo(); });
        Check(ChartEditor::WriteEffects(document.Effects()) == deleted && AllNotes(document) == notes,
              "Redo deletes the same rows again and keeps the notes.");
        Check(LentAsBuilt(workspace, EffectCommandType::NoteSpeed, {}), "The lent track follows the Redo.");
        step(timed[1], [&] { workspace.Undo(); });
    }

    // A timing row's Delete moves the notes after it, and its Undo brings them back.
    workspace.OpenPanel(EditorPanel::Timing);
    screen->Frame();
    const auto &timing = document.Timing();
    const auto bpm = std::ranges::find_if(timing, [](const auto &directive) {
        return directive.position.measure == BpmChangeMeasure && directive.type == TimingDirectiveType::Bpm;
    });
    Check(bpm != timing.end(), "The chart has its BPM change.");
    const auto later = [&document] {
        std::vector<const CompiledPatternNote *> found;
        document.NotesInMeasures(BpmChangeMeasure + 100, BpmChangeMeasure + 101, found);
        return found.front()->timing;
    };
    const RhythmTime before = later();
    Check(!workspace.SelectListRow(static_cast<std::size_t>(bpm - timing.begin()), false, false), "The BPM row is chosen.");
    Check(!workspace.DeleteSelection(), "Delete removes the BPM change.");
    screen->Frame();
    Check(document.Timing().size() == 1 && later() > before, "Without the faster BPM the later notes come later.");
    Check(LentAsBuilt(workspace, EffectCommandType::BusVolume, "TickSound"), "The lent track's times follow the BPM.");
    workspace.Undo();
    screen->Frame();
    Check(document.Timing().size() == 2 && later() == before && Speeds(document) == speeds,
          "Undo brings the BPM change and the notes' times back.");
    Check(LentAsBuilt(workspace, EffectCommandType::BusVolume, "TickSound"), "The lent track's times come back.");

    // A track's value, which the graphs read every few pixels, is the same as reading every command up to the time:
    // before the first, on each change, inside and after each Area, at every sixteenth of the chart.
    for (const auto &[type, target] : {std::pair{EffectCommandType::NoteSpeed, std::string_view{}},
                                       std::pair{EffectCommandType::BusVolume, std::string_view{"HitSound"}},
                                       std::pair{EffectCommandType::BusVolume, std::string_view{"TickSound"}}})
    {
        const auto &track = workspace.AutomationTrack(type, target, target.empty());
        Check(!track.commands.empty(), "The chart has changes of each track.");
        std::vector<RhythmTime> times{RhythmTime{-1}};
        for (const auto &[begin, end] : track.spans)
            times.insert(times.end(), {begin - RhythmTime{1}, begin, end});
        for (int sixteenth = 0; sixteenth < (Measures + 1) * 16; ++sixteenth)
            times.push_back(document.Timeline().Compile({sixteenth / 16, {sixteenth % 16, 16}}));
        auto &values = workspace.DisplayValues();
        Check(std::ranges::all_of(times, [&](const RhythmTime time) {
                  return TrackValueAt(track, values, time, -1) == LinearTrackValue(track, values, time, -1);
              }),
              "A track's value is the last change's by the time, as read change by change.");
    }

    // Playback moves the cursor every frame: the heads' values and the graphs are drawn again at each new time.
    workspace.OpenPanel(EditorPanel::ScrollSpeed);
    screen->Frame();
    timed.push_back({"Play", {}});
    const double start = static_cast<double>(document.Timeline().Compile({PlayedFromMeasure, {}}).count()) / 1000;
    for (int frame = 0; frame < PlayedFrames; ++frame)
        step(timed.back(), [&] { Check(!workspace.Seek(start + frame * FrameMilliseconds), "The cursor moves."); });

    // The hit sound row during playback: its graph's chips, its list's current rows and its head.
    workspace.OpenPanel(EditorPanel::HitSounds);
    screen->Frame();
    timed.push_back({"Play hit sounds", {}});
    for (int frame = 0; frame < PlayedFrames; ++frame)
        step(timed.back(), [&] { Check(!workspace.Seek(start + frame * FrameMilliseconds), "The cursor moves."); });

    // A range drag on the lane held still: the notes panel counts the selected notes only when the range changes.
    workspace.ClosePanel();
    workspace.SelectTool(SelectToolId);
    screen->Frame();
    const auto &centre = screen->View().Places().centre;
    const int y = static_cast<int>(centre.y + centre.height * .5F);
    const int from = static_cast<int>(centre.x + centre.width * .25F), to = static_cast<int>(centre.x + centre.width * .75F);
    screen->Down(from, y);
    screen->Hold(to, y);
    Check(!workspace.SelectedNoteIds().empty(), "The drag takes the notes of its range.");
    const auto heldFrom = workspace.Revisions().Of(EditorChange::Selection);
    timed.push_back({"Hold drag", {}});
    for (int frame = 0; frame < HeldFrames; ++frame)
    {
        const auto begin = Clock::now();
        screen->Hold(to, y);
        screen->Render();
        timed.back().milliseconds.push_back(Milliseconds(begin));
    }
    const auto heldChanges = workspace.Revisions().Of(EditorChange::Selection) - heldFrom;
    // Moved to another tick, the range and its notes change at once.
    screen->Hold(from, y);
    Check(workspace.Revisions().Of(EditorChange::Selection) == heldFrom + heldChanges + 1,
          "A drag moved to another grid tick selects its new range.");
    screen->Up(from, y);

    // The play sounds of the Audio tab, made again after an edit: every note's sound with the hit sound changes.
    std::vector<double> previews;
    for (int build = 0; build < PreviewBuilds; ++build)
    {
        const auto began = Clock::now();
        const auto markers = workspace.Mode().AudioMarkers(document);
        previews.push_back(Milliseconds(began));
        Check(!markers.error && markers.markers.size() == notes.size(), "Every note has its play sound.");
    }

    std::cout << "Editor edit stress (" << count << " effects, " << notes.size() << " notes), edit and frame median:";
    for (const auto &kind : timed)
        std::cout << ' ' << kind.name << ' ' << Median(kind.milliseconds) << " ms";
    std::cout << "; play sounds (" << document.Effects().hitSoundChanges.size() << " hit sound changes) "
              << Median(previews) << " ms" << std::endl;
    Check(heldChanges == 0, "A drag held on its grid tick selects nothing again.");
#if defined(NDEBUG) && !defined(__SANITIZE_ADDRESS__)
    // Only an optimized build without instrumentation is timed.
    for (const auto &kind : timed)
        Check(Median(kind.milliseconds) < MedianBudgetMilliseconds,
              kind.name + " of many effects and the frame after it take under half a frame.");
    Check(Median(previews) < MedianBudgetMilliseconds, "The play sounds of every note take under half a frame.");
#endif
}
