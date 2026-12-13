#include "Editing/ChartEditor.h"
#include "ReplaySupport.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "Taiko/Submodules/TaikoAudioPreview.h"
#include "Taiko/Submodules/TaikoSoundIds.h"
#include <format>

namespace tests
{
    namespace
    {
        // At 120 BPM a whole note is 2 s, so every microsecond of the fixtures is an exact position.
        constexpr std::int64_t MeasureMicroseconds = 2'000'000;
        constexpr RhythmTime RollTail{1'000'000};
        // GOOD at judge level 50.
        constexpr RhythmDuration GoodHalfWindow{54'500}, OneMicrosecond{1};
        constexpr std::size_t RollHits = 5;

        [[nodiscard]] MusicalPosition PositionAt(const RhythmTime time)
        {
            return {time.count() / MeasureMicroseconds, {time.count() % MeasureMicroseconds, MeasureMicroseconds}};
        }

        class ChartBuilder final
        {
          public:
            ChartBuilder()
            {
                pattern_.mode = "Taiko";
                pattern_.baseBpm = 120;
                pattern_.judgementLevel = 50;
            }
            ChartBuilder &Tap(const TaikoNoteType type, const RhythmTime at)
            {
                return Add(type, TaikoPatternAction::Down, at, {});
            }
            ChartBuilder &Head(const TaikoNoteType type, const RhythmTime at, std::vector<std::string> extra)
            {
                return Add(type, TaikoPatternAction::LongNoteStart, at, std::move(extra));
            }
            ChartBuilder &Tail(const TaikoNoteType type, const RhythmTime at)
            {
                return Add(type, TaikoPatternAction::LongNoteEnd, at, {});
            }
            ChartBuilder &Long(const TaikoNoteType type, const RhythmTime from, const RhythmTime to,
                               std::vector<std::string> extra)
            {
                return Head(type, from, std::move(extra)).Tail(type, to);
            }
            [[nodiscard]] const PatternDocument &Pattern() const noexcept { return pattern_; }

          private:
            ChartBuilder &Add(const TaikoNoteType type, const TaikoPatternAction action, const RhythmTime at,
                              std::vector<std::string> extra)
            {
                pattern_.notes.push_back({.position = PositionAt(at),
                                          .keyType = static_cast<int>(type),
                                          .actionType = static_cast<int>(action),
                                          .extraData = std::move(extra),
                                          .sourceOrder = pattern_.notes.size()});
                return *this;
            }
            PatternDocument pattern_;
        };
        [[nodiscard]] const std::vector<std::string> &FiveHits()
        {
            static const std::vector<std::string> extra{"HitCount=5"};
            return extra;
        }
        [[nodiscard]] ChartBuilder RollChart(const TaikoNoteType roll = TaikoNoteType::Roll)
        {
            ChartBuilder chart;
            chart.Long(roll, {}, RollTail, FiveHits());
            return chart;
        }

        [[nodiscard]] std::unique_ptr<PlaySession> SessionOf(const PatternDocument &pattern,
                                                             const PlaySessionOptions &options = {},
                                                             const EffectDocument &effects = {})
        {
            auto loaded = TaikoMode{options}.CreateSession(pattern, effects);
            Require(loaded.Succeeded(), "The roll focus fixture must load.");
            return std::move(loaded.session);
        }

        struct Press
        {
            RhythmTime time{};
            PhysicalKey key{};
        };
        // `count` Don presses inside the roll, 100 ms apart from 0.1 s.
        [[nodiscard]] std::vector<Press> Rolling(const std::size_t count)
        {
            std::vector<Press> presses;
            for (std::size_t i = 0; i < count; ++i)
                presses.push_back({RhythmTime{100'000 * static_cast<std::int64_t>(i + 1)}, 'C'});
            return presses;
        }
        [[nodiscard]] std::vector<Press> Then(std::vector<Press> presses, const std::initializer_list<Press> more)
        {
            presses.insert(presses.end(), more);
            return presses;
        }

        // Everything a play's outcome can be told by; equal outcomes have equal counts, combo, accuracy, score and HP.
        struct Outcome
        {
            std::array<std::size_t, 6> judgements{};
            std::size_t ok{}, poor{}, maximumCombo{}, rollHits{};
            std::uint32_t accuracy{}, score{};
            double hp{};
            [[nodiscard]] bool operator==(const Outcome &) const = default;
            [[nodiscard]] std::string Text() const
            {
                std::string counts;
                for (const auto count : judgements)
                    counts += std::to_string(count) + "/";
                return std::format("{} ok {} poor {} combo {} roll {} accuracy {} score {} hp {}", counts, ok, poor,
                                   maximumCombo, rollHits, accuracy, score, hp);
            }
        };
        [[nodiscard]] Outcome OutcomeOf(const IPlayResult &result)
        {
            const auto &taiko = dynamic_cast<const TaikoPlayResult &>(result);
            return {taiko.judgements,        taiko.okCount,
                    taiko.poorCount,         taiko.summary.maximumCombo,
                    taiko.notes.front().acceptedHits + taiko.notes.front().acceptedTicks,
                    taiko.summary.accuracy.Units(), taiko.summary.score,
                    taiko.summary.hpGauges.front().percent};
        }

        // Presses in order on frames `step` apart, or with no frame but the one before each time when step is zero.
        // Each key is let go 1 us later, after every press of the same microsecond.
        void Drive(ScriptedAttempt &attempt, const std::span<const Press> presses, RhythmTime now,
                   const RhythmDuration step)
        {
            for (std::size_t i = 0; i < presses.size();)
            {
                const auto at = presses[i].time;
                if (step > RhythmDuration::zero())
                    for (; now < at - OneMicrosecond; now += step)
                        static_cast<void>(attempt.Session().Update(now));
                static_cast<void>(attempt.Session().Update(at - OneMicrosecond));
                const auto first = i;
                for (; i < presses.size() && presses[i].time == at; ++i)
                    attempt.Press(presses[i].key, at);
                for (auto released = first; released < i; ++released)
                    attempt.Release(presses[released].key, at + OneMicrosecond);
                now = at + 2 * OneMicrosecond;
            }
        }
        constexpr RhythmTime Finish{8'000'000};

        [[nodiscard]] std::unique_ptr<IPlayResult> PlayChart(const PatternDocument &pattern,
                                                        const std::span<const Press> presses,
                                                        const PlaySessionOptions &options = {},
                                                        const EffectDocument &effects = {},
                                                        const RhythmDuration step = ScriptedAttempt::FrameStep)
        {
            ScriptedAttempt attempt(SessionOf(pattern, options, effects));
            Drive(attempt, presses, ScriptedAttempt::Start, step);
            attempt.Run(presses.empty() ? ScriptedAttempt::Start : presses.back().time + 2 * OneMicrosecond, Finish);
            auto result = attempt.End(PlayEndReason::Completed, Finish);
            RequireReplayMatches(*SessionOf(pattern, options, effects), *result, "roll focus");
            return result;
        }

        // The same play at every frame rate must give `expected`.
        void RequireOutcome(const PatternDocument &pattern, const std::span<const Press> presses, const Outcome &expected,
                            const std::string &name)
        {
            for (const RhythmDuration step : {ScriptedAttempt::FrameStep, RhythmDuration{1'000}, RhythmDuration{}})
            {
                const auto outcome = OutcomeOf(*PlayChart(pattern, presses, {}, {}, step));
                Require(outcome == expected, std::format("{} (frames of {} us): got {}, expected {}", name, step.count(),
                                                         outcome.Text(), expected.Text()));
            }
        }
        // What the presses give when the roll is far from the note, so that nothing competes: the roll's hits, then
        // one press `error` from the note.
        [[nodiscard]] Outcome Apart(const std::size_t rollHits, const RhythmDuration error, const PhysicalKey key = 'C')
        {
            constexpr RhythmTime Far{4'000'000};
            const auto chart = RollChart().Tap(TaikoNoteType::Don, Far);
            return OutcomeOf(*PlayChart(chart.Pattern(), Then(Rolling(rollHits), {{Far + error, key}})));
        }
        [[nodiscard]] Outcome WithRollHits(Outcome outcome, const std::size_t hits)
        {
            outcome.rollHits = hits;
            return outcome;
        }

        [[nodiscard]] const INote &NoteAt(ScriptedAttempt &attempt, const std::size_t index)
        {
            return attempt.Session().Gear().Lanes().front().Notes()[index];
        }
    } // namespace

    // A roll with every hit taken gives the next note its input as soon as that note is within its GOOD range
    // (user decision). The first rows are the plays that missed the note before.
    void TestFilledRollGivesNextNoteItsInput()
    {
        const auto at = [](const std::int64_t milliseconds) { return RhythmTime{milliseconds * 1'000}; };
        {
            const auto chart = RollChart().Tap(TaikoNoteType::Don, RollTail);
            RequireOutcome(chart.Pattern(), Then(Rolling(4), {{RollTail, 'C'}, {RollTail, 'M'}}),
                           Apart(5, {}), "the last hit and the note in one microsecond");
            RequireOutcome(chart.Pattern(), Then(Rolling(3), {{RollTail, 'C'}, {RollTail, 'M'}, {RollTail, 'V'}}),
                           Apart(5, {}), "the last two hits and the note in one microsecond");
            RequireOutcome(chart.Pattern(), Then(Rolling(5), {{at(990), 'C'}}), Apart(5, at(-10)), "10 ms before the tail");
            RequireOutcome(chart.Pattern(), Then(Rolling(5), {{RollTail, 'C'}}), Apart(5, {}), "on the tail");
            RequireOutcome(chart.Pattern(), Then(Rolling(5), {{at(1'005), 'C'}}), Apart(5, at(5)), "5 ms after the tail");
            RequireOutcome(chart.Pattern(), Then(Rolling(5), {{at(990), 'D'}}), Apart(5, at(-10), 'D'),
                           "the other colour is the note's POOR");
            // One microsecond decides between the note's GOOD and one more hit of the roll.
            const auto edge = RollTail - GoodHalfWindow;
            RequireOutcome(chart.Pattern(), Then(Rolling(5), {{edge, 'C'}}), Apart(5, -GoodHalfWindow), "at the GOOD edge");
            RequireOutcome(chart.Pattern(), Then(Rolling(5), {{edge - OneMicrosecond, 'C'}, {RollTail, 'C'}}),
                           WithRollHits(Apart(5, {}), 6), "1 us before the GOOD edge");
        }
        {
            const auto chart = RollChart().Tap(TaikoNoteType::Don, at(1'030));
            RequireOutcome(chart.Pattern(), Then(Rolling(5), {{at(995), 'C'}}), Apart(5, at(-35)),
                           "a note 30 ms after the tail, hit inside the roll");
        }
        {
            // Out of the note's GOOD range the roll still takes what comes, and ends at its tail.
            const auto chart = RollChart().Tap(TaikoNoteType::Don, at(1'200));
            RequireOutcome(chart.Pattern(), Then(Rolling(5), {{at(700), 'C'}, {at(999), 'K'}, {at(1'200), 'C'}}),
                           WithRollHits(Apart(5, {}), 7), "extra hits far from the note");
        }
        const auto roll = RollChart().Tap(TaikoNoteType::Don, RollTail);
        const auto bigRoll = RollChart(TaikoNoteType::BigRoll).Tap(TaikoNoteType::Don, RollTail);
        const auto presses = Then(Rolling(5), {{at(980), 'C'}});
        Require(OutcomeOf(*PlayChart(roll.Pattern(), presses)) == OutcomeOf(*PlayChart(bigRoll.Pattern(), presses)),
                "A big roll follows the same rule.");
    }

    // An unfilled roll keeps the focus to its tail, as before, and scores the share it took.
    void TestUnfilledRollKeepsFocus()
    {
        const auto chart = RollChart().Tap(TaikoNoteType::Don, RollTail + RhythmDuration{30'000});
        const auto at = [](const std::int64_t milliseconds) { return RhythmTime{milliseconds * 1'000}; };
        // 995 ms is within the note's GOOD, but it is the roll's fourth hit; the note is hit on its own time.
        RequireOutcome(chart.Pattern(), Then(Rolling(3), {{at(995), 'C'}, {at(1'030), 'C'}}), Apart(4, {}),
                       "the fourth hit of five");
        const auto touching = RollChart().Tap(TaikoNoteType::Don, RollTail);
        RequireOutcome(touching.Pattern(), Then(Rolling(2), {{RollTail, 'C'}, {RollTail, 'M'}, {at(1'004), 'C'}}),
                       Apart(4, at(4)), "two hits on the tail still belong to the roll");
        const auto untouched = OutcomeOf(*PlayChart(touching.Pattern(), std::array{Press{at(1'004), 'C'}}));
        Require(untouched == Apart(0, at(4)) && untouched.judgements[static_cast<std::size_t>(JudgementGrade::Miss)] == 1,
                "A roll nobody hit is a MISS and leaves the note alone.");
    }

    // Time alone moves the focus, at the note's own GOOD range: its judge level and syncopation count, and what kind
    // the next note is does not matter. Other long notes keep their rules.
    void TestRollFocusMovesWithTime()
    {
        const auto movesAt = [](const PatternDocument &pattern, const RhythmTime edge, const std::string &name,
                                const PlaySessionOptions &options = {}, const EffectDocument &effects = {})
        {
            ScriptedAttempt attempt(SessionOf(pattern, options, effects));
            const auto hits = Rolling(RollHits);
            Drive(attempt, hits, ScriptedAttempt::Start, {});
            static_cast<void>(attempt.Session().Update(edge - OneMicrosecond));
            Require(NoteAt(attempt, 0).State() == NoteState::Active, name + ": the roll waits until the GOOD edge.");
            const auto moved = attempt.Session().Update(edge);
            Require(NoteAt(attempt, 0).State() == NoteState::Completed && HasEvent(moved, NoteEventType::Completed),
                    name + ": the roll completes at the GOOD edge without an input.");
            Require(moved.finalizedAccuracies.size() == 1 && moved.finalizedAccuracies.front().Score().Units() == 100'000'000,
                    name + ": it completes once, at 100%.");
            Require(attempt.Session().Gear().Lanes().front().CurrentNote()->Id() == NoteAt(attempt, 1).Id(),
                    name + ": the next note has the focus.");
            const auto again = attempt.Session().Update(RollTail);
            Require(!HasEvent(again, NoteEventType::Completed), name + ": the tail does not complete it again.");
        };
        for (const auto type : {TaikoNoteType::Don, TaikoNoteType::Kat, TaikoNoteType::BigDon, TaikoNoteType::BigKat,
                                TaikoNoteType::Purple})
            movesAt(RollChart().Tap(type, RollTail).Pattern(), RollTail - GoodHalfWindow,
                    "tap " + std::to_string(static_cast<int>(type)));
        // A long note may not start on the tail (GAME-06), so it starts 10 ms after it.
        const auto longHead = RollTail + RhythmDuration{10'000};
        for (const auto type : {TaikoNoteType::Roll, TaikoNoteType::BigRoll, TaikoNoteType::TickRoll,
                                TaikoNoteType::BigTickRoll, TaikoNoteType::Balloon, TaikoNoteType::DengDeng,
                                TaikoNoteType::Buzz})
            movesAt(RollChart().Long(type, longHead, longHead + RhythmDuration{990'000}, {"Action=Don"}).Pattern(),
                    longHead - GoodHalfWindow, "long note " + std::to_string(static_cast<int>(type)));

        const auto chart = RollChart().Tap(TaikoNoteType::Don, RollTail);
        PlaySessionOptions strict;
        strict.play.judgeLevel = JudgeLevel{100};
        movesAt(chart.Pattern(), RollTail - GoodHalfWindow / 2, "judge level 100", strict);
        PlaySessionOptions fast;
        fast.play.accelerate = 2;
        movesAt(chart.Pattern(), RollTail - GoodHalfWindow, "accelerate 2", fast);
        // Syncopation adds 10 ms to the note's own range; the roll's head decides nothing here.
        const auto zone = ChartParser{}.ParseEffect("[Zone]\n1,1/4,#Syncopation ON\n2,0/1,#Syncopation OFF\n", "zone.yme");
        Require(zone.Succeeded(), "The syncopation fixture must parse.");
        movesAt(chart.Pattern(), RollTail - GoodHalfWindow - RhythmDuration{10'000}, "syncopation", {}, zone.document);

        // Level 1 makes GOOD 2.7 s wide: the fifth hit itself ends the roll for the sixth.
        PlaySessionOptions loose;
        loose.play.judgeLevel = JudgeLevel{1};
        const auto wide = OutcomeOf(*PlayChart(chart.Pattern(), Rolling(6), loose));
        Require(wide.rollHits == RollHits && wide.judgements[5] == 0,
                "The hit that fills the roll is the roll's; the next one is the note's.");

        // Nothing follows: the roll ends at its tail, however many hits came.
        ScriptedAttempt last(SessionOf(RollChart().Pattern()));
        Drive(last, Rolling(8), ScriptedAttempt::Start, {});
        static_cast<void>(last.Session().Update(RollTail - OneMicrosecond));
        Require(NoteAt(last, 0).State() == NoteState::Active && NoteAt(last, 0).Progress()->accepted == 8,
                "A filled roll with no note after it takes hits to its tail.");
        Require(HasEvent(last.Session().Update(RollTail), NoteEventType::Completed), "It completes at the tail.");
    }

    // The next note may be a long one whose body has not begun: presses before its head are refused without a judgement
    // and sound like free input, no longer like the roll.
    void TestRollFocusBeforeLongNote()
    {
        const auto head = RollTail + RhythmDuration{10'000};
        const auto chart = RollChart().Long(TaikoNoteType::Roll, head, head + RhythmDuration{990'000}, FiveHits());
        ScriptedAttempt attempt(SessionOf(chart.Pattern()));
        Drive(attempt, Rolling(RollHits), ScriptedAttempt::Start, {});
        const auto edge = head - GoodHalfWindow;
        const auto press = [&attempt](const RhythmTime at)
        {
            auto result = attempt.Session().ProcessInput('C', InputEdge::Pressed, at);
            static_cast<void>(attempt.Session().ProcessInput('C', InputEdge::Released, at));
            return result;
        };
        const auto extra = press(edge - OneMicrosecond);
        Require(HasEvent(extra, NoteEventType::TickAccepted) && extra.audioCues.front().bus == "TickSound",
                "Until the next note is within GOOD the filled roll takes the press with the roll's sound.");
        const auto early = press(edge);
        Require(HasEvent(early, NoteEventType::InputRejected) && !HasEvent(early, NoteEventType::TickAccepted),
                "A press before the next roll's head is not judged.");
        Require(early.audioCues.size() == 1 && early.audioCues.front().bus == "UserInputFeedback" &&
                    early.audioCues.front().sound == DonFreeInput,
                "It sounds like an input no note takes.");
        Require(std::ranges::none_of(early.events, IsPoor), "It is no POOR.");
        const auto first = press(head);
        Require(HasEvent(first, NoteEventType::TickAccepted) && NoteAt(attempt, 1).Progress()->accepted == 1,
                "The next roll takes hits from its head.");
    }

    // Rewind undoes an early end with the judgements after its target, wherever the target lies.
    void TestRollFocusRewind()
    {
        const auto chart = RollChart().Tap(TaikoNoteType::Don, RollTail).Tap(TaikoNoteType::Kat, RhythmTime{1'500'000});
        const auto all = Then(Rolling(5), {{RhythmTime{980'000}, 'C'}, {RhythmTime{1'500'000}, 'D'}});
        const auto straight = OutcomeOf(*PlayChart(chart.Pattern(), all));
        for (const std::int64_t target : {-1'000'000, 250'000, 946'000, 960'000, 985'000, 1'200'000})
        {
            ScriptedAttempt attempt(SessionOf(chart.Pattern()));
            Drive(attempt, all, ScriptedAttempt::Start, ScriptedAttempt::FrameStep);
            attempt.Pause(RhythmTime{1'600'000});
            attempt.Session().Rewind(RhythmTime{1'600'000}, RhythmTime{target});
            std::vector<Press> rest;
            std::ranges::copy_if(all, std::back_inserter(rest),
                                 [target](const Press &press) { return press.time >= RhythmTime{target}; });
            Drive(attempt, rest, RhythmTime{target}, ScriptedAttempt::FrameStep);
            attempt.Run(RhythmTime{1'600'000}, Finish);
            const auto result = attempt.End(PlayEndReason::Completed, Finish);
            auto outcome = OutcomeOf(*result);
            outcome.hp = straight.hp; // The pause froze it.
            Require(outcome == straight, std::format("Rewind to {} us: got {}, expected {}", target, outcome.Text(),
                                                     straight.Text()));
            RequireReplayMatches(*SessionOf(chart.Pattern()), *result, "roll focus rewind");
        }
    }

    // The rules of the other long notes stay: a press within the next note's GOOD while they still wait is theirs.
    void TestOtherLongNotesKeepFocusRules()
    {
        const auto note = RollTail + RhythmDuration{30'000};
        const auto stateAt = [note](const TaikoNoteType type, const std::span<const Press> presses)
        {
            const auto chart = ChartBuilder{}
                                   .Long(type, {}, RollTail, {"HitCount=5", "TickDivision=8", "Action=Don"})
                                   .Tap(TaikoNoteType::Don, note);
            ScriptedAttempt attempt(SessionOf(chart.Pattern()));
            Drive(attempt, presses, ScriptedAttempt::Start, {});
            static_cast<void>(attempt.Session().Update(note - GoodHalfWindow));
            return NoteAt(attempt, 0).State();
        };
        std::vector<Press> alternating = Rolling(5);
        for (std::size_t i = 1; i < alternating.size(); i += 2)
            alternating[i].key = 'D';
        for (const auto type : {TaikoNoteType::Balloon, TaikoNoteType::DengDeng})
        {
            const auto presses = type == TaikoNoteType::DengDeng ? alternating : Rolling(5);
            Require(stateAt(type, presses) == NoteState::Completed, "A counted note is done with its last hit.");
            Require(stateAt(type, std::span(presses).first(4)) != NoteState::Completed,
                    "An unfilled counted note keeps the focus.");
        }
        for (const auto type : {TaikoNoteType::TickRoll, TaikoNoteType::BigTickRoll, TaikoNoteType::Buzz})
            Require(stateAt(type, {}) != NoteState::Completed, "Ticks still waiting keep the focus.");
    }

    // An ordinary note at the time a long note ends plays whichever line comes first, with one Warning, and the audio
    // preview sounds it. Notes truly inside are still left out.
    void TestNoteAtLongNoteEnd()
    {
        const auto warnings = [](const ModeLoadResult &loaded, const std::string_view text)
        {
            return std::ranges::count_if(loaded.diagnostics, [text](const Diagnostic &diagnostic) {
                return diagnostic.severity == DiagnosticSeverity::Warning && diagnostic.message.find(text) != std::string::npos;
            });
        };
        for (const auto type : {TaikoNoteType::Roll, TaikoNoteType::BigRoll, TaikoNoteType::TickRoll,
                                TaikoNoteType::BigTickRoll, TaikoNoteType::Balloon, TaikoNoteType::DengDeng,
                                TaikoNoteType::Buzz})
        {
            const std::vector<std::string> extra{"Action=Don"};
            const auto before = ChartBuilder{}.Head(type, {}, extra).Tap(TaikoNoteType::Kat, RollTail).Tail(type, RollTail);
            const auto after = ChartBuilder{}.Long(type, {}, RollTail, extra).Tap(TaikoNoteType::Kat, RollTail);
            const auto inside = ChartBuilder{}
                                    .Head(type, {}, extra)
                                    .Tap(TaikoNoteType::Kat, RollTail - OneMicrosecond)
                                    .Tail(type, RollTail);
            for (const auto *chart : {&before, &after})
            {
                const auto loaded = TaikoMode{}.CreateSession(chart->Pattern());
                Require(loaded.Succeeded() && loaded.session->PlayableNoteCount() == 2, "Both notes play.");
                Require(loaded.diagnostics.size() == 1 && warnings(loaded, "same time as the end") == 1,
                        "The note is reported once.");
                const ChartEditor editor(chart->Pattern());
                const auto preview = BuildTaikoAudioPreview(chart->Pattern(), {}, editor.Timeline(), editor.Notes());
                Require(std::ranges::count_if(preview.cues, [](const TaikoPreviewCue &cue)
                                              { return cue.time == RollTail && cue.sound == KatHit; }) == 1,
                        "The preview sounds the note.");
            }
            const auto loaded = TaikoMode{}.CreateSession(inside.Pattern());
            Require(loaded.session->PlayableNoteCount() == 1 && warnings(loaded, "inside an active long note") == 1,
                    "A note 1 us before the end is inside and still ignored.");
        }
        // The line order does not change the play.
        const auto presses = Then(Rolling(5), {{RollTail, 'C'}});
        const auto first = ChartBuilder{}.Head(TaikoNoteType::Roll, {}, FiveHits()).Tap(TaikoNoteType::Don, RollTail)
                               .Tail(TaikoNoteType::Roll, RollTail);
        const auto last = RollChart().Tap(TaikoNoteType::Don, RollTail);
        Require(PlayChart(first.Pattern(), presses)->Summary().score == PlayChart(last.Pattern(), presses)->Summary().score &&
                    PlayChart(first.Pattern(), presses)->Summary().score == 100'000'000,
                "Both line orders play to 100%.");
        // After a head no tail closes the lane is taken: the end of an earlier long note changes nothing there.
        const auto unended = RollChart().Head(TaikoNoteType::Roll, RollTail + OneMicrosecond, {})
                                 .Tap(TaikoNoteType::Don, RollTail + RhythmDuration{2});
        Require(TaikoMode{}.CreateSession(unended.Pattern()).session->PlayableNoteCount() == 1,
                "A note after an unclosed head stays ignored.");
    }

    // Thousands of rolls that each hand over to a note on their tail: every note is hit, and the time grows with the
    // number of notes only.
    void TestRollFocusManyNotes()
    {
        const auto measure = [](const std::int64_t count)
        {
            constexpr std::int64_t Spacing = 250'000, Length = 100'000;
            ChartBuilder chart;
            std::vector<Press> presses;
            for (std::int64_t i = 0; i < count; ++i)
            {
                const RhythmTime head{i * Spacing}, tail = head + RhythmDuration{Length};
                chart.Long(TaikoNoteType::Roll, head, tail, FiveHits()).Tap(TaikoNoteType::Don, tail);
                for (std::int64_t hit = 0; hit < 4; ++hit)
                    presses.push_back({head + RhythmDuration{hit * 10'000}, 'C'});
                presses.push_back({tail, 'C'});
                presses.push_back({tail, 'M'});
            }
            ScriptedAttempt attempt(SessionOf(chart.Pattern()));
            const auto begin = std::chrono::steady_clock::now();
            Drive(attempt, presses, {}, RhythmDuration{4'000});
            const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;
            static_cast<void>(attempt.Session().Update(presses.back().time + RhythmDuration{Spacing}));
            Require(attempt.Session().Score() == 100'000'000 &&
                        attempt.Session().Statistics().maximumCombo == static_cast<std::size_t>(count) * 2,
                    "Every roll and every note on its tail is hit.");
            std::cout << std::format("Roll focus: {} rolls in {:.1f} ms\n", count, spent.count());
        };
        for (const std::int64_t count : {500, 1'000, 4'000})
            measure(count);
    }
} // namespace tests
