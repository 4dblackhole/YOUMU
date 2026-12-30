#include "../../ChartFixtures.h"
#include "Mode/Replay/AutoPlay.h"
#include "ReplaySupport.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "Taiko/Submodules/TaikoInputBinding.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "Taiko/Submodules/TaikoSessionBuilder.h"
#include "Taiko/TaikoMode.h"
#include <array>
#include <format>
#include <limits>

// A chart given as finished times only (Model/Submodules/TimedChart.h), as a file without musical positions gives it.
namespace tests
{
    namespace
    {
        constexpr RhythmTime ChartStart{1'000'003};
        // Off every beat grid.
        constexpr RhythmDuration NoteStep{123'457};
        constexpr RhythmTime PlayStart{-2'000'000};

        TimedNote Tap(const RhythmTime time, const TaikoNoteType type)
        {
            return {.time = time, .keyType = static_cast<int>(type)};
        }
        TimedNote Long(const RhythmTime time, const TaikoNoteType type, TimedLongNote body)
        {
            auto note = Tap(time, type);
            note.longNote = std::move(body);
            return note;
        }

        // Every tap kind, then every long kind, each with its own times; one note has a sound and a speed of its own.
        TimedChart EveryKind()
        {
            TimedChart chart;
            chart.sourcePath = "Song/times.osu";
            chart.name = "Times";
            chart.judgementLevel = JudgeLevel(50);
            chart.timing.baseBpm = 150;
            chart.timing.measureStarts = {ChartStart, ChartStart + RhythmDuration{1'600'001}};
            chart.timing.beats = ChartBeats({static_cast<long double>(ChartStart.count()), 0, 150}, {});
            chart.measureLines = {ChartStart};
            chart.hitSoundFiles.emplace("Own", "Song/own.wav");
            auto at = ChartStart;
            for (const auto type : {TaikoNoteType::Don, TaikoNoteType::Kat, TaikoNoteType::BigDon,
                                    TaikoNoteType::BigKat, TaikoNoteType::Purple})
            {
                chart.notes.push_back(Tap(at, type));
                at += NoteStep;
            }
            chart.notes[1].hitSound = "Own";
            chart.notes[1].scrollMultiplier = 1.7;
            chart.notes[2].syncopation = true;
            for (const auto type : {TaikoNoteType::Roll, TaikoNoteType::BigRoll, TaikoNoteType::Balloon,
                                    TaikoNoteType::DengDeng})
            {
                chart.notes.push_back(Long(at, type, {.end = at + NoteStep * 3, .hitCount = 3}));
                at += NoteStep * 4;
            }
            for (const auto type : {TaikoNoteType::TickRoll, TaikoNoteType::BigTickRoll, TaikoNoteType::Buzz})
            {
                auto note = Long(at, type,
                                 {.end = at + NoteStep * 3, .tickTimes = {at + NoteStep, at + NoteStep * 2}});
                if (type == TaikoNoteType::Buzz)
                    note.side = static_cast<NoteAction>(TaikoAction::Kat);
                chart.notes.push_back(std::move(note));
                at += NoteStep * 4;
            }
            return chart;
        }

        std::unique_ptr<PlaySession> Build(TimedChart chart, const PlaySessionOptions &options, const std::string &name)
        {
            auto loaded =
                TaikoSessionBuilder::CreateSession(std::move(chart), options, TaikoMode{}.InputLayout());
            Require(loaded.Succeeded(), name + ": a chart of finished times loads.");
            return std::move(loaded.session);
        }

        void RequireSessionAsGiven()
        {
            const auto chart = EveryKind();
            const auto session = Build(EveryKind(), {}, "Every kind");
            const auto &notes = session->Gear().Lanes().front().Notes();
            Require(notes.size() == chart.notes.size(), "Every note given plays.");
            for (std::size_t i = 0; i < notes.size(); ++i)
            {
                const auto &given = chart.notes[i];
                const auto *const look = session->FindNotePresentation(notes[i].Id());
                Require(look != nullptr && notes[i].Timing() == given.time, "A note plays at the very time given.");
                Require(look->scrollMultiplier == given.scrollMultiplier, "A note keeps the speed given.");
                const bool sameEnd = given.longNote ? look->endTime == given.longNote->end : !look->endTime;
                Require(sameEnd, "A long note ends at the very time given, and a tap has no end.");
                if (given.longNote)
                    Require(look->tickTimes == given.longNote->tickTimes, "The ticks are the ones given.");
                const std::string_view range = given.syncopation ? "Taiko.Syncopation" : "Taiko.Default";
                Require(notes[i].Profile().Id() == range, "The Syncopation range is the note's own mark.");
            }
            Require(session->MeasureLines().size() == 1 && session->MeasureLines().front().timing == ChartStart,
                    "Only the measures given a line show one.");
            Require(session->Timing().measureStarts.size() == 2 && session->Timing().baseBpm == 150,
                    "The measures and the base BPM are the chart's.");
            Require(session->HitSoundFiles().contains("Own"), "The chart's sound files reach the session.");
        }

        // Auto play, its replay and a rewind work on a chart that never had a musical position, under every option that
        // changes notes.
        void RequirePlays()
        {
            PlaySessionOptions changed;
            changed.play.mirror = true;
            changed.play.random = {true, 0.5};
            changed.play.randomSeed = 7;
            for (const auto &options : {PlaySessionOptions{}, changed})
            {
                const TaikoMode mode(options);
                const auto newSession = [&options] { return Build(EveryKind(), options, "Played"); };
                const auto run = RunAutoPlay(mode, *newSession(), PlayStart);
                Require(run && run->result && IsPerfectPlay(run->result->Summary()),
                        "Taiko plays a chart of finished times to a full score.");
                Require(run->result->Summary().patternName == "Times", "The result names the chart.");
                RequireReplayMatches(*newSession(), *run->result, "Finished times");
                RequirePlaybackMatches(newSession, *run->result, "Finished times");
            }
        }

        // The speed effects reach notes when the chart is read and measure lines when the session is built; a value
        // that cannot scroll is the chart's error in both.
        void RequireEffects()
        {
            const auto speed = [](const double value) {
                CompiledEffectCommand command;
                command.command.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
                command.command.beginValue = command.command.endValue = value;
                command.timing = ChartStart;
                return std::vector{command};
            };
            auto chart = EveryKind();
            chart.effects = TimedEffects(speed(2.5), false);
            Require(Build(std::move(chart), {}, "Speed")->MeasureLines().front().scrollMultiplier == 2.5,
                    "A measure line takes the speed in force at its time.");
            const TimedEffects ignored(speed(2.5), true);
            Require(std::get<double>(ignored.NoteSpeed(ChartStart, {}, "Speed")) == 1, "NSV leaves the speed out.");
            for (const double bad : {0.0, -1.0, std::numeric_limits<double>::infinity(),
                                     std::numeric_limits<double>::quiet_NaN()})
            {
                const TimedEffects effects(speed(bad), false);
                Require(std::holds_alternative<Diagnostic>(effects.NoteSpeed(ChartStart, {}, "Speed")),
                        "A speed that cannot scroll is an error.");
                Require(std::get<double>(effects.NoteSpeed(ChartStart - RhythmDuration{1}, {}, "Speed")) == 1,
                        "Before its time a speed does not hold.");
            }
        }
    } // namespace

