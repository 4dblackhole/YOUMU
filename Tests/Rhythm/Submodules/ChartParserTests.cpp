#include "Model/Submodules/NotationText.h"
#include "Taiko/Submodules/TaikoAudioPreview.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "TestSupport.h"
#include "../../ChartFixtures.h"
#include "Utf8/Utf8.h"
#include <chrono>
#include <iostream>

namespace tests
{
    [[nodiscard]] ParseResult<PatternDocument> ParseTimingBody(
        const std::string_view timingBody)
    {
        const std::string pattern = "[Metadata]\nBase BPM: 120\n"
                                    "[Time Signature]\n" +
                                    std::string(timingBody) + "\n[Pattern]\n0/1,1,0\n";
        return ChartParser{}.ParsePattern(pattern, "memory.ymp");
    }

    void TestRationalNumberUsesExactOrderingAndArithmetic()
    {
        Require(RationalNumber{3, 8} < RationalNumber{1, 2} && RationalNumber{4, 8} == RationalNumber{1, 2} &&
                RationalNumber{1, 6} + RationalNumber{1, 3} == RationalNumber{1, 2},
                "RationalNumber must compare and add reduced fractions exactly.");
        Require(RationalNumber{-1, 2} < RationalNumber{-3, 8},
                "RationalNumber must compare and add reduced fractions exactly.");

        // Fractions that do not fit 64 bits are answered as values (the operators would end the program).
        const RationalNumber fine{1, 4611686018427387904}, large{4611686018427387904};
        Require(!RationalNumber{1, 3}.TryAdd(fine) && !RationalNumber{1, 3}.TrySubtract(fine) && !large.TryMultiply(3),
                "RationalNumber's checked forms refuse a sum, a difference or a product that does not fit 64 bits.");
        Require(RationalNumber{1, 3}.TryAdd(RationalNumber{1, 6}) == RationalNumber{1, 2},
                "RationalNumber's checked forms keep exact sums.");
    }

    void TestTimingCommandWhitespaceGrammar()
    {
        Require(ParseTimingBody("1/2, #bpm 150").Succeeded() && ParseTimingBody("1/2,        #bpm   150").Succeeded() &&
                ParseTimingBody("#measure 4/4").Succeeded(),
                "Timing grammar must allow whitespace after commas and between a command and its "
                "value.");
        Require(ParseTimingBody("#measure C").Succeeded(),
                "Timing grammar must allow whitespace after commas and between a command and its "
                "value.");

        Require(!ParseTimingBody("1/ 2, #bpm 150").Succeeded() && !ParseTimingBody("1/2, #bpm150").Succeeded() &&
                !ParseTimingBody("#measure4/4").Succeeded(),
                "Timing grammar must reject whitespace inside fractions and commands without a "
                "separating space.");
        Require(!ParseTimingBody("# measure 4/4").Succeeded() && !ParseTimingBody("#measure 4/  4").Succeeded(),
                "Timing grammar must reject whitespace inside fractions and commands without a "
                "separating space.");
    }

    void TestAbsoluteMeasurePositionsAndTempoAnchors()
    {
        constexpr std::string_view Pattern = R"(
[Metadata]
Base BPM: 140
[Time Signature]
#measure 3/4
1/2,        #bpm   150
--
#measure 4/4
0/1, #bpm 160
[Pattern]
1/2,1,0
--
0/1,2,0
1/4,1,0
)";
        const auto parsed = ChartParser{}.ParsePattern(Pattern, "tempo-example.ymp");
        Require(parsed.Succeeded() && parsed.document.notes.size() == 3,
                "The 3/4 to 4/4 tempo example must parse without errors.");

        const auto timeline = MakeTimeline(parsed.document);
        const auto compiled = timeline.CompileNotes(parsed.document);
        Require(compiled[0].timing == RhythmTime{857'143} &&
                    compiled[1].timing == RhythmTime{1'257'143} &&
                    compiled[2].timing == RhythmTime{1'632'143},
                "N/D must be an absolute whole-note position inside its measure and BPM anchors "
                "must accumulate from the previous anchor.");
    }

