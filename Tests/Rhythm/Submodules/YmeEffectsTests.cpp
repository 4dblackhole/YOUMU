#include "../../ChartFixtures.h"
#include "Automation/AutomationCurves.h"
#include "Automation/AutomationFallback.h"
#include "Automation/EffectCommandKinds.h"
#include "Automation/InterpolationExpression.h"
#include "Automation/ScrollAutomation.h"
#include "ContractCases.h"
#include "Mode/Replay/ReplayPlayback.h"
#include "Mode/Submodules/AutomationPlayback.h"
#include "Taiko/Submodules/TaikoAudioPreview.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "TestSupport.h"
#include <format>
#include <limits>

namespace tests
{
    namespace
    {
        EffectDocument ParseRegressionEffects(std::string_view text)
        {
            const auto parsed = ChartParser{}.ParseEffect(text, "quality-regression.yme");
            Require(parsed.Succeeded(), "The regression fixture must pass load-time validation.");
            return parsed.document;
        }
        PatternDocument RegressionPattern()
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            return pattern;
        }
    } // namespace

    void TestMeasureLineScrollEffects()
    {
        auto pattern = RegressionPattern();
        pattern.notes = {{{4, {}}, 1}};
        pattern.timing = {{{0, {1, 2}}, TimingDirectiveType::DelayMilliseconds, 500}};
        const auto effects = ParseRegressionEffects(R"([Speed]
1,0/1,#ScrollSpeed,Value=2
1,0/1,Area,3,0/1,#NoteSpeed,From=1,To=0.25,Curve=Linear
5,0/1,#NoteSpeed,Value=1
)");
        auto loaded = TaikoMode{}.CreateSession(pattern, effects);
        Require(loaded.Succeeded(), "Measure-line scroll fixture must load.");
        auto &session = *loaded.session;
        const auto &lines = session.MeasureLines();
        Require(lines.size() >= 5 && lines[0].timing == RhythmTime{} && lines[1].timing == RhythmTime{2'500'000},
                "Measure lines must fix Separate at their compiled start, including delayed Area interpolation.");
        Require(std::abs(lines[1].scrollMultiplier - (1 - .75 * 2.5 / 4.5)) < 1e-12 &&
                    lines[2].scrollMultiplier == .25 && session.FindNotePresentation(1)->scrollMultiplier == 1,
                "Measure lines must fix Separate at their compiled start, including delayed Area interpolation.");
        Require(session.MinimumScrollMultiplier() <= .25 &&
                    std::abs(session.ScrollDistance(lines[1].timing, {}) - 5'000'000) < 1e-9,
                "Slow measure lines must extend the visible horizon and share Whole integration with notes.");
        // A chart cannot bring a bar multiplier that does not scroll: the YME parser refuses a value that is not finite
        // (EffectParser), and the session build refuses a curve that is not positive and finite at a bar
        // (ScrollSpeedAt, TestNoteSpeedFaultDiagnostic). One that reaches the session anyway is a caller's bug and ends
        // the process.
        const auto nanSpeed = ChartParser{}.ParseEffect("[Speed]\n1,0/1,#NoteSpeed,Value=nan\n", "nan.yme");
        Require(!nanSpeed.Succeeded() && !nanSpeed.diagnostics.empty() &&
                    nanSpeed.diagnostics.front().message.find("Effect value must be finite.") != std::string::npos,
                "A YME scroll speed that is not a number must be refused when the file loads.");
        RequireContractFailure("non-finite-measure-line",
                               "Measure-line scroll multiplier must be positive and finite.");

        pattern.timing = {{{1, {1, 4}}, TimingDirectiveType::DelayMilliseconds, -1500}};
        pattern.notes = {{{1, {1, 4}}, 1}, {{2, {}}, 1}};
        const auto clipped = ParseRegressionEffects("[Speed]\n2,1/4,#NoteSpeed,Value=3\n");
        loaded = TaikoMode{}.CreateSession(pattern, clipped);
        Require(loaded.Succeeded(), "Clipped measure-line fixture must load.");
        const auto &line = loaded.session->MeasureLines()[1];
        Require(line.timing == RhythmTime{1'000'000} && line.scrollMultiplier == 3 &&
                    loaded.session->FindNotePresentation(1)->scrollMultiplier == line.scrollMultiplier,
                "A clipped bar and note at its surviving source start must use identical note speed.");
    }

    void BreakNonFiniteMeasureLine()
    {
        PlaySession session;
        session.SetMeasureLines({{RhythmTime{}, std::numeric_limits<double>::quiet_NaN()}});
    }

    void TestDelayEffectTimeConsistency()
    {
        auto pattern = RegressionPattern();
        pattern.patternOffsetMilliseconds = 125;
        pattern.timing = {{{0, {1, 2}}, TimingDirectiveType::Bpm, 240},
                          {{0, {1, 2}}, TimingDirectiveType::DelayMilliseconds, 300},
                          {{0, {1, 2}}, TimingDirectiveType::DelayMilliseconds, 50},
                          {{0, {3, 4}}, TimingDirectiveType::DelayMilliseconds, -100},
                          {{1, {}}, TimingDirectiveType::Bpm, 180},
                          {{1, {}}, TimingDirectiveType::MeasureLength, 0, {3, 4}}};
        pattern.notes = {{{0, {1, 4}}, 1}, {{0, {1, 2}}, 2}, {{0, {3, 4}}, 1}, {{2, {}}, 1}};
        const auto effects = ParseRegressionEffects(R"([Interpolation]
Ramp: From+(To-From)*u
[HitSounds]
1: hit.wav
[Speed]
1,1/4,Area,2,1/4,#NoteSpeed,From=1,To=3,Curve=Ramp
[Sounds]
1,1/4,Area,2,1/4,#Volume HitSound,From=0.2,To=0.8,Curve=Ramp
1,3/4,#HitSound Don 1
[Zone]
1,3/4,#Highlight ON
)");
        auto editor = MakeEditor(pattern, effects);
        auto loaded = TaikoMode{}.CreateSession(pattern, effects);
        Require(loaded.Succeeded(), "The mixed BPM/signature/delay effect fixture must load.");
        const auto &timeline = editor.Timeline();
        Require(timeline.Compile({0, {1, 2}}) == RhythmTime{1'475'000} &&
                timeline.Compile({0, {3, 4}}) == RhythmTime{1'625'000} &&
                timeline.Compile({1, {}}) == RhythmTime{1'875'000},
                "Every BPM prefix and measure time must include prior delays exactly once.");
        Require(timeline.Compile({2, {}}) == RhythmTime{2'875'000},
                "Every BPM prefix and measure time must include prior delays exactly once.");
        const auto compiled = timeline.CompileEffects(effects);
        Require(compiled[0].timing == RhythmTime{625'000} &&
                    compiled[0].duration == RhythmDuration{1'583'333},
                "YME Area endpoints must use delayed real time while retaining their musical source.");
        const double u = 850'000.0 / 1'583'333.0;
        Require(
            std::abs(editor.Notes()[1].scrollMultiplier - (1 + 2 * u)) < 1e-12 &&
                std::abs(std::get<double>(timeline.TryEffectValueAt(effects, EffectCommandType::BusVolume,
                                                                    {0, {1, 2}})) -
                         (.2 + .6 * u)) < 1e-12,
            "Note speed and authored interpolation must evaluate actual elapsed microseconds, not beat ratios.");
        AutomationPlayback automation(*loaded.session);
        const auto &values = automation.Evaluate(RhythmTime{1'475'000});
        const auto volume = std::ranges::find(values, std::string("HitSound"), &AutomationValue::target);
        Require(volume != values.end() && std::abs(volume->value - (.2 + .6 * u)) < 1e-12 &&
                !automation.IsHighlightActive(RhythmTime{1'624'999}),
                "Runtime volume and zone changes must follow the same delayed endpoint times as the editor.");
        Require(automation.IsHighlightActive(RhythmTime{1'625'000}),
                "Runtime volume and zone changes must follow the same delayed endpoint times as the editor.");
        RequireEdit(editor.ReplaceTiming({}));
        Require(std::abs(EffectValueOf(editor, EffectCommandType::NoteSpeed, {0, {1, 2}}) - 1.5) < 1e-12,
                "Timing replacement must rebuild the compiled effect lookup together with note times.");

        // A valid negative delay may cross an earlier effect, without crossing a source note.
        pattern = RegressionPattern();
        pattern.timing = {{{0, {3, 4}}, TimingDirectiveType::DelayMilliseconds, -750}};
        pattern.notes = {{{0, {}}, 1}, {{0, {3, 4}}, 1}};
        const auto reordered = ParseRegressionEffects(R"([Speed]
1,1/2,#NoteSpeed,Value=2
[Zone]
1,1/2,#Syncopation ON
)");
        auto moved = MakeEditor(pattern, reordered);
        loaded = TaikoMode{}.CreateSession(pattern, reordered);
        Require(loaded.Succeeded() && moved.Notes().back().timing == RhythmTime{750'000} &&
                moved.Notes().back().scrollMultiplier == 1,
                "An effect whose real start is still in the future must not apply merely because its beat is earlier.");
        Require(loaded.session->MinimumScrollMultiplier() == 1 &&
                EffectValueOf(moved, EffectCommandType::NoteSpeed, {0, {3, 4}}) == 1 &&
                !moved.Timeline().FindEffectAt(reordered, EffectCommandType::SyncopationZone, {0, {3, 4}}),
                "An effect whose real start is still in the future must not apply merely because its beat is earlier.");
        RequireEdit(moved.ReplaceTiming({}));
        Require(moved.Notes().back().scrollMultiplier == 2,
                "Removing delay must restore the effect's real-time ordering.");
        RequireEdit(moved.ReplaceEffects(reordered));
        const auto copied = moved;
        Require(copied.Notes().back().scrollMultiplier == 2 &&
                    EffectValueOf(copied, EffectCommandType::NoteSpeed, {0, {3, 4}}) == 2,
                "Effect replacement/copy must preserve ownership of the compiled-time lookup pointers.");
    }

    void TestNegativeDelayLongsAndAreas()
    {
        auto pattern = RegressionPattern();
        pattern.timing = {{{1, {1, 4}}, TimingDirectiveType::DelayMilliseconds, -1500}};
        const std::array<std::pair<MusicalPosition, MusicalPosition>, 5> endpoints{{
            {{0, {3, 4}}, {1, {3, 4}}}, // masked head, surviving tail
            {{0, {1, 4}}, {0, {3, 4}}}, // masked tail
            {{0, {3, 4}}, {1, {}}},     // both masked
            {{0, {1, 2}}, {1, {1, 4}}}, // equal compiled endpoints
            {{0, {3, 4}}, {1, {1, 4}}}  // reversed compiled endpoints
        }};
        for (int type : {11, 12, 13, 14, 15, 16, 17})
            for (std::size_t i = 0; i < endpoints.size(); ++i)
            {
                const auto [begin, end] = endpoints[i];
                pattern.notes = {{begin, type, 1, {}, {"HitCount=2", "TickDivision=16", "Action=Kat"}, {}, 10},
                                 {end, type, 2, {}, {}, {}, 11}};
                auto editor = MakeEditor(pattern);
                const auto playable = PlayableInSourceOrder(editor.Notes(), editor.Timeline());
                auto loaded = TaikoMode{}.CreateSession(pattern);
                Require(loaded.Succeeded(), "All Taiko long types must support negative-delay endpoint rules.");
                const auto &notes = loaded.session->Gear().Lanes().front().Notes();
                const auto preview = BuildTaikoAudioPreview(pattern, {}, editor.Timeline(), editor.Notes()).cues;
                if (i == 4)
                {
                    Require(playable.empty() && notes.empty() && preview.empty(),
                            "Only reversed compiled longs disappear, while both authored endpoints remain saved.");
                    Require(editor.Pattern().notes.size() == 2,
                            "Only reversed compiled longs disappear, while both authored endpoints remain saved.");
                    continue;
                }
                const auto oldHeadTime = editor.Timeline().Compile(begin), oldTailTime = editor.Timeline().Compile(end);
                Require(playable.size() == 2 && notes.size() == 1 && notes.front().Timing() == oldHeadTime,
                        "Masked/equal long endpoints must keep their historical time in play, editor and preview.");
                Require(loaded.session->FindNotePresentation(notes.front().Id())->endTime == oldTailTime &&
                        std::ranges::any_of(preview, [&](const auto &cue) { return cue.time == oldHeadTime; }),
                        "Masked/equal long endpoints must keep their historical time in play, editor and preview.");
            }
        // Auto-count longs also remain valid when their entire source body is cut.
        pattern.notes = {{{0, {1, 2}}, 11, 1}, {{1, {1, 4}}, 11, 2}};
        Require(TaikoMode{}.CreateSession(pattern).Succeeded(),
                "A zero-length retained auto-count roll must keep a valid minimum hit requirement.");

        pattern.notes = {{{1, {3, 4}}, 1}};
        const auto effects = ParseRegressionEffects(R"([HitSounds]
1: old.wav
2: overwritten.wav
3: new.wav
[Speed]
1,3/4,Area,2,3/4,#NoteSpeed,From=1,To=3,Curve=Linear
1,3/4,Area,2,1/4,#ScrollSpeed,From=1,To=2,Curve=Linear
1,3/4,#NoteSpeed,Value=4
[Sounds]
1,1/2,Area,2,1/4,#Volume HitSound,From=0.2,To=0.8,Curve=Linear
1,1/4,Area,1,3/4,#Volume TickSound,From=0.3,To=0.9,Curve=Linear
1,1/4,#HitSound Don 1
1,3/4,#HitSound Don 2
2,1/4,#HitSound Don 3
[Zone]
1,3/4,#Highlight ON
1,3/4,#Syncopation ON
)");
        auto editor = MakeEditor(pattern, effects);
        const auto compiled = editor.Timeline().CompileEffects(effects);
        auto loaded = TaikoMode{}.CreateSession(pattern, effects);
        Require(loaded.Succeeded() && compiled.size() == 3 && loaded.session->Effects().size() == compiled.size(),
                "Areas retain masked endpoints, reversed Areas disappear, and masked point commands disappear.");
        const auto equal = std::ranges::find(
            compiled, EffectCommandType::BusVolume, [](const auto &effect)
            { return EffectTarget(effect.command) == "HitSound" ? effect.command.Type() : EffectCommandType::Custom; });
        Require(equal != compiled.end() && equal->duration == RhythmDuration{},
                "An Area whose compiled endpoints are equal must remain an instantaneous change.");
        AutomationPlayback automation(*loaded.session);
        Require(EffectValueOf(editor, EffectCommandType::NoteSpeed, {1, {3, 4}}) == 3 &&
                    loaded.session->FindNotePresentation(1)->scrollMultiplier == 3 &&
                    !automation.IsHighlightActive(RhythmTime{3'000'000}),
                "Retained Areas and excluded point state must agree between editor and gameplay.");
        const auto hit = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{2'000'000});
        const auto preview = BuildTaikoAudioPreview(pattern, effects, editor.Timeline(), editor.Notes()).cues;
        Require(!hit.audioCues.empty() && hit.audioCues.front().sound == "Chart.HitSound.3" && preview.size() == 1,
                "A masked hit-sound change must not override the surviving point in play or audio preview.");
        Require(preview.front().sound == hit.audioCues.front().sound,
                "A masked hit-sound change must not override the surviving point in play or audio preview.");
        const auto copy = editor;
        Require(EffectValueOf(copy, EffectCommandType::NoteSpeed, {1, {3, 4}}) == 3,
                "Copying must preserve ownership of the retained Area's indexed command.");
        RequireEdit(editor.ReplaceTiming({}));
        Require(editor.Timeline().CompileEffects(editor.Effects()).size() == effects.commands.size(),
                "Removing the cut must restore all authored Areas and point commands.");
        RequireEdit(editor.ReplaceTiming(pattern.timing));
        RequireEdit(editor.ReplaceEffects(effects));
        Require(editor.Timeline().CompileEffects(editor.Effects()).size() == 3 &&
                    EffectValueOf(editor, EffectCommandType::NoteSpeed, {1, {3, 4}}) == 3,
                "Timing/effect replacement must recompute Area validity and point visibility atomically.");
    }

    void TestRuntimeAutomationRecovery()
    {
        const auto effects = ParseRegressionEffects(R"([Interpolation]
Singular: 1/(u-0.1)^2
[Sounds]
1,0/1,Area,2,0/1,#Volume HitSound,From=1,To=1,Curve=Singular
1,0/1,Area,2,0/1,#Volume TickSound,From=0,To=1,Curve=Linear
2,0/1,Area,3,0/1,#Volume HitSound,From=2,To=2,Curve=Singular
)");
        auto loaded = TaikoMode{}.CreateSession(RegressionPattern(), effects);
        Require(loaded.Succeeded(), "An unsampled singularity must exercise runtime recovery.");
        auto &session = *loaded.session;
        AutomationPlayback automation(session);
        const auto volume = [&automation](long long time, std::string_view target)
        {
            for (const auto &value : automation.Evaluate(RhythmTime{time}))
                if (value.target == target)
                    return value.value;
            throw std::runtime_error("Missing effect track.");
        };
        Require(std::abs(volume(100'000, "HitSound") - 400) < 1e-8, "Capture the last valid value.");
        Require(std::abs(volume(200'000, "HitSound") - 400) < 1e-8 &&
                    std::abs(volume(200'000, "TickSound") - .1) < 1e-12,
                "A failing track must retain its value while another track continues.");
        Require(automation.Error().find("quality-regression.yme:4") != std::string_view::npos,
                "The visible error must identify the authored command.");
        Require(!automation.IsHighlightActive(RhythmTime{200'000}),
                "Other consumers must reuse the safe cached result.");
        Require(std::abs(volume(400'000, "HitSound") - 100) < 1e-8 && !automation.Error().empty(),
                "Valid samples must resume while retaining the diagnostic until reset.");
        Require(std::abs(volume(2'200'000, "HitSound") - 100) < 1e-8,
                "A replacement command on the same track must retain the track's prior normal value on failure.");
        // The history is the attempt's: a pause and a resume keep it, even one that moves the clock back; a rewind,
        // a Debug seek back, a replay's jump back and a restart clear it before the next call.
        session.RecordPause(RhythmTime{2'200'000}, true);
        session.RecordResume(RhythmTime{2'200'000}, RhythmTime{100'000});
        Require(!automation.Error().empty() && std::abs(volume(200'000, "HitSound") - 100) < 1e-8,
                "Pause and resume keep the error and the track's last valid value.");
        session.Rewind(RhythmTime{200'000}, RhythmTime{100'000});
        Require(automation.Error().empty(), "A rewind clears the error before the next evaluation.");
        Require(volume(200'000, "HitSound") == 1 && !automation.Error().empty(),
                "After a rewind a failing first sample uses the From anchor and reports again.");
        Require(std::abs(volume(400'000, "HitSound") - 100) < 1e-8, "The track takes valid samples again.");
        session.RewindJudgements(RhythmTime{100'000});
        Require(automation.Error().empty() && volume(200'000, "HitSound") == 1,
                "A Debug seek back clears the history as a rewind does.");
        static_cast<void>(volume(400'000, "HitSound"));
        ReplayPlayback replay({{RhythmTime{100'000}, {AttemptClock{RhythmTime{100'000}, {}}}},
                               {RhythmTime{400'000}, {AttemptClock{RhythmTime{400'000}, {}}}}});
        replay.MoveTo(session, RhythmTime{400'000});
        Require(!automation.Error().empty() && std::abs(volume(200'000, "HitSound") - 100) < 1e-8,
                "Replay steps forward keep the history.");
        replay.MoveTo(session, RhythmTime{100'000});
        Require(automation.Error().empty() && volume(200'000, "HitSound") == 1,
                "A replay's jump back clears the history.");
        static_cast<void>(volume(400'000, "HitSound"));
        session.Reset();
        Require(automation.Error().empty() && volume(200'000, "HitSound") == 1,
                "Reset clears history; first-sample failure uses the validated From anchor.");
        Require(!session.SetEffects({}), "Effects without a scroll speed track always compile.");
        Require(automation.Error().empty() && automation.Evaluate({}).empty(),
                "Replacing tracks must discard all previous history and errors.");

        const auto negative = ParseRegressionEffects(R"([Interpolation]
NarrowDip: (u-0.1)^2-0.000001
[Sounds]
1,0/1,Area,2,0/1,#Volume HitSound,From=1,To=1,Curve=NarrowDip
)");
        loaded = TaikoMode{}.CreateSession(RegressionPattern(), negative);
        Require(loaded.Succeeded(), "A narrow negative dip must pass sampling and be guarded at runtime.");
        AutomationPlayback negativeAutomation(*loaded.session);
        const auto good = negativeAutomation.Evaluate(RhythmTime{100'000}).front().value;
        Require(negativeAutomation.Evaluate(RhythmTime{200'000}).front().value == good &&
                    !negativeAutomation.Error().empty(),
                "Finite but semantically invalid values must also retain the last valid value.");
    }

    namespace
    {
        // Note speed curves that fail only at u = 0.3, which no load-time sample (u = k/128) hits: Spike is
        // infinite there and Dip is negative there. At 120 BPM, u = 0.3 of a one-measure Area is 600 ms into it.
        constexpr std::string_view UnsampledSpeedFailures = R"([Interpolation]
Spike: 1+1/(u-0.3)^2
Dip: (u-0.3)^2-0.000001
[Speed]
1,0/1,Area,2,0/1,#NoteSpeed,From=2,To=2,Curve=Spike
2,0/1,Area,3,0/1,#NoteSpeed,From=3,To=3,Curve=Dip
)";
    } // namespace

    void TestEditorCurveFallback()
    {
        const auto effects = ParseRegressionEffects(UnsampledSpeedFailures);
        auto editor = MakeEditor(RegressionPattern(), effects);
        EditorDisplayValues display;
        const MusicalPosition good{0, {1, 5}}, singular{0, {3, 10}};
        Require(display.Error(editor).empty() &&
                    display.EffectValueAt(editor, EffectCommandType::NoteSpeed, singular) == 2,
                "A curve with no value before any good sample must show its From value without throwing.");
        Require(display.Error(editor).find("quality-regression.yme:5") == 0 &&
                    display.Error(editor).ends_with("Interpolation result must be finite."),
                "The display must keep the failure with the curve's YME line.");
        const double spike = 1 + 1 / ((.2 - .3) * (.2 - .3));
        Require(std::abs(display.EffectValueAt(editor, EffectCommandType::NoteSpeed, good) - spike) < 1e-9 &&
                    std::abs(display.EffectValueAt(editor, EffectCommandType::NoteSpeed, singular) - spike) < 1e-9,
                "A curve with no value must show its last good value.");
        const auto &command = editor.Effects().commands.front();
        Require(display.CurveValueAt(editor, command, .3) == 2 &&
                    std::abs(display.CurveValueAt(editor, command, .2) - spike) < 1e-9 &&
                    std::abs(display.CurveValueAt(editor, command, .3) - spike) < 1e-9,
                "A curve sampled by progress must fall back the same way.");

        // A copy is another document: it has a display of its own, which starts empty.
        const auto copied = editor;
        EditorDisplayValues copiedDisplay;
        Require(copiedDisplay.Error(copied).empty() &&
                    copiedDisplay.EffectValueAt(copied, EffectCommandType::NoteSpeed, {1, {3, 10}}) == 3,
                "A finite value the effect rules reject must fall back like a non-finite one, in a fresh copy.");
        Require(copiedDisplay.Error(copied).find("quality-regression.yme:6") == 0 &&
                    copiedDisplay.Error(copied).ends_with("Scroll speed must be positive."),
                "The copy must keep its own first failure.");

        AutomationFallback fallback;
        const auto &timeline = editor.Timeline();
        const auto &document = editor.Effects();
        Require(timeline.EffectValueAt(document, EffectCommandType::NoteSpeed, singular, fallback) == 2 &&
                    std::abs(timeline.EffectValueAt(document, EffectCommandType::NoteSpeed, good, fallback) - spike) < 1e-9 &&
                    std::abs(timeline.EffectValueAt(document, EffectCommandType::NoteSpeed, singular, fallback) - spike) < 1e-9,
                "The timeline lookup must take the caller's fallback memory instead of throwing.");
        Require(fallback.Error().find("quality-regression.yme:5") == 0, "The caller's memory must keep the failure.");

        // Failure, then an edit, then a good value again: the edit changes the document's Revision, so the display
        // forgets the old commands' values and failure, and shows the From value of the curve again.
        const std::uint64_t before = editor.Revision();
        RequireEdit(editor.ReplaceEffects(effects));
        Require(editor.Revision() != before, "An edit moves the document's Revision on.");
        Require(display.Error(editor).empty(), "After an edit the display reports no failure until it draws again.");
        Require(display.EffectValueAt(editor, EffectCommandType::NoteSpeed, singular) == 2,
                "An edit must forget the old commands' values: the curve shows its From value, not the old last good one.");
        Require(display.Error(editor).find("quality-regression.yme:5") == 0,
                "The failure of the new draw is kept for the new revision.");
        Require(std::abs(display.EffectValueAt(editor, EffectCommandType::NoteSpeed, good) - spike) < 1e-9,
                "After the edit the curve has a good value to show again.");
    }

    void TestNoteSpeedFaultDiagnostic()
    {
        const auto effects = ParseRegressionEffects(UnsampledSpeedFailures);
        const auto failsAtLine5 = [](const ModeLoadResult &loaded)
        {
            if (loaded.Succeeded() || loaded.session || loaded.diagnostics.size() != 1)
                return false;
            const auto &diagnostic = loaded.diagnostics.front();
            return diagnostic.location.file == "quality-regression.yme" && diagnostic.location.line == 5 &&
                   diagnostic.message == "Interpolation result must be finite.";
        };
        auto pattern = RegressionPattern();
        pattern.notes = {{{0, {3, 10}}, 1}};
        Require(failsAtLine5(TaikoMode{}.CreateSession(pattern, effects)),
                "A NoteSpeed curve with no value at a note must fail the load with an Error at its YME line.");

        // The same curve moved so that u = 0.3 falls on measure 2's start (2 s) and no note.
        auto measureStart = effects;
        measureStart.commands.erase(measureStart.commands.begin() + 1);
        measureStart.commands.front().position = {0, {2, 5}};
        measureStart.commands.front().endPosition = MusicalPosition{2, {2, 5}};
        pattern.notes = {{{3, {}}, 1}};
        Require(failsAtLine5(TaikoMode{}.CreateSession(pattern, measureStart)),
                "A NoteSpeed curve with no value at a measure start must fail the load with an Error at its YME line.");
        Require(TaikoMode{}.CreateSession(pattern, effects).Succeeded(),
                "The same curves away from their failing points must still load.");
    }

    void TestEditorCompiledSpeedBounds()
    {
        const auto effects = ParseRegressionEffects(R"([Interpolation]
Dip: 1-3*u*(1-u)
[Speed]
1,0/1,Area,9,0/1,#NoteSpeed,From=1,To=1,Curve=Dip
)");
        auto pattern = RegressionPattern();
        pattern.notes.push_back({{4, {}}, 1});
        auto editor = MakeEditor(pattern, effects);
        auto loaded = TaikoMode{}.CreateSession(pattern, effects);
        Require(loaded.Succeeded() && editor.MinimumScrollMultiplier() == .25 &&
                    loaded.session->MinimumScrollMultiplier() == .25,
                "A custom curve minimum at an actual note must match gameplay, not its endpoints.");
    const auto end = RhythmTime{
        static_cast<long long>((1848 - 230 + 110) / (.0004896 * editor.MinimumScrollMultiplier()))};
        Require(NotesInTimeRange(editor, {}, end).size() == 1,
                "The slow note at 8s must be retained in the visible realtime query.");
        auto copied = editor;
        Require(copied.MinimumScrollMultiplier() == .25, "Copy must rebuild the speed index.");
        const auto id = editor.Notes().front().note.sourceOrder;
        editor.DeleteNote(id);
        Require(editor.MinimumScrollMultiplier() == 1, "Deleting the minimum-speed note must update the index.");
        RequireEdit(editor.AddNote({4, {}}, 1));
        Require(editor.MinimumScrollMultiplier() == .25, "Insertion must index the compiled speed.");
        auto changed = effects;
        changed.interpolations.at("Dip") = "1";
        RequireEdit(editor.ReplaceEffects(changed));
        Require(editor.MinimumScrollMultiplier() == 1, "Replacing formulas must replace cached note speeds.");
        RequireEdit(editor.ReplaceEffects(effects));
        RequireEdit(editor.ReplaceTiming({{{2, {}}, TimingDirectiveType::Bpm, 240}}));
        Require(editor.MinimumScrollMultiplier() == editor.Notes().front().scrollMultiplier &&
                    editor.MinimumScrollMultiplier() != .25,
                "Tempo edits must rebuild time-dependent note speed bounds transactionally.");
    }

    // Each kind holds only its own data, keeps its tag, and comes back from a file as it was.
    void TestEffectKinds()
    {
        for (std::size_t index = 0; index < std::variant_size_v<EffectKind>; ++index)
        {
            const auto type = static_cast<EffectCommandType>(index);
            EffectCommand command;
            command.kind = MakeEffectKind(type);
            Require(command.Type() == type, "A made kind must keep its tag.");
            const bool hasBus = EffectBus(command.kind).has_value();
            SetEffectBus(command.kind, "Music");
            Require(command.Type() == type && EffectBus(command.kind).has_value() == hasBus,
                    "A bus must not change the kind.");
            Require(EffectTarget(command).empty() == !hasBus, "Only a kind with a bus has a target.");
            Require(!hasBus || EffectTarget(command) == "Music", "A kind with a bus must take it.");
        }
        Require(MakeEffectKind(static_cast<EffectCommandType>(200)).index() ==
                    static_cast<std::size_t>(EffectCommandType::Custom),
                "A tag outside the enum is Custom.");
        Require(std::holds_alternative<AutomationCurve>(CurveNamed("Linear")) && CurveName(CurveNamed("Harmonic")) == "Harmonic",
                "A built-in curve name selects the built-in curve.");
        Require(std::holds_alternative<NamedCurve>(CurveNamed("Smoothstep")) && CurveName(CurveNamed("Mine")) == "Mine" &&
                    CurveName(AutomationCurve::Step).empty(),
                "Another name is one the file defines.");
        const std::string text = "[Interpolation]\nMine: From+(To-From)*u\n[Speed]\n1,0/1,#ScrollSpeed,Value=2\n"
                                 "2,0/1,Area,3,0/1,#NoteSpeed,From=1,To=2,Curve=Mine\n1,0/1,#NoteSpeed,Value=0.5\n"
                                 "4,0/1,Area,5,0/1,#ScrollSpeed,From=1,To=3,Curve=Linear\n"
                                 "1,0/1,#OverallSpeed,Value=1.5\n"
                                 "2,0/1,Area,3,0/1,#OverallSpeed,From=2,To=0.5,Curve=Mine\n"
                                 "[Sounds]\n1,0/1,#Volume TickSound,Value=0.5\n1,0/1,#ReverbSend Music,Value=0.25\n"
                                 "1,0/1,Area,2,0/1,#LowPassCutoff UI,From=800,To=20000,Curve=Exponential\n"
                                 "1,0/1,#HighPassCutoff HitSound,Value=100\n[Zone]\n1,0/1,#Syncopation ON, Exclude=1|4\n"
                                 "2,0/1,#Syncopation OFF\n1,0/1,#Highlight ON\n1,0/1,#MeasureLineVisible,Value=0\n";
        const auto first = ParseRegressionEffects(text);
        const auto again = ParseRegressionEffects(ChartEditor::WriteEffects(first));
        Require(first.commands.size() == 14 && again.commands.size() == first.commands.size(),
                "Every effect must be written.");
        const std::string written = ChartEditor::WriteEffects(first);
        Require(written.find("#ScrollSpeed,") != std::string::npos && written.find("#NoteSpeed,") != std::string::npos &&
                    written.find("#OverallSpeed,") != std::string::npos,
                "The three speeds are written under their own names, without a target.");
        for (std::size_t i = 0; i < first.commands.size(); ++i)
        {
            const auto &before = first.commands[i];
            const auto after = std::ranges::find_if(again.commands, [&before](const auto &command) {
                return command.Type() == before.Type() && command.position == before.position;
            });
            Require(after != again.commands.end() && EffectTarget(*after) == EffectTarget(before),
                    "A written effect must come back as the same kind on the same target.");
            Require(after->beginValue == before.beginValue && after->endValue == before.endValue &&
                        CurveName(after->curve) == CurveName(before.curve),
                    "A written effect must keep its values and curve.");
            const auto *const zone = std::get_if<SyncopationZoneEffect>(&before.kind);
            const auto *const writtenZone = std::get_if<SyncopationZoneEffect>(&after->kind);
            Require((zone == nullptr) == (writtenZone == nullptr), "Only a syncopation zone has excluded divisions.");
            Require(zone == nullptr || zone->excludedDivisions == writtenZone->excludedDivisions,
                    "A syncopation zone must keep its excluded divisions.");
        }
    }

    void TestEffectValidationConsistency()
    {
        const auto pattern = RegressionPattern();
        const auto base = ParseRegressionEffects("[Sounds]\n1,0/1,#Volume HitSound,Value=1\n");
        std::vector<EffectDocument> invalid;
        invalid.push_back(base);
        invalid.back().commands.front().beginValue = invalid.back().commands.front().endValue = -1;
        invalid.push_back(base);
        SetEffectBus(invalid.back().commands.front().kind, "Music");
        invalid.push_back(base);
        invalid.back().commands.front().position.fraction = {1, 1};
        invalid.push_back(base);
        invalid.back().commands.front().durationMilliseconds = -1;
        invalid.push_back(base);
        invalid.back().commands.front().durationMilliseconds = std::numeric_limits<double>::max();
        invalid.push_back(base);
        invalid.back().commands.front().endValue = std::numeric_limits<double>::quiet_NaN();
        for (const auto &effects : invalid)
        {
            const bool rejected = std::holds_alternative<EditError>(ChartEditor::TryCreate(pattern, effects));
            Require(rejected && !TaikoMode{}.CreateSession(pattern, effects).Succeeded(),
                    "Editor and direct gameplay construction must reject the same invalid effect data.");
        }
        auto effects = ParseRegressionEffects(R"([Interpolation]
Ramp: From+(To-From)*u
[Sounds]
1,0/1,Area,2,0/1,#Volume HitSound,From=0,To=1,Curve=Ramp
)");
        effects.interpolations.at("Ramp") = "From+(To-From)*u*u";
        auto editor = MakeEditor(pattern, effects);
        auto loaded = TaikoMode{}.CreateSession(pattern, effects);
        Require(loaded.Succeeded() && EffectValueOf(editor, EffectCommandType::BusVolume, {0, {1, 2}}) == .25 &&
                    AutomationPlayback(*loaded.session).Evaluate(RhythmTime{1'000'000}).front().value == .25,
                "Editor and gameplay must recompile edited formulas from the same document.");
    }

    // Each rejected YME line is one diagnostic on its own line with the words the editor shows, and the lines after
    // it still read.
    void TestYmeLineDiagnostics()
    {
        struct Case
        {
            std::string_view text;
            std::string_view message;
            std::size_t line;
        };
        constexpr std::string_view speed = "[Speed]\n";
        constexpr std::string_view sounds = "[Sounds]\n";
        constexpr std::string_view zone = "[Zone]\n";
        const std::vector<std::pair<std::string_view, Case>> cases{
            {speed, {"1,0/4", "An effect requires measure, N/D and command.", 3}},
            {speed, {"0,0/4,#ScrollSpeed,Value=1", "Expected a one-based measure and N/D position.", 3}},
            {speed, {"1,0/4,Area,2,0/4", "Area requires end measure, N/D and command.", 3}},
            {speed, {"1,0/4,Area,x,0/4,#ScrollSpeed,From=1,To=2,Curve=Linear",
                     "Expected a one-based measure and N/D position.", 3}},
            {speed, {"2,0/4,Area,1,0/4,#ScrollSpeed,From=1,To=2,Curve=Linear",
                     "Area end must follow its start.", 3}},
            {speed, {"1,0/4,#ScrollSpeed extra more,Value=1", "Unexpected effect command argument.", 3}},
            {speed, {"1,0/4,#ScrollSpeed BMS,Value=1", "Speed effects take no target.", 3}},
            // The old names (#ScrollSpeed Whole, #ScrollSpeed Separate) are not read.
            {speed, {"1,0/4,#ScrollSpeed Whole,Value=1", "Speed effects take no target.", 3}},
            {speed, {"1,0/4,#ScrollSpeed Separate,Value=1", "Speed effects take no target.", 3}},
            {speed, {"1,0/4,#NoteSpeed Separate,Value=1", "Speed effects take no target.", 3}},
            {speed, {"1,0/4,#NoteSpeed,Value=0", "Scroll speed must be positive.", 3}},
            {speed, {"1,0/4,Area,2,0/4,#OverallSpeed,From=1,To=-1,Curve=Linear", "Scroll speed must be positive.", 3}},
            {sounds, {"1,0/4,#OverallSpeed,Value=1", "Unknown command or wrong effect section.", 3}},
            {speed, {"1,0/4,#ScrollSpeed,Value", "Effect options require Name=Value.", 3}},
            {speed, {"1,0/4,#ScrollSpeed,Value=1,Value=2", "Duplicate effect option.", 3}},
            {speed, {"1,0/4,#ScrollSpeed,Value=x", "Effect value must be finite.", 3}},
            {speed, {"1,0/4,#ScrollSpeed,Speed=1", "Unsupported option for this effect.", 3}},
            {speed, {"1,0/4,#ScrollSpeed", "Point requires Value; Area requires From, To and Curve.", 3}},
            {speed, {"1,0/4,#ScrollSpeed,Value=0", "Scroll speed must be positive.", 3}},
            {speed, {"1,0/4,Area,2,0/4,#ScrollSpeed,From=1,To=2,Curve=Missing",
                     "Undefined interpolation function.", 3}},
            {sounds, {"1,0/4,#Volume Music,Value=1",
                      "Volume targets hit sounds: HitSound, TickSound or UserInputFeedback.", 3}},
            {sounds, {"1,0/4,#ReverbSend Nowhere,Value=1", "Unknown audio bus.", 3}},
            {sounds, {"1,0/4,#HitSound Kat", "HitSound requires Don/Kat and a table index.", 3}},
            {zone, {"1,0/4,#Syncopation MAYBE", "Zone state requires a point and ON/OFF.", 3}},
            {zone, {"1,0/4,#Syncopation ON,Exclude=0", "Exclude requires beat divisors 1..1024 separated by |.", 3}},
            {zone, {"1,0/4,#Syncopation ON,Exclude=1024|1025",
                    "Exclude requires beat divisors 1..1024 separated by |.", 3}},
            {zone, {"1,0/4,#MeasureLineVisible ON", "MeasureLineVisible has no target.", 3}},
            {"[HitSounds]\n1: a.wav\n", {"1: b.wav", "A hit sound requires a unique index and path.", 4}},
            {"[Interpolation]\n", {"Linear: From",
                                    "An interpolation requires a unique non-reserved name and expression.", 3}},
            {"[Interpolation]\n", {"Open: (u", "Missing interpolation closing parenthesis.", 3}},
            {"", {"[Effects]", "Unknown YME section.", 2}},
        };
        const ChartParser parser;
        for (const auto &[section, c] : cases)
        {
            // A valid command follows the rejected line, in the section the case needs for it.
            const bool commandSection = section == speed || section == sounds || section == zone;
            const std::string after = commandSection ? std::string(section.substr(1, section.size() - 3)) : "Zone";
            const std::string valid = after == "Speed" ? "3,0/4,#ScrollSpeed,Value=1"
                                      : after == "Sounds" ? "3,0/4,#Volume HitSound,Value=1"
                                                          : "3,0/4,#Highlight ON";
            const std::string text = "Version: 1\n" + std::string(section) + std::string(c.text) + "\n[" + after +
                                     "]\n" + valid;
            const auto parsed = parser.ParseEffect(text, "line.yme");
            const auto &diagnostics = parsed.diagnostics;
            const bool one = diagnostics.size() == 1 && diagnostics.front().severity == DiagnosticSeverity::Error;
            Require(one && diagnostics.front().message == c.message && diagnostics.front().location.line == c.line,
                    "A rejected YME line must report its own diagnostic: " + std::string(c.text));
            Require(std::ranges::count(parsed.document.commands, c.line + 2, [](const EffectCommand &command) {
                        return command.source.line;
                    }) == 1,
                    "The valid line after a rejected one must still read: " + std::string(c.text));
        }
        const auto version = parser.ParseEffect("Version: 2\n[Zone]\n1,0/4,#Highlight ON", "version.yme");
        const bool reported = version.diagnostics.size() == 1 && version.diagnostics.front().message ==
                                  "YME format version 2 is not supported; this game reads version 1.";
        Require(reported && version.document.commands.size() == 1,
                "An unsupported version is reported and does not stop the commands.");
    }

    // ScrollAutomation reports a scroll speed track it cannot compile as a value; a good track compiles after it.
    void TestScrollAutomationFailures()
    {
        const auto ramp = [](double from, double to, long long begin) {
            EffectCommand command;
            command.kind = MakeEffectKind(EffectCommandType::ScrollSpeed);
            command.beginValue = from;
            command.endValue = to;
            command.endPosition = MusicalPosition{1, {}};
            command.curve = AutomationCurve::Linear;
            return CompiledEffectCommand{command, RhythmTime{begin}, RhythmDuration{1'000}};
        };
        const auto error = [](const std::vector<CompiledEffectCommand> &commands) -> std::string {
            const auto created = ScrollAutomation::TryCreate(commands);
            const auto *failure = std::get_if<EditError>(&created);
            return failure ? failure->message : std::string{};
        };
        Require(error({ramp(1, -1, 0)}) == "Scroll speed interpolation must remain positive and finite.",
                "A scroll speed ramp through zero has no playable speed.");
        auto unresolved = ramp(1, 2, 0);
        unresolved.command.curve = NamedCurve{"Missing", nullptr};
        Require(error({unresolved}) == "Unresolved interpolation function.",
                "A curve without its compiled definition reports the evaluation fault.");
        const auto good = ScrollAutomation::TryCreate({ramp(2, 2, 0)});
        Require(std::holds_alternative<ScrollAutomation>(good) &&
                    std::abs(std::get<ScrollAutomation>(good).Distance(RhythmTime{1'000}, RhythmTime{}) - 2'000) < 1e-6,
                "A good track compiles after a rejected one.");

        // A linear ramp is one piece, so the 65,536th ramp fills the track and the next one is refused.
        constexpr std::size_t capacity = 65'536;
        std::vector<CompiledEffectCommand> full;
        full.reserve(capacity + 1);
        for (std::size_t i = 0; i < capacity; ++i)
            full.push_back(ramp(1, 2, static_cast<long long>(i) * 1'000));
        Require(error(full).empty(), "A track of exactly the piece limit compiles.");
        full.push_back(ramp(1, 2, static_cast<long long>(capacity) * 1'000));
        Require(error(full) == "Scroll speed curve exceeds the compilation limit.",
                "One piece past the limit is refused.");

        PlaySession session;
        Require(!session.SetEffects({ramp(2, 2, 0)}) && session.Effects().size() == 1,
                "A session takes a playable track.");
        Require(session.SetEffects({ramp(1, -1, 0), ramp(1, 2, 5'000)}).has_value() && session.Effects().size() == 1,
                "A session keeps its previous effects when the new track cannot be played.");
    }

    // The expression evaluator: precedence, associativity, the size limit and each fault with its words.
    void TestInterpolationOperators()
    {
        const auto value = [](std::string_view text, double u, double from, double to) {
            const auto parsed = InterpolationExpression::Parse(text);
            Require(std::holds_alternative<InterpolationExpression>(parsed), "Parse: " + std::string(text));
            return std::get<InterpolationExpression>(parsed).TryEvaluate(u, from, to);
        };
        const auto near = [](const InterpolationResult &result, double expected) {
            return std::holds_alternative<double>(result) && std::abs(std::get<double>(result) - expected) < 1e-12;
        };
        Require(near(value("-(u + 1) * 2 / 4 ^ 2 - From + To", .5, 1, 3), 1.8125),
                "Power binds before products, products before sums, and unary minus applies to its group.");
        Require(near(value("2^3^2", 0, 0, 0), 512) && near(value("-2^2", 0, 0, 0), -4) &&
                    near(value("+u", .25, 0, 0), .25),
                "Power is right-associative and binds before unary minus.");
        Require(std::get<InterpolationFault>(value("1/(u-u)", .5, 0, 0)) == InterpolationFault::NonFinite &&
                    std::get<InterpolationFault>(value("Bezier(u,2,0,1,1)", .5, 0, 0)) ==
                        InterpolationFault::BezierControlX,
                "A division by zero and a Bezier X outside [0,1] are faults, not values.");
        std::string sum = "u";
        for (int term = 1; term < 128; ++term)
            sum += "+u";
        Require(near(value(sum, .5, 0, 0), 64), "128 terms (255 instructions) fit.");
        const auto tooLong = InterpolationExpression::Parse(sum + "+u");
        const auto *issue = std::get_if<InterpolationSyntaxIssue>(&tooLong);
        Require(issue && issue->message == "Interpolation expression is too complex.",
                "The 129th term passes the instruction limit.");
        const std::string_view bezier = "Bezier control point X must be in [0,1].";
        const std::string_view unresolved = "Unresolved interpolation function.";
        const bool named = InterpolationFaultMessage(InterpolationFault::BezierControlX) == bezier &&
                           InterpolationFaultMessage(InterpolationFault::Unresolved) == unresolved;
        const std::string_view nonFinite = "Interpolation result must be finite.";
        Require(named && InterpolationFaultMessage(InterpolationFault::NonFinite) == nonFinite &&
                    InterpolationFaultMessage(static_cast<InterpolationFault>(7)) == nonFinite,
                "Each fault has its words; a value outside the enum reads as NonFinite.");
    }

// Numbers in the chart files are written as the shortest text that reads back as the same double.
void TestShortestNumberText()
{
    ChartParser parser;
    const auto pattern = parser.ParsePattern(
        "[Metadata]\noffset: 0.1, 0.30000000000000004\nPattern Offset: 33.333333333333336\n"
        "Base BPM: 174.99999999999997\n[Time Signature]\n0/1, #bpm 0.1\n");
    Require(pattern.Succeeded(), "The number fixture must parse.");
    const auto patternText = ChartEditor::WritePattern(pattern.document);
    for (const std::string_view line : {"offset: 0.1, 0.30000000000000004\n", "Pattern Offset: 33.333333333333336\n",
                                        "Base BPM: 174.99999999999997\n", "#bpm 0.1\n"})
        Require(patternText.find(line) != std::string::npos,
                "A pattern number must be written in its shortest exact form.");
    const auto patternAgain = parser.ParsePattern(patternText);
    Require(patternAgain.Succeeded() && patternAgain.document.baseBpm == pattern.document.baseBpm &&
                patternAgain.document.patternOffsetMilliseconds == pattern.document.patternOffsetMilliseconds,
            "A pattern number must read back as the same double.");

    const auto effects = parser.ParseEffect(
        "Version: 1\n[Speed]\n1,0/4,#NoteSpeed,Value=0.8751\n[Sounds]\n"
        "1,0/4,#Volume HitSound,Value=0.90000000000000002\n2,0/4,#Volume HitSound,Value=1e-7\n"
        "3,0/4,#ReverbSend HitSound,Value=0.3333333333333333\n");
    Require(effects.Succeeded(), "The effect number fixture must parse.");
    const auto effectsText = ChartEditor::WriteEffects(effects.document);
    for (const std::string_view line :
         {"Value=0.8751\n", "Value=0.9\n", "Value=0.0000001\n", "Value=0.3333333333333333\n"})
        Require(effectsText.find(line) != std::string::npos,
                "An effect value must be written in its shortest exact form.");
    const auto effectsAgain = parser.ParseEffect(effectsText);
    Require(effectsAgain.Succeeded() && effectsAgain.document.commands.size() == effects.document.commands.size(),
            "The written effects must parse again.");
    for (std::size_t i = 0; i < effects.document.commands.size(); ++i)
        Require(effectsAgain.document.commands[i].endValue == effects.document.commands[i].endValue,
                "An effect value must read back as the same double.");
}

void TestYmeSyntax()
{
    ChartParser parser;
    const auto parse = [&parser](std::string_view body) {
        return parser.ParseEffect("Version: 1\n" + std::string(body), "syntax.yme");
    };
    const auto valid = parse(R"(
[Speed]
1, 0/4, #ScrollSpeed, Value=2
2, 0/4, Area, 3, 0/4, #NoteSpeed, From=1, To=2, Curve=Soft
[Interpolation]
Soft: From + (To - From) * Bezier(u, 0.25, 0.1, 0.25, 1)
[HitSounds]
1: Sounds/don.wav
[Sounds]
1, 0/4, #HitSound Don 1
[Zone]
1, 0/4, #Syncopation ON, Exclude=1|2|4
2, 0/4, #Syncopation OFF
1, 0/4, #Highlight ON
2, 0/4, #Highlight OFF
)");
    Require(valid.Succeeded() && valid.document.commands.size() == 6 && valid.document.hitSoundChanges.size() == 1,
            "The five-section YME must parse points, Areas, forward curve "
            "references and zone flags.");
    const auto saved = ChartEditor::WriteEffects(valid.document);
    const auto roundtrip = parser.ParseEffect(saved);
    Require(roundtrip.Succeeded() && ChartEditor::WriteEffects(roundtrip.document) == saved,
            "YME tables, expressions, flags and excluded beats must round-trip "
            "without loss.");
    const auto legacy = parse("[Zone]\n1,0/4,#Kiai ON\n2,0/4,#Kiai OFF");
    const bool legacyRead = legacy.Succeeded() && legacy.document.commands.size() == 2;
    const bool legacyType = legacyRead && legacy.document.commands.front().Type() == EffectCommandType::Highlight;
    Require(legacyType && ChartEditor::WriteEffects(legacy.document).find("#Kiai") == std::string::npos,
            "The old #Kiai name must read as Highlight and be saved as #Highlight.");
    auto edited = MakeEditor({}, valid.document);
    auto changed = edited.Effects();
    changed.interpolations.at("Soft") = "From + (To - From) * u * u";
    RequireEdit(edited.Replace(edited.Pattern(), changed));
    Require(std::abs(EffectValueOf(edited, EffectCommandType::NoteSpeed, {1, Rational{1, 2}}) - 1.25) <
                1e-9,
            "Editing a registered formula must recompile the shared curve "
            "instead of retaining the old program.");
    Require(parse("[Sounds]\n1,0/4,#Volume TickSound,Value=0.5\n1,0/4,#Volume "
                  "UserInputFeedback,Value=0.5")
                .Succeeded(),
            "Volume may target long-note ticks and empty-input hit sounds.");
    for (const std::string body : {"[Effects]\n0/4,#ScrollSpeed,,1,2,0,Linear",
                                   "[Speed]\n1,0/4,2,0/4,#ScrollSpeed,From=1,To=2,Curve=Linear",
                                   "[Speed]\n1,0/4,Area,1,0/4,#ScrollSpeed,From=1,To=2,Curve=Linear",
                                   "[Speed]\n1,0/4,#ScrollSpeed BMS,Value=1",
                                   "[Speed]\n1,0/4,#ScrollSpeed,Value=0",
                                   "[Sounds]\n1,0/4,#ScrollSpeed,Value=1",
                                   "[Sounds]\n1,0/4,#Volume HitSound,Value=nan",
                                   "[Sounds]\n1,0/4,#Volume Music,Value=0.5",
                                   "[Sounds]\n1,0/4,#Volume UI,Value=0.5",
                                   "[Sounds]\n1,0/4,#Volume HitSound,Value=-0.5",
                                   "[Sounds]\n1,0/4,Area,2,0/4,#Volume HitSound,From=1,To=0,Curve=Harmonic",
                                   "[Sounds]\n1,0/4,Area,2,0/4,#Volume HitSound,From=1,To=2,Curve=Unknown",
                                   "[Interpolation]\nBad: From + unknown(u)",
                                   "[Interpolation]\nLinear: From",
                                   R"([Interpolation]
Bad: From / (u-u)
[Sounds]
1,0/4,Area,2,0/4,#Volume HitSound,From=1,To=2,Curve=Bad)",
                                   R"([Interpolation]
Bad: From+(To-From)*Bezier(u,-1,0,1,1)
[Speed]
1,0/4,Area,2,0/4,#ScrollSpeed,From=1,To=2,Curve=Bad)",
                                   "[Zone]\n1,0/4,#Syncopation ON,Exclude=0",
                                   "[Zone]\n1,0/4,Area,2,0/4,#Highlight ON",
                                   "[Speed]\n1,0/4,#ScrollSpeed,Value=1,Value=2",
                                   "[HitSounds]\n1: a.wav\n1: b.wav",
                                   "[Sounds]\n1,0/4,#HitSound Kat missing",
                                   "[Speed]\n--"})
        Require(!parse(body).Succeeded(), "Invalid YME must report an error: " + body);
    Require(!parser.ParsePattern("[HitSounds]\n1: a.wav").Succeeded(), "YMP must not own a hit-sound table.");
    EffectCommand c;
    c.beginValue = 1;
    c.endValue = 4;
    c.curve = AutomationCurve::Exponential;
    Require(std::abs(std::get<double>(TryEvaluateInterpolation(c, .5)) - 2) < 1e-12,
            "Exponential must interpolate values geometrically.");
    c.curve = AutomationCurve::Harmonic;
    Require(std::abs(std::get<double>(TryEvaluateInterpolation(c, .5)) - 1.6) < 1e-12,
            "Harmonic must match reciprocal RPG interpolation.");
    const auto expression = InterpolationExpression::Parse("From+(To-From)*Bezier(u,0.25,0.1,0.25,1)");
    Require(std::abs(std::get<double>(std::get<InterpolationExpression>(expression).TryEvaluate(.5, 0, 1)) -
                     .8024033876) < 1e-9,
            "Bezier must solve X(time) before evaluating Y, rather than using u "
            "as its parameter.");
    AccuracyRange normal("level100", 100);
    AccuracyRange sync("sync100", 100, AccuracyRange::DefaultLevel50Bands(),
                               RhythmDuration{10'000});
    for (std::size_t i = 0; i < normal.Bands().size(); ++i)
        Require(sync.Bands()[i].halfWindow - normal.Bands()[i].halfWindow == RhythmDuration{10'000},
                "Syncopation padding must remain +10ms after JudgeLevel scaling.");
}

// #OverallSpeed (FMT-01.20, FMT-01.22): its value at a time (1 before its first change, an instant change at once, an
// Area by its curve, then To), the smallest value it takes, the playing automation, and judgement left as it was. The
// note speed takes an Area too. A change every sixteenth (stress) loads and reads cheaply.
void TestOverallSpeed()
{
    PatternDocument pattern;
    pattern.mode = "Taiko";
    pattern.baseBpm = 120;
    for (std::int64_t i = 0; i < 16; ++i)
        pattern.notes.push_back({{i / 4, {i % 4, 4}}, 1});
    const auto effects = ParseRegressionEffects("[Speed]\n2,0/1,#OverallSpeed,Value=2\n"
                                                "3,0/1,Area,4,0/1,#OverallSpeed,From=2,To=0.5,Curve=Linear\n"
                                                "5,0/1,#OverallSpeed,Value=1\n"
                                                "1,0/1,Area,2,0/1,#NoteSpeed,From=1,To=3,Curve=Linear\n");
    auto loaded = TaikoMode{}.CreateSession(pattern, effects);
    Require(loaded.Succeeded(), "The Overall speed fixture loads.");
    const auto &session = *loaded.session;
    const auto timeline = MakeTimeline(pattern);
    const auto at = [&timeline](const std::int64_t measure, const Rational fraction) {
        return timeline.Compile({measure, fraction});
    };
    Require(session.OverallSpeedAt(at(0, {1, 2})) == 1 && session.OverallSpeedAt(at(1, {})) == 2,
            "Overall speed is 1 before its first change and an instant change holds at once.");
    Require(std::abs(session.OverallSpeedAt(at(2, {1, 2})) - 1.25) < 1e-9 && session.OverallSpeedAt(at(3, {1, 2})) == .5,
            "An Area moves by its curve over its elapsed time and keeps To.");
    Require(session.OverallSpeedAt(at(4, {})) == 1 && session.MinimumOverallSpeed() == .5,
            "The next change takes over; the smallest value bounds the view.");
    AutomationPlayback automation(session);
    const auto playing = [&automation](const RhythmTime time) {
        for (const auto &value : automation.Evaluate(time))
            if (value.type == EffectCommandType::OverallSpeed)
                return value.value;
        throw std::runtime_error("Missing Overall speed automation.");
    };
    Require(playing(at(1, {})) == 2 && std::abs(playing(at(2, {1, 2})) - 1.25) < 1e-9,
            "The playing automation reads the same Overall speed.");
    const auto &notes = session.Gear().Lanes().front().Notes();
    const auto noteSpeed = [&session, &notes](const std::size_t index) {
        return session.FindNotePresentation(notes[index].Id())->scrollMultiplier;
    };
    Require(noteSpeed(0) == 1 && std::abs(noteSpeed(2) - 2) < 1e-9 && noteSpeed(5) == 3,
            "A note speed Area fixes each note at its curve's value at the note.");
    Require(session.ScrollDistance(at(2, {}), at(1, {})) == static_cast<long double>((at(2, {}) - at(1, {})).count()),
            "Overall speed leaves the scroll distance; the view multiplies it.");
    // Judgement: a late hit grades the same with and without the speed effects.
    auto plain = TaikoMode{}.CreateSession(pattern, {});
    const auto late = notes[6].Timing() + RhythmDuration{40'000};
    auto withSpeed = loaded.session->ProcessInput('C', InputEdge::Pressed, late);
    auto without = plain.session->ProcessInput('C', InputEdge::Pressed, late);
    Require(!withSpeed.events.empty() && !without.events.empty() &&
                withSpeed.events.back().judgement.grade == without.events.back().judgement.grade,
            "Speed effects leave judgement as it was.");

    // Stress: a change every sixteenth for 125 measures, then a reading per millisecond for 60 seconds.
    std::string many = "[Speed]\n";
    auto longer = pattern;
    longer.notes.clear();
    for (std::int64_t i = 0; i < 2000; ++i)
    {
        many += std::format("{},{}/16,#OverallSpeed,Value={}\n", i / 16 + 1, i % 16, i % 2 == 0 ? 2 : .5);
        longer.notes.push_back({{i / 16, {i % 16, 16}}, 2});
    }
    const auto start = std::chrono::steady_clock::now();
    auto stressed = TaikoMode{}.CreateSession(longer, ParseRegressionEffects(many));
    Require(stressed.Succeeded() && stressed.session->MinimumOverallSpeed() == .5, "Many Overall changes load.");
    double sum = 0;
    for (std::int64_t ms = 0; ms < 60'000; ++ms)
        sum += stressed.session->OverallSpeedAt(RhythmTime{ms * 1000});
    const auto milliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    Require(sum > 0, "Every reading has a value.");
    std::cout << std::format("Overall speed: values, Area, automation, note speed Area, judgement; 2000 changes and "
                             "60000 readings in {:.0f} ms.\n",
                             milliseconds);
}

void TestYmeEffects(const std::filesystem::path &songsRoot)
{
    const auto path = songsRoot / "Takahashi yoko - Angel Dream Handshaking/Chart/Unknown - YME Effects Verification" /
                      "angeldream [effects test].ymp";
    ChartParser parser;
    const auto pattern = parser.ParsePatternFile(path);
    const auto effectPath = path.parent_path() / pattern.document.effectFile;
    const auto effects = parser.ParseEffectFile(effectPath);
    Require(pattern.Succeeded() && effects.Succeeded(), "The actual YMP/YME effect fixture must parse.");
    auto loaded = TaikoMode{}.LoadSession(path);
    Require(loaded.Succeeded(), "YMP Effect file must resolve without an explicit caller override.");
    auto &session = *loaded.session;
    const auto &notes = session.Gear().Lanes().front().Notes();
    Require(notes.size() == 15, "The effect fixture must contain all 15 logical notes.");
    Require(session.HitSoundFiles().at("Chart.HitSound.1") ==
                (effectPath.parent_path() / "Sounds/don.wav").lexically_normal(),
            "Sound paths must use the YME directory, which differs from the YMP "
            "directory.");
    const auto &normal = notes[0].Profile();
    const auto &sync = notes[1].Profile();
    Require(&normal != &sync && sync.Id() == "Taiko.Syncopation",
            "Eligible notes must reference the dedicated AccuracyRange object.");
    for (const std::size_t index : {1u, 3u, 5u, 7u})
        Require(&notes[index].Profile() == &sync, "Syncopated taps and Buzz must share one range, including the "
                                                   "long-note head.");
    for (const std::size_t index : {0u, 2u, 4u, 6u, 8u, 14u})
        Require(&notes[index].Profile() == &normal, "Quarter/eighth/sixteenth ticks and OFF-region notes must retain "
                                                     "the default range.");
    for (const std::size_t index : {0u, 1u})
    {
        auto isolated = pattern.document;
        isolated.notes = {pattern.document.notes[index]};
        auto trial = TaikoMode{}.CreateSession(isolated, effects.document);
        const auto &note = trial.session->Gear().Lanes().front().Notes().front();
        const auto late =
            note.Timing() + normal.HalfWindow(JudgementGrade::Good) + RhythmDuration{9'000};
        const auto hit = trial.session->ProcessInput(index == 0 ? 'C' : 'D', InputEdge::Pressed, late);
        Require(!hit.events.empty() && hit.events.back().judgement.grade ==
                                           (index == 0 ? JudgementGrade::Bad : JudgementGrade::Good),
                "Real rule input must use the expanded range only on non-excluded "
                "notes.");
    }
    for (std::size_t i = 0; i < normal.Bands().size(); ++i)
    {
        const auto &band = sync.Bands()[i];
        Require(band.halfWindow == normal.Bands()[i].halfWindow + RhythmDuration{10'000},
                "Every window must expand by +10ms per side.");
        for (const long long sign : {-1LL, 1LL})
        {
            const auto boundary = RhythmTime{sign * band.halfWindow.count()};
            Require(sync.Evaluate({}, boundary).grade == band.grade &&
                        sync.Evaluate({}, boundary + RhythmDuration{sign}).grade != band.grade,
                    "Expanded grade boundaries must be inclusive, and reject the "
                    "following microsecond.");
        }
    }
    const auto timeline = MakeTimeline(pattern.document);
    const auto time = [&timeline](long long measure) { return timeline.Compile({measure - 1, {}}); };
    AutomationPlayback automation(session);
    Require(!automation.IsHighlightActive(time(3) - RhythmDuration{1}) && automation.IsHighlightActive(time(3)) &&
            automation.IsHighlightActive(time(7) - RhythmDuration{1}),
            "Highlight must honor ON/OFF boundaries and backward queries without "
            "adding display/score behavior.");
    Require(!automation.IsHighlightActive(time(7)) && automation.IsHighlightActive(time(4)),
            "Highlight must honor ON/OFF boundaries and backward queries without "
            "adding display/score behavior.");
    const auto middle = time(3) + (time(4) - time(3)) / 2;
    Require(std::abs(session.ScrollDistance(time(4), time(3)) - static_cast<long double>((time(4) - time(3)).count()) * 1.5L) < .01L,
            "Whole Linear ramp must integrate velocity to preserve continuous "
            "note positions.");
    const auto separate = session.FindNotePresentation(notes[1].Id())->scrollMultiplier;
    Require(std::abs(separate - (1 + .5 / 12)) < 1e-6 &&
                session.FindNotePresentation(notes[7].Id())->scrollMultiplier == 2,
            "Separate must assign note/head multipliers without baking Whole "
            "into them.");
    Require(std::abs(session.ScrollDistance(time(6), middle - RhythmDuration{1}) -
                     session.ScrollDistance(time(6), middle + RhythmDuration{1}) - 3) < .01,
            "Scroll coordinates must remain continuous as time advances through a "
            "ramp.");
    const auto volumeAt = [&automation](RhythmTime at, std::string_view target) {
        for (const auto &v : automation.Evaluate(at))
            if (v.type == EffectCommandType::BusVolume && v.target == target)
                return v.value;
        throw std::runtime_error("Missing volume automation.");
    };
    Require(std::abs(volumeAt(time(5) + (time(7) - time(5)) / 2, "HitSound") - .5) < 1e-6 &&
                volumeAt(time(10), "HitSound") == 1,
            "Hit-sound Volume Exponential must use elapsed time and retain To.");
    Require(std::abs(volumeAt(time(7) + (time(8) - time(7)) / 2, "HitSound") - 2.0 / 3) < 1e-6,
            "Volume Harmonic must use reciprocal interpolation.");
    auto cues = session.ProcessInput('C', InputEdge::Pressed, time(2));
    Require(cues.audioCues.front().sound == "Chart.HitSound.2", "Timed Don change must route to the YME sound index.");
    session.Reset();
    cues = session.ProcessInput('C', InputEdge::Pressed, notes[8].Timing());
    Require(cues.audioCues.back().sound == "Chart.HitSound.1",
            "Explicit note sound must retain precedence over timed defaults.");
    auto editor = MakeEditor(pattern.document, effects.document);
    Require(std::abs(editor.ScrollDistance(time(8), time(4)) - session.ScrollDistance(time(8), time(4))) < .01L,
            "Editor realtime coordinates must share the gameplay Whole-scroll "
            "calculation.");
    std::cout << "YME effects verified: 15 notes; shared +10ms "
                 "ranges/exclusions; Scroll/Note speeds; all curves; "
                 "sound/volume; Highlight.\n";
}
} // namespace tests