    // ChartBeats: before the first span, at a tempo change, held through a delay, and after a negative delay.
    void TestChartBeats()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.notes = {{.position = {4, {}}, .keyType = 1}};
        pattern.timing = {{{1, {}}, TimingDirectiveType::Bpm, 240},
                          {{2, {}}, TimingDirectiveType::DelayMilliseconds, 500},
                          {{3, {}}, TimingDirectiveType::DelayMilliseconds, -250}};
        const auto timeline = MakeTimeline(pattern);
        const auto timing = timeline.Timing();
        struct Point
        {
            long long milliseconds;
            long double wholeNotes;
        };
        constexpr std::array Points{Point{-1'000, -.5L}, Point{0, 0},          Point{1'000, .5L},  Point{2'000, 1},
                                    Point{2'500, 1.5L},  Point{3'000, 2},      Point{3'250, 2},    Point{3'500, 2},
                                    Point{3'750, 2.25L}, Point{4'249, 2.749L}, Point{4'250, 3.0L}, Point{4'500, 3.25L}};
        for (const auto &point : Points)
        {
            const auto beat = timing.beats.WholeNotesAt(RhythmTime{point.milliseconds * 1'000});
            Require(std::abs(beat - point.wholeNotes) < 1e-9L,
                    std::format("The beat at {} ms is {}.", point.milliseconds, static_cast<double>(beat)));
        }
        Require(timing.measureStarts.size() == timeline.MeasureSpans().size() && timing.baseBpm == 120,
                "Every measure keeps its start.");
        for (std::size_t i = 0; i < timing.measureStarts.size(); ++i)
            Require(timing.measureStarts[i] == timeline.MeasureSpans()[i].begin, "Measure starts are the timeline's.");
    }

    void TestTimedChart()
    {
        RequireSessionAsGiven();
        RequirePlays();
        RequireEffects();
    }
} // namespace tests