    void TestScrollBeatCoordinatesAcrossTempoAndDelay()
    {
        PatternDocument pattern;
        pattern.baseBpm = 180.0;
        pattern.timing.push_back({{0, {1, 2}}, TimingDirectiveType::Bpm, 90.0});
        pattern.timing.push_back({{0, {3, 4}}, TimingDirectiveType::DelayMilliseconds,
                                  500.0});
        const auto timeline = MakeTimeline(pattern);
        const auto beatAt = [&timeline](const Rational fraction)
        {
            return timeline.WholeNotesAtTime(timeline.Compile({0, fraction}));
        };
        constexpr long double tolerance = 0.000001L;
        Require(std::abs((beatAt({1, 4}) - beatAt({3, 16})) - 0.0625L) < tolerance &&
                    std::abs((beatAt({9, 16}) - beatAt({1, 2})) - 0.0625L) < tolerance,
                "Sixteenth-note scroll distance must be constant across BPM changes.");
        const auto delayedBeatTime = timeline.Compile({0, {3, 4}});
        Require(std::abs(timeline.WholeNotesAtTime(delayedBeatTime -
                         RhythmDuration{250'000}) - 0.75L) < tolerance &&
                    std::abs(timeline.WholeNotesAtTime(delayedBeatTime) - 0.75L) < tolerance,
                "A positive chart delay must hold scroll position until its beat is reached.");
        Require(timeline.TimeAtWholeNotes(0.5625L) == timeline.Compile({0, {9, 16}}) &&
                    std::abs(timeline.WholeNotesAtTime(
                        timeline.TimeAtWholeNotes(-0.25L)) + 0.25L) < tolerance,
                "Scroll coordinates must map to chart time and pre-roll time.");
    }

    void TestDelayTimeAnchors()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 180;
        pattern.notes = {{{0, {}}, 1}, {{1, {}}, 2}, {{2, {}}, 1}};
        for (const double delay : {-300, 300})
        {
            pattern.timing = {{{1, {}}, TimingDirectiveType::DelayMilliseconds, delay}};
            const auto timeline = MakeTimeline(pattern);
            const auto starts = timeline.CompileMeasureStarts();
            Require(starts[1] == RhythmTime{static_cast<long long>(1'333'333 + delay * 1000)} &&
                    starts[2] == RhythmTime{static_cast<long long>(2'666'667 + delay * 1000)} &&
                    timeline.MeasureLength(0) == Rational{1, 1},
                    "Boundary delay must change only the preceding measure's elapsed duration, never source beats.");
            Require(timeline.PositionToWholeNotes({1, {}}) == Rational{1, 1},
                    "Boundary delay must change only the preceding measure's elapsed duration, never source beats.");
            const auto loaded = TaikoMode{}.CreateSession(pattern);
            Require(loaded.Succeeded() && loaded.session->Timeline().Compile({1, {}}) == starts[1],
                    "Gameplay and the shared measure prefix must use the same delayed microseconds.");
        }
        const auto closed = ChartParser{}.ParsePattern(R"([Metadata]
Base BPM: 180
Mode: Taiko
[Time Signature]
1/1,#delay -300
--
#measure 3/4
[Pattern]
0/1,1,0
--
0/1,2,0
)");
        Require(closed.Succeeded() && closed.document.timing.size() == 2 &&
                    MakeTimeline(closed.document).Compile({1, {}}) == RhythmTime{1'033'333},
                "The closed measure end and next measure start must denote the same delay boundary.");
        auto editor = MakeEditor(closed.document);
        const auto saved = ChartParser{}.ParsePattern(ChartEditor::WritePattern(editor.Pattern()));
        Require(saved.Succeeded() && saved.document.timing.front().position.fraction == Rational{1, 1} &&
                    saved.document.notes[1].position == MusicalPosition{1, {}},
                "Saving must preserve authored musical delay and note coordinates.");
    }

    void TestNegativeDelayOverwritesEvents()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.notes = {{{0, {1, 4}}, 1}, {{0, {1, 2}}, 1}, {{0, {3, 4}}, 1},
                         {{1, {}}, 2},     {{1, {1, 4}}, 1}, {{2, {}}, 1}};
        for (std::size_t i = 0; i < pattern.notes.size(); ++i)
            pattern.notes[i].sourceOrder = i;
        pattern.timing = {{{1, {1, 4}}, TimingDirectiveType::DelayMilliseconds, -1500}};
        auto editor = MakeEditor(pattern);
        const auto &timeline = editor.Timeline();
        const auto first = timeline.MeasureSpan(0), second = timeline.MeasureSpan(1), third = timeline.MeasureSpan(2);
        Require(first.begin == RhythmTime{} && first.end == RhythmTime{1'000'000} && first.wholeNotes == .5L,
                "A -3/4 delay at measure 2's 1/4 must leave measure lengths 2/4, 3/4, then 4/4.");
        Require(second.begin == first.end && second.end == RhythmTime{2'500'000} && second.wholeNotes == .75L,
                "A -3/4 delay at measure 2's 1/4 must leave measure lengths 2/4, 3/4, then 4/4.");
        Require(third.wholeNotes == 1,
                "A -3/4 delay at measure 2's 1/4 must leave measure lengths 2/4, 3/4, then 4/4.");
        Require(timeline.Compile({1, {1, 4}}) == second.begin &&
                    second.sourceBegin == MusicalPosition{1, {1, 4}} &&
                    timeline.PositionToWholeNotes({1, {1, 4}}) == Rational{5, 4},
                "The delayed note must appear at the effective measure start without changing its beat.");
        const auto playable = PlayableInSourceOrder(editor.Notes(), editor.Timeline());
        auto play = TaikoMode{}.CreateSession(editor.Pattern());
        Require(play.Succeeded() && playable.size() == 3 && play.session->Gear().Lanes().front().Notes().size() == 3,
                "The overwritten interval includes its earlier boundary, excludes its new endpoint, and removes taps.");
        Require(!timeline.IsPositionActive({0, {1, 2}}) && !timeline.IsPositionActive({1, {}}) &&
                timeline.IsPositionActive({1, {1, 4}}),
                "The overwritten interval includes its earlier boundary, excludes its new endpoint, and removes taps.");
        const auto ticks = timeline.CompileSubdivisions({0, {}}, {2, {}}, 16);
        std::vector<RhythmTime> expected;
        for (int i = 0; i <= 32; ++i)
        {
            const MusicalPosition position{i / 16, {i % 16, 16}};
            if (timeline.IsPositionActive(position))
                expected.push_back(timeline.Compile(position));
        }
        Require(ticks == expected && timeline.CountSubdivisions({0, {}}, {2, {}}, 16) + 1 == ticks.size(),
                "Scheduled ticks must skip overwritten grid positions and include the active tail; automatic "
                "hit counts exclude the tail.");
        const auto restored = ChartParser{}.ParsePattern(ChartEditor::WritePattern(editor.Pattern()));
        Require(restored.Succeeded() && restored.document.notes.size() == 6 &&
                restored.document.notes[4].position == MusicalPosition{1, {1, 4}},
                "Saving must retain overwritten notes, delays and original beat positions.");
        Require(restored.document.timing.front().value == -1500,
                "Saving must retain overwritten notes, delays and original beat positions.");
        const auto id = pattern.notes[2].sourceOrder;
        Require(editor.FindNote(id) && !editor.FindNote(id)->head.positionActive,
                "An inactive source node must retain its stable ID and historical timestamp.");
        RequireEdit(editor.AddNote({0, {7, 8}}, 1));
        RequireEdit(editor.ReplaceTiming({}));
        Require(std::ranges::all_of(editor.Notes(), &CompiledPatternNote::positionActive),
                "Removing the delay must restore source nodes and editor time indices.");
        RequireEdit(editor.ReplaceTiming(pattern.timing));
        Require(!editor.FindNote(id)->head.positionActive,
                "Timing replacement must rebuild visibility without replacing source ownership.");

        // A later cut removes an earlier BPM and negative delay, restoring the
        // Base BPM instead of using the discarded tempo for subsequent notes.
        pattern.notes = {{{2, {}}, 1}};
        pattern.timing = {{{0, {1, 2}}, TimingDirectiveType::Bpm, 240},
                          {{0, {3, 4}}, TimingDirectiveType::DelayMilliseconds, -100},
                          {{1, {1, 4}}, TimingDirectiveType::DelayMilliseconds, -1250}};
        const auto nested = MakeTimeline(pattern);
        Require(nested.Compile({1, {1, 4}}) == RhythmTime{400'000} && nested.Compile({2, {}}) == RhythmTime{1'900'000} &&
                !nested.IsPositionActive({0, {1, 2}}),
                "Nested overwrites must discard earlier tempo/delay state and support inverse seeking.");
        Require(!nested.IsPositionActive({0, {3, 4}}) &&
                std::abs(nested.WholeNotesAtTime(RhythmTime{400'000}) - 1.25L) < 1e-12,
                "Nested overwrites must discard earlier tempo/delay state and support inverse seeking.");
        const auto nestedTicks = nested.CompileSubdivisions({0, {}}, {2, {}}, 16);
        expected.clear();
        for (int i = 0; i <= 32; ++i)
        {
            const MusicalPosition p{i / 16, {i % 16, 16}};
            if (nested.IsPositionActive(p))
                expected.push_back(nested.Compile(p));
        }
        Require(nestedTicks == expected, "Nested cuts must share the same source visibility test as grid ticks.");

        pattern.timing = {{{0, {1, 2}}, TimingDirectiveType::Bpm, 240},
                          {{0, {1, 2}}, TimingDirectiveType::DelayMilliseconds, 1000},
                          {{0, {3, 4}}, TimingDirectiveType::DelayMilliseconds, -750}};
        const auto gap = MakeTimeline(pattern);
        Require(!gap.IsPositionActive({0, {1, 2}}) && gap.Compile({0, {3, 4}}) == RhythmTime{1'500'000} &&
                gap.Compile({1, {}}) == RhythmTime{2'000'000},
                "A cut inside a positive gap must retain elapsed remainder and restore the BPM before the gap.");
        Require(gap.MeasureSpan(0).wholeNotes == 1,
                "A cut inside a positive gap must retain elapsed remainder and restore the BPM before the gap.");
        // Same-position BPM is a new event at the surviving cut endpoint.
        pattern.timing.push_back({{0, {3, 4}}, TimingDirectiveType::Bpm, 180});
        const auto simultaneous = MakeTimeline(pattern);
        Require(simultaneous.Compile({1, {}}) == RhythmTime{1'833'333},
                "BPM at the negative delay's own position must remain active after prior tempo state is removed.");

        pattern.timing = {{{0, {1, 2}}, TimingDirectiveType::Bpm, 240},
                          {{0, {1, 2}}, TimingDirectiveType::DelayMilliseconds, 1000},
                          {{1, {1, 4}}, TimingDirectiveType::DelayMilliseconds, -1250}};
        const auto gapAcrossBar = MakeTimeline(pattern);
        Require(gapAcrossBar.MeasureSpan(0).wholeNotes == .75L && gapAcrossBar.MeasureSpan(1).wholeNotes == .75L &&
                gapAcrossBar.MeasureSpan(0).end == RhythmTime{1'500'000},
                "A remaining positive gap belongs to its original closed-end measure even after a cross-bar cut.");
        Require(gapAcrossBar.MeasureSpan(1).end == RhythmTime{3'000'000},
                "A remaining positive gap belongs to its original closed-end measure even after a cross-bar cut.");

        // Entirely removed measures have zero visible duration, no duplicate
        // bar line, and remain authored 4/4 in the score file.
        pattern.timing = {{{2, {1, 4}}, TimingDirectiveType::DelayMilliseconds, -4000}};
        pattern.notes = {{{0, {}}, 1}, {{1, {}}, 1}, {{2, {1, 4}}, 1}, {{3, {}}, 1}};
        const auto large = MakeTimeline(pattern);
        Require(large.MeasureSpan(0).wholeNotes == .25L && large.MeasureSpan(1).wholeNotes == 0 &&
                large.MeasureSpan(2).wholeNotes == .75L,
                "A cross-measure overwrite must collapse complete bars without modifying source signatures.");
        Require(large.CompileMeasureStarts().size() == 3 && large.MeasureLength(1) == Rational{1, 1},
                "A cross-measure overwrite must collapse complete bars without modifying source signatures.");
        pattern.timing = {{{0, {1, 4}}, TimingDirectiveType::DelayMilliseconds, -750}};
        const auto negativeStart = MakeTimeline(pattern);
        Require(negativeStart.Compile({0, {1, 4}}) == RhythmTime{-250'000} &&
                    std::abs(negativeStart.WholeNotesAtTime(RhythmTime{-250'000}) - .25L) < 1e-12,
                "A jump before the chart origin must retain a valid clock and latest source anchor.");
        pattern.timing = {{{0, {1, 2}}, TimingDirectiveType::Bpm, 240},
                          {{1, {1, 4}}, TimingDirectiveType::DelayMilliseconds, -2000}};
        const auto cutBeforeOrigin = MakeTimeline(pattern);
        Require(cutBeforeOrigin.Compile({1, {1, 4}}) == RhythmTime{-250'000} &&
                    std::abs(cutBeforeOrigin.WholeNotesAtTime(RhythmTime{-500'000}) + .25L) < 1e-12 &&
                    cutBeforeOrigin.TimeAtWholeNotes(-.25L) == RhythmTime{-500'000},
                "Pre-roll seeking must use Base BPM after a large cut discards all authored tempo anchors.");
    }

    void TestYmpSystemBreaksAdvanceAndRemainAvailable()
    {
        constexpr std::string_view Pattern = R"(
[Metadata]
Base BPM: 120
[Time Signature]
---
#measure 3/4
[Pattern]
0/4,1,0
---
0/4,2,0
--
0/4,1,0
---
0/4,2,0
)";
        const auto parsed = ChartParser{}.ParsePattern(Pattern, "system-breaks.ymp");
        Require(parsed.Succeeded() && parsed.document.notes.size() == 4 &&
                parsed.document.notes[0].position.measure == 0,
                "Both YMP measure separators must advance the current measure.");
        Require(parsed.document.notes[1].position.measure == 1 && parsed.document.notes[2].position.measure == 2 &&
                parsed.document.notes[3].position.measure == 3,
                "Both YMP measure separators must advance the current measure.");
        Require(parsed.document.systemBreakMeasures == std::vector<std::int64_t>{1, 3},
                "The parser must preserve each unique measure that starts after "
                "a triple-dash system break.");
    }

    void TestOutOfMeasureEntriesAreIgnored()
    {
        constexpr std::string_view Pattern = R"(
[Metadata]
Base BPM: 120
[Time Signature]
#measure 2/4
3/4, #bpm 180
[Pattern]
1/4,1,0
3/4,2,0
)";
        const auto parsed = ChartParser{}.ParsePattern(Pattern, "out-of-measure.ymp");
        Require(parsed.Succeeded() && parsed.document.notes.size() == 1 &&
                std::ranges::none_of(parsed.document.timing, [](const TimingDirective &directive) { return directive.type == TimingDirectiveType::Bpm; }),
                "Notes and timing directives at or beyond the current measure length must be "
                "ignored with warnings.");
        Require(std::ranges::count_if(parsed.diagnostics, [](const Diagnostic &diagnostic) { return diagnostic.severity == DiagnosticSeverity::Warning; }) == 2,
                "Notes and timing directives at or beyond the current measure length must be "
                "ignored with warnings.");
    }

    void TestInvalidNumericFieldsReportDiagnostics()
    {
        ChartParser parser;
        const auto pattern =
            parser.ParsePattern("Version: nope\nBase BPM: 120\nJudgeLevel: 0\n", "invalid.ymp");
        Require(!pattern.Succeeded() && pattern.diagnostics.size() >= 2,
                "Invalid YMP integer fields must produce parse diagnostics.");
        for (const auto level : {0, 101, -1})
            Require(!parser.ParsePattern("Base BPM: 120\nJudgeLevel: " + std::to_string(level)).Succeeded(),
                    "JudgeLevel outside 1..100 must be rejected.");
        for (const auto level : {1, 50, 100})
        {
            const auto valid = parser.ParsePattern("Base BPM: 120\nJudgeLevel: " + std::to_string(level));
            Require(valid.Succeeded() && valid.document.judgementLevel == *JudgeLevel::From(level),
                    "JudgeLevel boundaries must be preserved.");
        }
        const auto fractionalLevel = parser.ParsePattern("Base BPM: 120\nJudgeLevel: 50.25");
        Require(fractionalLevel.Succeeded() && fractionalLevel.document.judgementLevel == 50.25 &&
                    !parser.ParsePattern("Base BPM: 120\nJudgeLevel: 50.001").Succeeded(),
                "JudgeLevel uses exact hundredths and rejects excess precision.");

        const auto effects = parser.ParseEffect("Version: nope\n[AudioAutomation]\n"
                                                "0/1,#BusVolume,HitSound,invalid,0.5,-1,Linear\n",
                                                "invalid.yme");
        Require(!effects.Succeeded() && effects.document.commands.empty(),
                "Invalid YME numeric fields must be diagnosed and excluded.");
    }

    // Each format reads its own version (FMT-01.23) and a file without the field; any other value is one error that
    // names the format and the version.
    void TestChartFormatVersions()
    {
        const ChartParser parser;
        const auto check = [](const std::string &format, const auto &parse) {
            const auto refused = [&](const std::string &value, const std::string &message) {
                const auto parsed = parse("Version:" + value + "\n");
                const auto &diagnostics = parsed.diagnostics;
                Require(!parsed.Succeeded() && diagnostics.size() == 1, format + " must refuse Version:" + value);
                Require(diagnostics.front().message == message && diagnostics.front().location.line == 1,
                        format + " must say why it refuses Version:" + value);
            };
            const auto read = [&](const std::string &head) {
                const auto parsed = parse(head);
                Require(parsed.Succeeded() && parsed.diagnostics.empty(), format + " must read: " + head);
            };
            read("Version: 1\n");
            read("Version:1\r\n");
            read("");
            for (const std::string number : {"0", "2", "-1", "10"})
                refused(" " + number, format + " format version " + number + " is not supported; this game reads version 1.");
            for (const std::string text : {"", " nope", " 1.0", " v1", " 1 2", " 99999999999"})
                refused(text, format + " Version must be an integer.");
        };
        check("YMM", [&](const std::string &head) { return parser.ParseMusic(head + "Music Name 1: A\n", "a.ymm"); });
        check("YMP", [&](const std::string &head) {
            return parser.ParsePattern(head + "Mode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n", "a.ymp");
        });
        check("YME", [&](const std::string &head) {
            return parser.ParseEffect(head + "[Zone]\n1,0/4,#Highlight ON\n", "a.yme");
        });
    }

    void TestNumericFieldsRejectEmbeddedNulls()
    {
        const ChartParser parser;
        const std::filesystem::path source{"numeric-fields.ymp"};
        for (const std::string &number : {std::string{"120garbage"}, std::string{""},
                                        std::string{"120\0garbage", 11}, std::string{"120\0", 4},
                                        std::string(1, '\0') + "120"})
        {
            for (const std::string_view prefix : {"[Metadata]\nBase BPM: ", "[Metadata]\nPattern Offset: ",
                                                  "[Time Signature]\n0/4,#bpm ", "[Time Signature]\n0/4,#delay "})
            {
                const auto parsed = parser.ParsePattern(std::string(prefix) + number + "\n", source);
                Require(!parsed.Succeeded() && !parsed.diagnostics.empty() && parsed.document.sourcePath == source,
                        "Invalid numeric fields must retain their source and report a diagnostic, including embedded NULs.");
                Require(parsed.diagnostics.front().location.file == source,
                        "Invalid numeric fields must retain their source and report a diagnostic, including embedded NULs.");
            }
            const auto effect = parser.ParseEffect("[Sounds]\n1,0/4,#Volume HitSound,Value=" + number + "\n", "numeric-fields.yme");
            Require(!effect.Succeeded() && effect.document.commands.empty(),
                    "YME numeric values must reject the complete invalid field, not just a prefix before NUL.");
        }
        for (const std::string_view number : {"120", "+120", "1.2e2", "0x1.ep6", " \t120 \t"})
        {
            const auto parsed = parser.ParsePattern("[Metadata]\nBase BPM: " + std::string(number) + "\n", source);
            Require(parsed.Succeeded() && parsed.document.baseBpm == 120 && parsed.document.sourcePath == source,
                    "Numeric validation must preserve decimal, sign, exponent, hex and surrounding-whitespace syntax.");
        }
    }

    void TestTimingMicrosecondsAndEffects()
    {
        constexpr std::string_view Pattern = R"(
[Metadata]
Pattern Name: Unit Test
Base BPM: 120
[Difficulty]
Mode: Taiko
JudgeLevel: 50
[Time Signature]
0/1,#bpm 120
#measure 1/2
[Pattern]
1/4,1,0
--
0/1,2,0
)";
        ChartParser parser;
        const ParseResult<PatternDocument> parsed =
            parser.ParsePattern(Pattern, "memory.ymp");
        Require(parsed.Succeeded() && parsed.document.notes.size() == 2,
                "YMP notes and measure separators must parse.");
        auto timeline = MakeTimeline(parsed.document);
        const auto compiled = timeline.CompileNotes(parsed.document);
        Require(compiled[0].timing == RhythmTime{500'000} &&
                    compiled[1].timing == RhythmTime{1'000'000},
                "#measure must preserve absolute in-measure positions and exact microsecond "
                "timestamps.");
        for (const std::string_view command : {"#measureLineVisible OFF", "0/4,#measureLineVisible OFF",
                                               "#scroll 2", "0/4,#volume 0.5"})
        {
            const auto unsupported = parser.ParsePattern("[Time Signature]\n" + std::string(command), "unsupported.ymp");
            Require(!unsupported.Succeeded() && !unsupported.diagnostics.empty() &&
                    unsupported.diagnostics.front().severity == DiagnosticSeverity::Error,
                    "Unsupported YMP effects must fail rather than silently discard automation.");
            Require(unsupported.diagnostics.front().location.line == 2,
                    "Unsupported YMP effects must fail rather than silently discard automation.");
        }

        const auto extendedPosition = ParseMusicalPosition("18/8", 3);
        Require(extendedPosition && extendedPosition->fraction == Rational{18, 8},
                "Extended measures must accept positions beyond one whole.");

        constexpr std::string_view Effects = R"(
Version: 1
[Sounds]
1, 0/4, Area, 1, 1/4, #Volume HitSound, From=1, To=0.5, Curve=Linear
1, 1/2, Area, 2, 0/4, #ReverbSend HitSound, From=0, To=0.8, Curve=Linear
)";
        const ParseResult<EffectDocument> effects =
            parser.ParseEffect(Effects, "memory.yme");
        Require(effects.Succeeded() && effects.document.commands.size() == 2 &&
                    effects.document.commands[1].Type() == EffectCommandType::ReverbSend,
                "YME must parse real-time audio automation independently of YMP.");
    }

    // YMP Preview Time: an optional whole number of milliseconds; a bad one warns and leaves the chart without one.
    void TestPreviewTimeField()
    {
        ChartParser parser;
        const std::string head = "Base BPM: 120\n";
        const auto present = parser.ParsePattern(head + "Preview Time: 61234\n", "preview.ymp");
        Require(present.Succeeded() && present.diagnostics.empty() && present.document.previewMilliseconds == 61234,
                "A Preview Time is read in milliseconds.");
        const auto zero = parser.ParsePattern(head + "Preview Time: 0\n", "zero.ymp");
        Require(zero.diagnostics.empty() && zero.document.previewMilliseconds == 0,
                "Preview Time 0 is a preview from 0.");
        for (const std::string_view missing : {"", "Preview Time:\n"})
        {
            const auto none = parser.ParsePattern(head + std::string(missing), "none.ymp");
            Require(none.Succeeded() && none.diagnostics.empty() && !none.document.previewMilliseconds,
                    "A missing or empty Preview Time is no preview position, without a diagnostic.");
        }
        for (const std::string_view bad : {"-1", "-500", "soon", "12.5", "1e3"})
        {
            const auto parsed = parser.ParsePattern(head + "Preview Time: " + std::string(bad) + "\n", "bad.ymp");
            const bool warned = parsed.diagnostics.size() == 1 &&
                                parsed.diagnostics.front().severity == DiagnosticSeverity::Warning;
            Require(parsed.Succeeded() && warned && !parsed.document.previewMilliseconds,
                    "A negative or non-integer Preview Time warns, keeps the chart and sets no position.");
        }

        // A later bad or empty line leaves no position, matching its warning; the last good line wins.
        const auto overwritten = parser.ParsePattern(head + "Preview Time: 61234\nPreview Time: soon\n", "later.ymp");
        Require(overwritten.diagnostics.size() == 1 && !overwritten.document.previewMilliseconds,
                "A bad Preview Time after a good one leaves no position.");
        const auto emptied = parser.ParsePattern(head + "Preview Time: 61234\nPreview Time:\n", "emptied.ymp");
        Require(emptied.diagnostics.empty() && !emptied.document.previewMilliseconds,
                "An empty Preview Time after a good one leaves no position.");
        const auto replaced = parser.ParsePattern(head + "Preview Time: 1\nPreview Time: 2\n", "twice.ymp");
        Require(replaced.document.previewMilliseconds == 2, "The last good Preview Time is the one used.");

        // The writer keeps it below Pattern Offset and leaves a chart without one without the line.
        const std::string written = ChartEditor::WritePattern(present.document);
        Require(written.find("\nPreview Time: 61234\nBase BPM:") != std::string::npos &&
                    written.find("Pattern Offset:") < written.find("Preview Time:"),
                "The writer puts Preview Time between Pattern Offset and Base BPM.");
        const auto again = parser.ParsePattern(written, "again.ymp");
        Require(again.diagnostics.empty() && again.document.previewMilliseconds == 61234 &&
                    ChartEditor::WritePattern(again.document) == written,
                "Preview Time survives a write and parse round trip.");
        const auto without = parser.ParsePattern(head, "without.ymp");
        Require(ChartEditor::WritePattern(without.document).find("Preview Time") == std::string::npos,
                "A chart without a preview position is written without the line.");
    }

    // Each block of notations has a romanized line of its own, below its first notation; files from before had it above.
    void TestRomanizedNotation()
    {
        ChartParser parser;
        const auto music = parser.ParseMusic("Version: 1\nFile: a.mp3\n"
                                             "Music Name 1: \xE3\x82\xAA\xE3\x83\xA2\xE3\x82\xA4\n"
                                             "Romanized Music Name: Omoiyoshino\n"
                                             "Music Name 2: Second\n"
                                             "Artist Vocal: \xE9\xAB\x98\xE5\xAE\xAE\n"
                                             "Romanized Artist: \n"
                                             "Artist Vocal Romanized: Takamiya Nasuno\n",
                                             "memory.ymm");
        Require(music.diagnostics.empty() && music.document.romanizedName == "Omoiyoshino" &&
                music.document.names.size() == 2,
                "The romanized lines are their own fields; role-style Artist lines stay notations.");
        Require(music.document.romanizedArtist.empty() && music.document.artists.size() == 2,
                "The romanized lines are their own fields; role-style Artist lines stay notations.");
        const auto above = parser.ParseMusic("Version: 1\nRomanized Music Name: R\nMusic Name 1: A\nMusic Name 2: B\n"
                                             "Romanized Artist: S\nArtist 1: C\n",
                                             "memory.ymm");
        const auto below = parser.ParseMusic("Version: 1\nMusic Name 1: A\nRomanized Music Name: R\nMusic Name 2: B\n"
                                             "Artist 1: C\nRomanized Artist: S\n",
                                             "memory.ymm");
        for (const auto *const order : {&above, &below})
        {
            Require(order->diagnostics.empty() && order->document.names == std::vector<std::string>{"A", "B"} &&
                        order->document.artists == std::vector<std::string>{"C"},
                    "The romanized line takes no notation's place, above its block or below the first one.");
            Require(order->document.romanizedName == "R" && order->document.romanizedArtist == "S",
                    "The romanized line above its block reads as the one below the first notation.");
        }
        using enum TextNotation;
        Require(NotationText(music.document.names, music.document.romanizedName, First) ==
                        "\xE3\x82\xAA\xE3\x83\xA2\xE3\x82\xA4" &&
                    NotationText(music.document.names, music.document.romanizedName, Romanized) == "Omoiyoshino",
                "The first notation and the romanized line are shown as chosen.");
        Require(NotationText(music.document.artists, music.document.romanizedArtist, Romanized) == "Takamiya Nasuno" &&
                    NotationText(music.document.artists, music.document.romanizedArtist, First) == "\xE9\xAB\x98\xE5\xAE\xAE",
                "An empty romanized line is replaced by a notation that is already in Roman letters.");
        const std::vector<std::string> foreign{"\xEA\xB3\xA1", "\xE6\x9B\xB2"};
        Require(NotationText(foreign, {}, Romanized) == foreign.front() &&
                    NotationText(std::vector<std::string>{}, {}, Romanized).empty() &&
                    NotationText(std::vector<std::string>{"", "Later"}, {}, First) == "Later",
                "Without any Roman notation the first notation that is not empty stays.");
        Require(IsRomanText("Caf\xC3\xA9 P*Light (K-2)") && !IsRomanText("") && !IsRomanText("\xE2\x98\x85 Star"),
                "Roman text covers Latin letters with accents, digits and ASCII punctuation only.");
        Require(!IsRomanText("\xEA\xB3\xA1"),
                "Roman text covers Latin letters with accents, digits and ASCII punctuation only.");
        Require(NotationText("\xE3\x82\xBD", "Soflan", Romanized) == "Soflan" &&
                    NotationText("Oni", "", Romanized) == "Oni" && NotationText("Oni", "Demon", First) == "Oni",
                "A single text follows the same rule.");

        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.romanizedName = "Soflan(^^)";
        pattern.name = "\xE3\x82\xBD\xE3\x83\x95\xE3\x83\xA9\xE3\x83\xB3(^^)";
        pattern.makers = {PatternMaker{"\xE9\xAD\x82\xE9\xAD\x84", "Konpaku Sariel"}, PatternMaker{"Second"},
                          PatternMaker{"Third", "T"}};
        const auto text = ChartEditor::WritePattern(pattern);
        Require(text.find("Pattern Name: \xE3\x82\xBD\xE3\x83\x95\xE3\x83\xA9\xE3\x83\xB3(^^)\n"
                          "Romanized Pattern Name: Soflan(^^)\n"
                          "Pattern Maker 1: \xE9\xAD\x82\xE9\xAD\x84\nRomanized Pattern Maker: Konpaku Sariel\n"
                          "Pattern Maker 2: Second\nRomanized Pattern Maker 2: \n"
                          "Pattern Maker 3: Third\nRomanized Pattern Maker 3: T\n") != std::string::npos,
                "The writer puts each romanized line right below its text; the first maker's has no number.");
        const auto parsed = parser.ParsePattern(text, "memory.ymp");
        Require(parsed.diagnostics.empty() && parsed.document.romanizedName == pattern.romanizedName &&
                parsed.document.makers == pattern.makers,
                "Romanized chart lines survive a save and load round trip.");
        Require(parsed.document.name == pattern.name &&
                ChartEditor::WritePattern(parsed.document) == text,
                "Romanized chart lines survive a save and load round trip.");
        const auto empty = parser.ParsePattern(ChartEditor::WritePattern(PatternDocument{}), "memory.ymp");
        Require(empty.diagnostics.empty() && empty.document.romanizedName.empty() && empty.document.makers.empty(),
                "Empty romanized lines are written and read back as empty.");

        // The editor's undo history carries the romanized lines like every other metadata field.
        auto editor = MakeEditor(pattern);
        auto renamed = editor.Pattern();
        renamed.romanizedName = "Changed";
        RequireEdit(editor.Replace(renamed, editor.Effects()));
        Require(editor.Dirty() && editor.Pattern().romanizedName == "Changed", "A romanized line edit is a document change.");
        editor.Undo();
        Require(editor.Pattern().romanizedName == "Soflan(^^)" && editor.Pattern().makers == pattern.makers,
                "Undo restores the romanized lines.");
    }

    // Which maker a romanized line belongs to, in files written before each maker had one, now, and by hand.
    void TestRomanizedMakers()
    {
        using Makers = std::vector<PatternMaker>;
        struct Case
        {
            const char *lines;
            Makers makers;
            std::size_t warnings;
        };
        const std::vector<Case> cases{
            // Before: one line above the makers, for the first.
            {"Romanized Pattern Maker: R\nPattern Maker 0: A\nPattern Maker 1: B\n", {{"A", "R"}, {"B", ""}}, 0},
            {"Romanized Pattern Maker:\nPattern Maker 1: A\nPattern Maker Count: 1\n", {{"A", ""}}, 0},
            // Now: each below its maker. The line without a number is the first maker's wherever it stands.
            {"Pattern Maker 1: A\nRomanized Pattern Maker: R\nPattern Maker 2: B\nRomanized Pattern Maker 2: S\n",
             {{"A", "R"}, {"B", "S"}},
             0},
            {"Pattern Maker 1: A\nPattern Maker 2: B\nRomanized Pattern Maker: R\n", {{"A", "R"}, {"B", ""}}, 0},
            // By hand: the first with a number, other suffixes, numbers that do not match.
            {"Pattern Maker 1: A\nRomanized Pattern Maker 1: R\n", {{"A", "R"}}, 0},
            {"Pattern Maker: A\nPattern Maker: B\nRomanized Pattern Maker 7: S\n", {{"A", ""}, {"B", "S"}}, 0},
            // Two names for one maker: the first one counts and nobody else gets the second.
            {"Pattern Maker 1: A\nPattern Maker 2: B\nRomanized Pattern Maker 2: S\nRomanized Pattern Maker 3: T\n",
             {{"A", ""}, {"B", "S"}},
             1},
            {"Pattern Maker 1: A\nRomanized Pattern Maker 1: R\nRomanized Pattern Maker: T\nPattern Maker 2: B\n",
             {{"A", "R"}, {"B", ""}},
             1},
            {"Romanized Pattern Maker: R\nRomanized Pattern Maker: T\nPattern Maker 1: A\n", {{"A", "R"}}, 1},
            // An empty line takes no place from a later one.
            {"Romanized Pattern Maker:\nPattern Maker 1: A\nRomanized Pattern Maker 1: R\n", {{"A", "R"}}, 0},
            // A numbered line without a maker before it is nobody's; one without a number waits for the first maker, and
            // without any it stays on a maker without a name.
            {"Romanized Pattern Maker 1: R\nPattern Maker 1: A\n", {{"A", ""}}, 1},
            {"Romanized Pattern Maker: R\n", {{"", "R"}}, 0},
            {"Romanized Pattern Maker:\n", {}, 0},
        };
        const ChartParser parser;
        for (const auto &item : cases)
        {
            const std::string head = "Version: 1\n[Metadata]\n" + std::string(item.lines) +
                                     "Pattern Name: N\nBase BPM: 120\n[Difficulty]\nMode: Taiko\n";
            const auto parsed = parser.ParsePattern(head, "memory.ymp");
            Require(parsed.document.makers == item.makers, item.lines);
            const auto warnings = std::ranges::count(parsed.diagnostics, DiagnosticSeverity::Warning, &Diagnostic::severity);
            Require(parsed.Succeeded() && static_cast<std::size_t>(warnings) == item.warnings, item.lines);
            // Written and read again, the makers and the text stay.
            const auto text = ChartEditor::WritePattern(parsed.document);
            const auto again = parser.ParsePattern(text, "memory.ymp");
            Require(again.diagnostics.empty() && again.document.makers == item.makers, item.lines);
            Require(ChartEditor::WritePattern(again.document) == text, item.lines);
        }
        // The name's romanized line reads the same above and below it.
        for (const char *const lines : {"Romanized Pattern Name: R\nPattern Name: N\n", "Pattern Name: N\nRomanized Pattern Name: R\n"})
        {
            const auto parsed = parser.ParsePattern(std::string("[Metadata]\n") + lines, "memory.ymp");
            Require(parsed.document.name == "N" && parsed.document.romanizedName == "R", lines);
        }
        // Many makers: each keeps its own name.
        PatternDocument many;
        for (int index = 0; index < 2000; ++index)
            many.makers.push_back({"Maker " + std::to_string(index), index % 2 == 0 ? std::string{} : "R" + std::to_string(index)});
        Require(parser.ParsePattern(ChartEditor::WritePattern(many), "memory.ymp").document.makers == many.makers,
                "Two thousand makers keep their own romanized names.");
    }
    namespace
    {
        constexpr std::string_view TooFineMessage =
            "This N/D is too fine to compute exactly with the chart's other fractions.";
        constexpr std::string_view ClockMessage = "Compiled chart time exceeds the microsecond clock range.";

        // Whether one Warning on `line` says `message` and that the line was ignored.
        [[nodiscard]] bool IgnoredLine(const ParseResult<PatternDocument> &parsed, std::size_t line,
                                       std::string_view message)
        {
            const std::string expected = std::string(message) + " The line was ignored.";
            return std::ranges::count_if(parsed.diagnostics, [&](const Diagnostic &diagnostic) {
                       const bool warning = diagnostic.severity == DiagnosticSeverity::Warning;
                       return warning && diagnostic.location.line == line && diagnostic.message == expected;
                   }) == 1;
        }
    } // namespace

    // A line the timeline cannot time is ignored with a Warning on its line; the rest of the file loads and plays.
    void TestUntimeableLinesAreIgnored()
    {
        const ChartParser parser;
        const std::string header = "Version: 1\nMode: Taiko\nBase BPM: 120\n";
        // Measures are 2/3 long. Line 6 delays past the clock. Line 10 adds 1/2^62 to the start of measure 1 (2/3),
        // whose common denominator 3 x 2^62 has no 64-bit form.
        const auto parsed = parser.ParsePattern(header + "[Time Signature]\n#measure 2/3\n1/2,#delay 1e300\n"
                                                         "[Pattern]\n0/1,1,0\n--\n1/4611686018427387904,1,0\n1/2,2,0\n",
                                                "lines.ymp");
        Require(parsed.Succeeded() && IgnoredLine(parsed, 6, ClockMessage) && IgnoredLine(parsed, 10, TooFineMessage),
                "Each untimeable line has its own Warning and is ignored.");
        Require(parsed.document.notes.size() == 2 && parsed.document.timing.size() == 1,
                "The other lines load.");
        const auto session = TaikoMode{}.CreateSession(parsed.document, {});
        Require(session.Succeeded() && session.session->Gear().Lanes().front().Notes().size() == 2,
                "The loaded rest plays.");

        // A length whose measure starts cannot be summed exactly (1/5 + 1/2^62) is ignored, and the length before it
        // takes over.
        const auto lengths = parser.ParsePattern(header + "[Time Signature]\n#measure 1/5\n--\n"
                                                          "#measure 1/4611686018427387904\n"
                                                          "[Pattern]\n0/1,1,0\n--\n--\n0/1,1,0\n",
                                                 "lengths.ymp");
        const bool lengthIgnored =
            IgnoredLine(lengths, 7, "The measure lengths are too fine or too long to compute exactly.");
        const bool restLoaded = lengths.document.timing.size() == 1 && lengths.document.notes.size() == 2;
        Require(lengths.Succeeded() && lengthIgnored && restLoaded,
                "A measure length that breaks the measure starts is ignored with a Warning.");

        // A header value has no line to ignore: the file fails at its first line.
        const auto slow = parser.ParsePattern("Version: 1\nMode: Taiko\nBase BPM: 1e-300\n[Pattern]\n0/1,1,0\n",
                                              "slow.ymp");
        const bool atFirstLine = std::ranges::any_of(slow.diagnostics, [](const Diagnostic &diagnostic) {
            const bool error = diagnostic.severity == DiagnosticSeverity::Error;
            return error && diagnostic.location.line == 1 && diagnostic.message == ClockMessage;
        });
        Require(!slow.Succeeded() && atFirstLine, "A Base BPM the clock cannot hold fails the file.");

        // Each rule names the entry that breaks it.
        PatternDocument pattern;
        pattern.timing.push_back({{0, {}}, TimingDirectiveType::Bpm, -1});
        pattern.timing.back().source = {"rules.ymp", 7, 1};
        const auto bpm = MusicalTimeline::TryCreate(pattern);
        const auto *rejection = std::get_if<TimelineRejection>(&bpm);
        const bool atEntry = rejection && rejection->entry && rejection->entry->line == 7;
        Require(atEntry && rejection->error.message == "A BPM directive must be finite and greater than zero.",
                "A rejection carries the entry's line.");
        pattern.timing.clear();
        pattern.baseBpm = 0;
        const auto base = MusicalTimeline::TryCreate(pattern);
        rejection = std::get_if<TimelineRejection>(&base);
        Require(rejection && !rejection->entry, "A header value has no entry.");

        // Stress: 300 untimeable notes among 3,000 good ones are each ignored once.
        std::string many = header + "[Time Signature]\n#measure 2/3\n[Pattern]\n";
        for (int measure = 0; measure < 3'000; ++measure)
        {
            many += "0/1,1,0\n";
            // A measure start with denominator 3 (measure 1, 2, 4, ...) cannot take 1/2^62.
            if (measure % 3 == 1 && measure < 900)
                many += "1/4611686018427387904,1,0\n";
            many += "--\n";
        }
        const auto start = std::chrono::steady_clock::now();
        const auto stressed = parser.ParsePattern(many, "many.ymp");
        const auto elapsed = std::chrono::steady_clock::now() - start;
        const auto ignored = std::ranges::count_if(stressed.diagnostics, [](const Diagnostic &diagnostic) {
            return diagnostic.severity == DiagnosticSeverity::Warning;
        });
        Require(stressed.Succeeded() && stressed.document.notes.size() == 3'000 && ignored == 300,
                "Every untimeable line among many is ignored once.");
        std::cout << "untimeable stress: 300 of 3300 lines ignored in "
                  << std::chrono::duration<double, std::milli>(elapsed).count() << " ms\n";
    }

    // The editor makes no chart its timeline cannot time: such an edit is refused and the document stays.
    void TestEditorRefusesUntimeablePositions()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.timing.push_back({{0, {}}, TimingDirectiveType::MeasureLength, 0, {2, 3}});
        pattern.notes.push_back({{0, {1, 2}}, 1});
        auto editor = MakeEditor(pattern);
        const auto revision = editor.Revision();
        const auto fine = editor.AddNote({1, {1, 4611686018427387904}}, 1);
        Require(fine && fine->message == TooFineMessage && editor.Revision() == revision,
                "A note that cannot be added to its measure start (2/3 + 1/2^62) is refused.");
        const auto timing = editor.ReplaceTiming({{{0, {}}, TimingDirectiveType::MeasureLength, 0, {2, 3}},
                                                  {{1, {1, 4611686018427387904}}, TimingDirectiveType::Bpm, 150}});
        Require(timing && timing->message == TooFineMessage && editor.Revision() == revision,
                "A timing edit that cannot be timed is refused.");
        RequireEdit(editor.AddNote({1, {1, 4}}, 1));
        Require(editor.Pattern().notes.size() == 2, "An ordinary edit still applies after the refusals.");
        // Many notes on many beat divisors (1/2 .. 1/32 of a beat) all fit.
        auto divisors = MakeEditor(pattern);
        for (std::int64_t divisor = 2; divisor <= 32; ++divisor)
            RequireEdit(divisors.AddNote({divisor, {1, 4 * divisor}}, 1));
        Require(divisors.Pattern().notes.size() == 32, "Notes on every beat divisor up to 1/32 fit together.");
    }
    // The checked position queries an editor uses for positions made from input: each gives the reason where the
    // throwing form would throw, and the same answer where it would not.
    void TestTimelineTryQueries()
    {
        PatternDocument pattern;
        pattern.timing.push_back({{0, {}}, TimingDirectiveType::MeasureLength, 0, {2, 3}});
        const auto timeline = MakeTimeline(pattern);
        const auto refusal = [](const auto &result) {
            const auto *error = std::get_if<EditError>(&result);
            return error ? error->message : std::string{};
        };
        const auto moved = timeline.TryAddWholeNotes({0, {1, 3}}, {1, 3});
        Require(std::get<MusicalPosition>(moved) == MusicalPosition{1, {}} &&
                    timeline.AddWholeNotes({0, {1, 3}}, {1, 3}) == MusicalPosition{1, {}},
                "A displacement across a 2/3 measure lands on the next measure line in both forms.");
        Require(refusal(timeline.TryAddWholeNotes({}, {-1, 4})) == "Beat cannot be negative." &&
                    refusal(timeline.TryPositionAtWholeNotes({-1, 2})) == "Beat cannot be negative.",
                "A displacement before the first measure is refused.");
        Require(refusal(timeline.TryAddWholeNotes({99'999, {}}, {1, 1})) == "Beat is beyond 100,000 measures.",
                "A paste past the last measure is refused.");
        Require(refusal(timeline.TryAddWholeNotes({0, {1, 4611686018427387904}}, {1, 3})) == TooFineMessage,
                "A displacement whose fractions cannot be added exactly (1/2^62 + 1/3) is refused.");
        Require(refusal(timeline.TryAddWholeNotes({-1, {}}, {})) ==
                    "A musical position exceeds the supported measure range.",
                "A position before measure 0 is refused.");
        Require(timeline.TryWholeNotes({3, {1, 3}}) == Rational{7, 3} &&
                    !timeline.TryWholeNotes({0, {1, 4611686018427387904}})->TryAdd({1, 3}),
                "TryWholeNotes gives a position's whole notes exactly.");

        const auto inside = timeline.TryMeasureSpan(5);
        Require(std::get<MusicalTimeline::MeasureTimeSpan>(inside).begin == timeline.Compile({5, {}}) &&
                    refusal(timeline.TryMeasureSpan(-1)) == "A measure exceeds the supported range.",
                "A measure after the chart has its span; one before measure 0 is refused.");
        // Ticks: the throwing forms' answer, and a refusal where the span's ends cannot be subtracted exactly.
        const auto ticks = timeline.TryCompileSubdivisions({0, {}}, {2, {1, 3}}, 4);
        Require(std::get<std::vector<RhythmTime>>(ticks) == timeline.CompileSubdivisions({0, {}}, {2, {1, 3}}, 4) &&
                    std::get<std::size_t>(timeline.TryCountSubdivisions({0, {}}, {2, {1, 3}}, 4)) ==
                        timeline.CountSubdivisions({0, {}}, {2, {1, 3}}, 4),
                "The checked tick forms agree with the throwing forms on an ordinary span.");
        constexpr std::string_view TicksMessage = "The ticks of this span cannot be computed exactly within the clock.";
        Require(refusal(timeline.TryCompileSubdivisions({0, {1, 4611686018427387904}}, {0, {1, 3}}, 4)) ==
                        TicksMessage &&
                    refusal(timeline.TryCountSubdivisions({0, {1, 4611686018427387904}}, {0, {1, 3}}, 4)) ==
                        TicksMessage,
                "A span from 1/2^62 to 1/3 has no exact ticks and is refused.");
        // At a very slow tempo the last measures lie past the microsecond clock.
        PatternDocument slow;
        slow.baseBpm = 1e-6;
        const auto slowTimeline = MakeTimeline(slow);
        Require(std::holds_alternative<MusicalTimeline::MeasureTimeSpan>(slowTimeline.TryMeasureSpan(10)) &&
                    refusal(slowTimeline.TryMeasureSpan(99'999)) == ClockMessage,
                "A far measure at a slow tempo is refused where its lines leave the clock.");
    }
    // Every chart of the catalog loads as it did before the load checks: no line is ignored, its timeline builds, and
    // no long note is removed for its ticks.
    void TestCatalogChartsLoseNoLines(const std::filesystem::path &songsRoot)
    {
        const ChartParser parser;
        std::size_t charts = 0;
        for (const auto &entry : std::filesystem::recursive_directory_iterator(songsRoot))
        {
            if (entry.path().extension() != ".ymp")
                continue;
            const auto parsed = parser.ParsePatternFile(entry.path());
            const std::string label = utf8::PathToUtf8Lossy(entry.path().filename());
            const bool ignored = std::ranges::any_of(parsed.diagnostics, [](const Diagnostic &diagnostic) {
                return diagnostic.message.ends_with(" The line was ignored.");
            });
            Require(!ignored, "A catalog chart loses no line to the timeline check: " + label);
            if (!parsed.Succeeded())
            {
                ++charts;
                continue;
            }
            Require(std::holds_alternative<MusicalTimeline>(MusicalTimeline::TryCreate(parsed.document)),
                    "A catalog chart builds its timeline: " + label);
            // Nor does a long note lose its ticks (GAME-06): the Taiko build removes none.
            const auto session = TaikoMode{}.CreateSession(parsed.document);
            const bool removed = std::ranges::any_of(session.diagnostics, [](const Diagnostic &diagnostic) {
                return diagnostic.message.find("cannot be computed exactly") != std::string::npos;
            });
            Require(!removed, "A catalog chart loses no long note to the tick check: " + label);
            ++charts;
        }
        std::cout << "catalog charts checked: " << charts << "\n";
        Require(charts > 0, "The catalog has charts to check.");
    }
} // namespace tests
