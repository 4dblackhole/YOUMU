#include "TestSupport.h"
#include "Model/Submodules/LongNotePairing.h"
#include "Mode/Submodules/AutomationPlayback.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "Taiko/Submodules/TaikoAudioPreview.h"
#include "Taiko/Submodules/TaikoChartNotes.h"
#include "../../ChartFixtures.h"

namespace tests
{
    void TestDengDengEitherStart()
    {
        for (const char first : {'C', 'D'})
        {
            auto pattern = MakeLongPattern(TaikoNoteType::DengDeng, {"HitCount=3"});
            pattern.patternOffsetMilliseconds = 500;
            auto loaded = TaikoMode{}.CreateSession(pattern);
            Require(loaded.Succeeded(), "Either-start DengDeng fixture must load.");
            auto &session = *loaded.session;
            const auto &note = session.Gear().Lanes().front().Notes().front();
            const char other = first == 'C' ? 'D' : 'C';
            const auto reject = [&](char key, std::int64_t us, std::size_t count, InputEdge edge)
            {
                const auto state = note.State();
                const auto result = session.ProcessInput(key, edge, RhythmTime{us});
                Require(note.Progress() == NoteProgress{count, 3} && note.State() == state &&
                            !HasEvent(result, NoteEventType::HitAccepted),
                        "Wrong/released/out-of-range input must not change the phase, count or emit a timing rejection.");
                Require(std::ranges::all_of(result.events,
                                            [](const auto &event)
                                            { return event.judgement.grade == JudgementGrade::Unjudged; }),
                        "Wrong/released/out-of-range input must not change the phase, count or emit a timing rejection.");
            };
            const auto accept = [&](char key, std::int64_t us, std::size_t count)
            {
                const auto result = session.ProcessInput(key, InputEdge::Pressed, RhythmTime{us});
                const auto sound = key == 'C' ? "Taiko.Don.Hit" : "Taiko.Kat.Hit";
                Require(HasEvent(result, NoteEventType::HitAccepted) && note.Progress() == NoteProgress{count, 3} &&
                        result.audioCues.size() == 1,
                        "Accepted alternation must count once and sound the actual action, including Kat-first.");
                Require(result.audioCues.front().sound == sound,
                        "Accepted alternation must count once and sound the actual action, including Kat-first.");
            };
            reject(other, 499'999, 0, InputEdge::Pressed);
            reject(other, 500'000, 0, InputEdge::Released);
            accept(first, 900'000, 1);
            reject(first, 910'000, 1, InputEdge::Pressed);
            accept(other, 920'000, 2);
            reject(other, 930'000, 2, InputEdge::Pressed);
            accept(first, 940'000, 3);
            Require(note.Accuracy().Score().Units() == 100'000'000,
                    "Wrong presses between correct alternations must not reduce full completion accuracy.");
            session.Reset();
            Require(note.Progress() == NoteProgress{0, 3}, "Reset must restore the initial unbound phase.");
            // Start with the opposite action after Reset, proving the prior phase is gone.
            accept(other, 500'000, 1);
            reject(other, 510'000, 1, InputEdge::Pressed);
            accept(first, 520'000, 2);
            static_cast<void>(session.Update(RhythmTime{1'500'000}));
            const auto result = session.TakeResult(PlayEndReason::Completed, RhythmTime{1'500'000});
            const auto *taiko = dynamic_cast<const TaikoPlayResult *>(result.get());
            if (!taiko)
                throw std::runtime_error("Wrong-order result must be a Taiko result.");
            Require(taiko->poorCount == 0 && taiko->timingErrors.empty(),
                    "Wrong order must not add POOR/timing samples or subtract from the two accepted hits.");
            Require(taiko->summary.accuracy.Units() == 66'666'666,
                    "Wrong order must not add POOR/timing samples or subtract from the two accepted hits.");
        }
        // Explicit YME sound assignments still override action-based default sounds.
        auto pattern = MakeLongPattern(TaikoNoteType::DengDeng, {"HitCount=3"});
        pattern.notes.front().hitSound = "1";
        EffectDocument effects;
        effects.hitSounds["1"] = "explicit.wav";
        auto loaded = TaikoMode{}.CreateSession(pattern, effects);
        Require(loaded.Succeeded(), "Explicit Kat-first sound fixture must load.");
        const auto hit = loaded.session->ProcessInput('D', InputEdge::Pressed, RhythmTime{});
        Require(hit.audioCues.size() == 1 && hit.audioCues.front().sound == "Chart.HitSound.1",
                "Kat-first must preserve the authored sound override.");
    }

    void TestCountOnlyRollHeadJudgements()
    {
        for (const auto type : {TaikoNoteType::Roll, TaikoNoteType::BigRoll, TaikoNoteType::Balloon,
                                TaikoNoteType::DengDeng})
        {
            auto pattern = MakeLongPattern(type, {"HitCount=3"});
            pattern.patternOffsetMilliseconds = 500;
            auto loaded = TaikoMode{}.CreateSession(pattern);
            Require(loaded.Succeeded(), "Count-only interval fixture must load.");
            auto &session = *loaded.session;
            const auto &note = session.Gear().Lanes().front().Notes().front();
            const auto ungraded = [](const NoteProcessResult &result)
            {
                return std::ranges::all_of(result.events, [](const auto &event)
                                           { return event.judgement.grade == JudgementGrade::Unjudged; });
            };
            for (const auto us : {430'000, 500'000, 900'000, 1'500'000})
                Require(note.Preview({RhythmTime{us}, 1, 'C'}).grade == JudgementGrade::Unjudged,
                        "Count-only heads must never supply a timing grade.");
            const auto before = session.ProcessInput('C', InputEdge::Pressed, RhythmTime{430'000});
            Require(ungraded(before) && note.Accuracy().acceptedHits == 0,
                    "An early head input must be ungraded and must not count.");
            // The first hit is far beyond BAD; only the remaining interval and count matter.
            for (int index = 0; index < 3; ++index)
            {
                const char key = type == TaikoNoteType::DengDeng && index == 1 ? 'D' : 'C';
                const auto hit = session.ProcessInput(key, InputEdge::Pressed,
                                                      RhythmTime{900'000 + index * 100'000});
                Require(ungraded(hit), "Accepted count-only hits must not create head timing feedback.");
            }
            static_cast<void>(session.Update(RhythmTime{1'500'000}));
            Require(note.Accuracy().finalized && note.Accuracy().Score().Units() == 100'000'000,
                    "A late start meeting the count before the tail must earn full accuracy.");
            session.Reset();
            static_cast<void>(session.ProcessInput('C', InputEdge::Pressed, RhythmTime{500'000}));
            const char second = type == TaikoNoteType::DengDeng ? 'D' : 'C';
            static_cast<void>(session.ProcessInput(second, InputEdge::Pressed, RhythmTime{1'500'000}));
            static_cast<void>(session.Update(RhythmTime{1'500'000}));
            Require(note.Accuracy().Score().Units() == 66'666'666 && note.Accuracy().acceptedHits == 2,
                    "Both interval boundaries count, and partial accuracy retains six decimal places.");
            session.Reset();
            static_cast<void>(session.ProcessInput('C', InputEdge::Pressed, RhythmTime{1'500'001}));
            Require(note.Accuracy().acceptedHits == 0 && note.Accuracy().Score().Units() == 0,
                    "Inputs after the tail must not count.");
        }
        for (const auto type : {TaikoNoteType::TickRoll, TaikoNoteType::Buzz})
        {
            auto loaded = TaikoMode{}.CreateSession(MakeLongPattern(
                type, type == TaikoNoteType::Buzz ? std::vector<std::string>{"Action=Don"} : std::vector<std::string>{}));
            Require(loaded.Succeeded(), "Timing-based long-note fixture must load.");
            const auto &note = loaded.session->Gear().Lanes().front().Notes().front();
            Require(note.Preview({RhythmTime{20'000}, 1, 'C'}).grade == JudgementGrade::Great,
                    "TickRoll and Buzz must retain their start timing judgement.");
        }
    }

    void TestTaikoRollAndTickRollRules()
    {
        TaikoMode taiko;
        ModeLoadResult roll = taiko.CreateSession(MakeLongPattern(TaikoNoteType::Roll));
        Require(roll.Succeeded(), "Roll must create a playable session.");
        const NoteProcessResult don = roll.session->ProcessInput(
            'C', InputEdge::Pressed, RhythmTime{100'000});
        const NoteProcessResult kat = roll.session->ProcessInput(
            'D', InputEdge::Pressed, RhythmTime{200'000});
        Require(HasEvent(don, NoteEventType::TickAccepted) &&
                    HasEvent(kat, NoteEventType::TickAccepted),
                "Roll must accept arbitrary Don and Kat presses in its interval.");

        ModeLoadResult tickRoll = taiko.CreateSession(
            MakeLongPattern(TaikoNoteType::TickRoll, {"TickDivision=16"}));
        Require(tickRoll.Succeeded(), "TickRoll must create a playable session.");
        Require(tickRoll.session->FindNotePresentation(1)->tickTimes.size() == 9,
                "TickRoll presentation must expose every authored tick to the scene.");
        const NoteProcessResult first = tickRoll.session->ProcessInput(
            'C', InputEdge::Pressed, RhythmTime::zero());
        const NoteProcessResult duplicate = tickRoll.session->ProcessInput(
            'D', InputEdge::Pressed, RhythmTime::zero());
        const NoteProcessResult outsideGood = tickRoll.session->ProcessInput(
            'C', InputEdge::Pressed, RhythmTime{70'000});
        const NoteProcessResult insideGood = tickRoll.session->ProcessInput(
            'D', InputEdge::Pressed, RhythmTime{71'000});
        Require(HasEvent(first, NoteEventType::TickAccepted) && !HasEvent(duplicate, NoteEventType::TickAccepted) &&
                !HasEvent(outsideGood, NoteEventType::TickAccepted),
                "TickRoll must cap each tick to one hit and use the Good window.");
        Require(HasEvent(insideGood, NoteEventType::TickAccepted),
                "TickRoll must cap each tick to one hit and use the Good window.");

        Require(tickRoll.session->Gear().Lanes().front().Notes().front().ProcessedTickCount() == 2,
                "An accepted early tick must count as processed before its scheduled time.");
        const auto tickSnapshot =
            tickRoll.session->Gear().BuildSnapshot(RhythmTime{71'000}, RhythmDuration{2'000'000});
        Require(tickSnapshot.notes.front().processedTicks == 2,
                "Rendering must receive the rule's processed tick prefix.");
        tickRoll.session->Reset();
        Require(tickRoll.session->Gear().Lanes().front().Notes().front().ProcessedTickCount() == 0,
                "Reset must restore all tick markers.");

        ModeLoadResult bigTickRoll = taiko.CreateSession(
            MakeLongPattern(TaikoNoteType::BigTickRoll, {"TickDivision=16"}));
        ModeLoadResult bigRoll =
            taiko.CreateSession(MakeLongPattern(TaikoNoteType::BigRoll));
        Require(bigRoll.Succeeded() && bigRoll.session->FindNotePresentation(1)->visualKind == NoteVisualKind::BigRoll &&
                bigTickRoll.Succeeded(), "BigRoll variants must use the large long-note presentation.");
        Require(bigTickRoll.session->FindNotePresentation(1)->visualKind == NoteVisualKind::BigRoll,
                "BigRoll variants must use the large long-note presentation.");
    }

    void TestBalloonDengDengAndBuzzRules()
    {
        TaikoMode taiko;
        constexpr std::string_view BareBalloonPattern = R"(
[Metadata]
Base BPM: 120
[Difficulty]
Mode: Taiko
[Time Signature]
[Pattern]
0/1,15,1,,    8
1/4,15,2
)";
        const auto parsedBareBalloon =
            ChartParser{}.ParsePattern(BareBalloonPattern, "bare-balloon.ymp");
        ModeLoadResult parsedBalloon = taiko.CreateSession(parsedBareBalloon.document);
        Require(parsedBareBalloon.Succeeded() && parsedBalloon.Succeeded() &&
                    parsedBalloon.session->Gear().Lanes().front().Notes().front().Progress() ==
                        NoteProgress{0, 8},
                "The YMP parser and Taiko mode must preserve a bare Balloon "
                "ExtraData count.");

        ModeLoadResult balloon =
            taiko.CreateSession(MakeLongPattern(TaikoNoteType::Balloon, {"3"}));
        Require(balloon.Succeeded() &&
                    balloon.session->Gear().Lanes().front().Notes().front().Progress() ==
                        NoteProgress{0, 3},
                "Balloon must accept a bare ExtraData hit count.");
        const ScrollGearSnapshot initialBalloonSnapshot =
            balloon.session->Gear().BuildSnapshot(RhythmTime::zero(),
                                                  RhythmDuration{2'000'000});
        Require(initialBalloonSnapshot.notes.size() == 1 &&
                    initialBalloonSnapshot.notes.front().progress == NoteProgress{0, 3},
                "The scroll snapshot must expose Balloon progress to presentation.");
        const NoteProcessResult wrongBalloon = balloon.session->ProcessInput(
            'D', InputEdge::Pressed, RhythmTime{10'000});
        static_cast<void>(balloon.session->ProcessInput('C', InputEdge::Pressed,
                                                        RhythmTime{20'000}));
        static_cast<void>(balloon.session->ProcessInput('M', InputEdge::Pressed,
                                                        RhythmTime{30'000}));
        const ScrollGearSnapshot activeBalloonSnapshot =
            balloon.session->Gear().BuildSnapshot(RhythmTime{30'000},
                                                  RhythmDuration{2'000'000});
        Require(activeBalloonSnapshot.notes.size() == 1 &&
                    activeBalloonSnapshot.notes.front().progress == NoteProgress{2, 3},
                "The scroll snapshot must update Balloon progress after hits.");
        const NoteProcessResult popped = balloon.session->ProcessInput(
            'C', InputEdge::Pressed, RhythmTime{40'000});
        Require(!HasEvent(wrongBalloon, NoteEventType::HitAccepted) &&
                    HasEvent(popped, NoteEventType::Completed) &&
                    std::ranges::any_of(popped.audioCues,
                                        [](const AudioCueRequest &cue) {
                                            return cue.sound == "Taiko.Balloon.Pop";
                                        }),
                "Balloon must count only Don and play its pop cue on completion.");

        PatternDocument defaultBalloonPattern =
            MakeLongPattern(TaikoNoteType::Balloon);
        defaultBalloonPattern.notes.back().position.fraction = Rational{1, 4};
        ModeLoadResult defaultBalloon = taiko.CreateSession(defaultBalloonPattern);
        Require(defaultBalloon.Succeeded() &&
                    defaultBalloon.session->Gear().Lanes().front().Notes().front().Progress() ==
                        NoteProgress{0, 3},
                "An unspecified quarter-note Balloon must default to "
                "ceil(1/4 * 12) = 3 hits.");
        static_cast<void>(defaultBalloon.session->ProcessInput('C', InputEdge::Pressed,
                                                               RhythmTime{10'000}));
        static_cast<void>(defaultBalloon.session->ProcessInput('M', InputEdge::Pressed,
                                                               RhythmTime{20'000}));
        const NoteProcessResult defaultPopped = defaultBalloon.session->ProcessInput(
            'C', InputEdge::Pressed, RhythmTime{30'000});
        Require(HasEvent(defaultPopped, NoteEventType::Completed),
                "The computed Balloon hit count must drive completion.");

        ModeLoadResult dengDeng =
            taiko.CreateSession(MakeLongPattern(TaikoNoteType::DengDeng, {"HitCount=4"}));
        Require(dengDeng.Succeeded(), "DengDeng must create a playable session.");
        static_cast<void>(dengDeng.session->ProcessInput('C', InputEdge::Pressed,
                                                         RhythmTime{10'000}));
        const NoteProcessResult repeatedDon = dengDeng.session->ProcessInput(
            'M', InputEdge::Pressed, RhythmTime{20'000});
        static_cast<void>(dengDeng.session->ProcessInput('D', InputEdge::Pressed,
                                                         RhythmTime{30'000}));
        static_cast<void>(dengDeng.session->ProcessInput('C', InputEdge::Pressed,
                                                         RhythmTime{40'000}));
        const NoteProcessResult alternated = dengDeng.session->ProcessInput(
            'K', InputEdge::Pressed, RhythmTime{50'000});
        Require(!HasEvent(repeatedDon, NoteEventType::HitAccepted) &&
                    HasEvent(alternated, NoteEventType::Completed),
                "DengDeng must require a Don/Kat alternating sequence.");

        ModeLoadResult donBuzz = taiko.CreateSession(
            MakeLongPattern(TaikoNoteType::Buzz, {"Action=Don", "TickDivision=16"}));
        Require(donBuzz.Succeeded(), "Don Buzz must create a playable session.");
        static_cast<void>(donBuzz.session->ProcessInput('C', InputEdge::Pressed,
                                                        RhythmTime::zero()));
        const std::array<PhysicalKey, 1> heldDon{'C'};
        const NoteProcessResult donTick =
            donBuzz.session->Update(RhythmTime{125'000}, heldDon);
        const NoteProcessResult releasedTick =
            donBuzz.session->Update(RhythmTime{250'000});
        Require(HasEvent(donTick, NoteEventType::TickAccepted) && donTick.audioCues.size() == 1 &&
                donTick.audioCues.front().sound == "Taiko.Don.Hit",
                "Buzz must sound only authored ticks while its action is held.");
        Require(HasEvent(releasedTick, NoteEventType::TickMissed),
                "Buzz must sound only authored ticks while its action is held.");

        ModeLoadResult katBuzz = taiko.CreateSession(
            MakeLongPattern(TaikoNoteType::Buzz, {"Action=Kat", "TickDivision=16"}));
        Require(katBuzz.Succeeded() && katBuzz.session->FindNotePresentation(1)->visualKind ==
                                           NoteVisualKind::KatBuzz,
                "Buzz must preserve the selected Don/Kat presentation.");

        ModeLoadResult invalidBuzz =
            taiko.CreateSession(MakeLongPattern(TaikoNoteType::Buzz, {"Action=Center"}));
        Require(!invalidBuzz.Succeeded(), "Buzz must reject an action other than Don or Kat.");
    }

    void TestMusicalSubdivisionTicksFollowTempo()
    {
        PatternDocument pattern;
        pattern.baseBpm = 120.0;
        pattern.timing.push_back(TimingDirective{.position = {0, Rational{1, 4}},
                                                        .type = TimingDirectiveType::Bpm,
                                                        .value = 240.0});
        const auto timeline = MakeTimeline(pattern);
        const std::vector<RhythmTime> ticks =
            timeline.CompileSubdivisions({0, Rational{0, 1}}, {0, Rational{1, 2}}, 4);
        Require(ticks == std::vector<RhythmTime>{RhythmTime{0}, RhythmTime{500'000},
                                                         RhythmTime{750'000}},
                "Musical subdivision ticks must follow BPM changes and include an aligned tail.");
        Require(timeline.CompileSubdivisions({0, {}}, {0, {3, 8}}, 4) ==
                    std::vector<RhythmTime>{RhythmTime{}, RhythmTime{500'000}},
                "An unaligned tail must not add a partial-interval tick.");
        const MusicalPosition roundedTail{0, {49'999'999'999, 100'000'000'000}};
        Require(timeline.Compile(roundedTail) == ticks.back() &&
                    timeline.CompileSubdivisions({0, {}}, roundedTail, 4).size() == 2,
                "Microsecond rounding must not turn an unaligned tail into a scheduled tick.");
        const MusicalPosition head{0, {1, 10}}, tail{0, {7, 20}};
        const auto shiftedTicks = timeline.CompileSubdivisions(head, tail, 16);
        Require(shiftedTicks.size() == 5 && shiftedTicks.front() == timeline.Compile(head) &&
                    shiftedTicks.back() == timeline.Compile(tail),
                "Tail alignment must be relative to the head, independently of the global grid.");
        Require(timeline.CompileSubdivisions(tail, head, 16).empty() &&
                    timeline.CompileSubdivisions(head, tail, 0).empty() &&
                    timeline.CompileSubdivisions(head, head, 16) ==
                        std::vector<RhythmTime>{timeline.Compile(head)},
                "Closed subdivision ranges must handle reversed, disabled and singleton intervals.");
        Require(timeline.CountSubdivisions({0, Rational{0, 1}}, {0, Rational{1, 8}},
                                           12) == 2,
                "Subdivision counts must use exact rational ceil(length * divisions).");
        Require(timeline.CountSubdivisions({0, {}}, {0, {1, 2}}, 4) == 2,
                "An aligned tail tick must not change automatic hit-count targets.");

        pattern.timing = {{{0, {}}, TimingDirectiveType::MeasureLength, 0, {3, 4}},
                          {{1, {}}, TimingDirectiveType::DelayMilliseconds, 100}};
        const auto measures = MakeTimeline(pattern);
        const auto crossBarTicks = measures.CompileSubdivisions({0, {1, 2}}, {1, {1, 4}}, 4);
        Require(crossBarTicks == std::vector<RhythmTime>{RhythmTime{1'000'000},
                                                                 RhythmTime{1'600'000},
                                                                 RhythmTime{2'100'000}},
                "A tail tick must survive a changed measure length and positive delay across a bar.");
        pattern.timing = {{{0, {1, 2}}, TimingDirectiveType::DelayMilliseconds, -750}};
        const auto cut = MakeTimeline(pattern);
        Require(!cut.IsPositionActive({0, {1, 4}}) &&
                    cut.CompileSubdivisions({0, {}}, {0, {1, 4}}, 16) ==
                        std::vector<RhythmTime>{RhythmTime{}, RhythmTime{125'000}},
                "A masked aligned tail must not be restored as a scheduled tick.");
        const auto boundaryTicks = cut.CompileSubdivisions({0, {}}, {0, {1, 2}}, 16);
        Require(boundaryTicks.size() == 3 && boundaryTicks.back() == cut.Compile({0, {1, 2}}),
                "The active negative-delay boundary must still include its aligned tail tick.");
    }

    void TestTaikoClosedTailTicks()
    {
        for (const auto type :
             {TaikoNoteType::TickRoll, TaikoNoteType::BigTickRoll, TaikoNoteType::Buzz})
            for (const bool missTail : {false, true})
            {
                auto loaded = TaikoMode{}.CreateSession(MakeLongPattern(type, {"TickDivision=16", "Action=Don"}));
                Require(loaded.Succeeded(), "Closed-tail fixture must load.");
                auto &session = *loaded.session;
                const auto &note = session.Gear().Lanes().front().Notes().front();
                const auto &view = *session.FindNotePresentation(note.Id());
                const bool buzz = type == TaikoNoteType::Buzz;
                Require(view.tickTimes.size() == (buzz ? 8 : 9) && view.tickTimes.back() == *view.endTime,
                        "TickRoll/BigTickRoll/Buzz must expose the aligned tail, with Buzz head excluded.");
                NoteProcessResult log;
                // A tick roll's missed tail tick keeps its window past the tail; a Buzz ends at its tail.
                const auto settle = !buzz && missTail ? *view.endTime + note.Profile().HalfWindow(JudgementGrade::Good)
                                                      : *view.endTime;
                if (buzz)
                {
                    log.Append(session.ProcessInput('C', InputEdge::Pressed, note.Timing()));
                    if (missTail)
                        log.Append(session.ProcessInput('C', InputEdge::Released, *view.endTime));
                    const std::array<PhysicalKey, 1> held{'C'};
                    log.Append(session.Update(*view.endTime, missTail ? std::span<const PhysicalKey>{} : held));
                }
                else
                {
                    for (std::size_t i = 0; i < view.tickTimes.size() - (missTail ? 1 : 0); ++i)
                    {
                        log.Append(session.Update(view.tickTimes[i] - RhythmDuration{1}));
                        log.Append(session.ProcessInput('C', InputEdge::Pressed, view.tickTimes[i]));
                    }
                    log.Append(session.Update(settle));
                }
                const auto tailEvent = std::ranges::find_if(
                    log.events,
                    [&](const auto &event)
                    {
                        return event.tickIndex == view.tickTimes.size() - 1 && event.eventTime == *view.endTime &&
                               event.type ==
                                   (missTail ? NoteEventType::TickMissed : NoteEventType::TickAccepted);
                    });
                Require(tailEvent != log.events.end() && note.ProcessedTickCount() == view.tickTimes.size() &&
                        note.Accuracy().acceptedTicks == view.tickTimes.size() - (missTail ? 1 : 0),
                        "Tail ticks must be accepted/missed and included in finalized accuracy exactly once.");
                Require(log.finalizedAccuracies.size() == 1,
                        "Tail ticks must be accepted/missed and included in finalized accuracy exactly once.");
                Require(session.Update(settle + RhythmDuration{1}).events.empty(),
                        "An already finalized tail must not emit another tick or completion.");
            }
    }

    // GAME-06: a long note whose ticks cannot be computed exactly (each end alone is fine: 1/2^62 and 1/3, but not
    // their difference) is removed with its end and warned at its head; it holds no time, so a long note starting
    // inside it is kept.
    void TestUncomputableLongNotesAreRemoved()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120.0;
        const auto line = [&pattern](const std::size_t number, const MusicalPosition position, const TaikoNoteType type,
                                     const TaikoPatternAction action) {
            pattern.notes.push_back({.position = position, .keyType = static_cast<int>(type),
                                     .actionType = static_cast<int>(action), .source = {"ticks.ymp", number, 1},
                                     .sourceOrder = number});
        };
        const Rational tiny{1, 4611686018427387904};
        const auto start = TaikoPatternAction::LongNoteStart, end = TaikoPatternAction::LongNoteEnd;
        line(10, {0, tiny}, TaikoNoteType::TickRoll, start);
        line(11, {0, {1, 3}}, TaikoNoteType::TickRoll, end);
        line(20, {0, tiny}, TaikoNoteType::Roll, start);
        line(21, {0, {1, 3}}, TaikoNoteType::Roll, end);
        line(30, {0, {1, 4}}, TaikoNoteType::Roll, start);
        line(31, {0, {1, 2}}, TaikoNoteType::Roll, end);
        line(40, {1, {1, 4}}, TaikoNoteType::Don, TaikoPatternAction::Down);

        TaikoMode taiko;
        const auto loaded = taiko.CreateSession(pattern);
        Require(loaded.Succeeded(), "A chart with uncomputable long notes still loads.");
        const auto &notes = loaded.session->Gear().Lanes().front().Notes();
        Require(notes.size() == 2 && notes.front().Timing() == RhythmTime{500'000},
                "Only the roll inside the removed spans and the Don play.");
        const auto warned = [&loaded](const std::size_t head, const std::string &end) {
            return std::ranges::any_of(loaded.diagnostics, [&](const Diagnostic &diagnostic) {
                const bool atHead = diagnostic.severity == DiagnosticSeverity::Warning && diagnostic.location.line == head;
                const bool why = diagnostic.message.find("cannot be computed exactly") != std::string::npos;
                return atHead && why && diagnostic.message.find("line " + end) != std::string::npos;
            });
        };
        Require(loaded.diagnostics.size() == 2 && warned(10, "11") && warned(20, "21"),
                "Each removed long note is warned at its head, naming its end line.");
        const auto timeline = MakeTimeline(pattern);
        Require(PlayableInSourceOrder(timeline.CompileNotes(pattern), timeline).size() == 3,
                "The editor's playable notes drop the same long notes.");
    }

    void TestLongNoteKeepsFirstHead()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120.0;
        const auto type = static_cast<int>(TaikoNoteType::TickRoll);
        const auto start = static_cast<int>(TaikoPatternAction::LongNoteStart);
        const auto end = static_cast<int>(TaikoPatternAction::LongNoteEnd);
        pattern.notes.push_back(PatternNote{
            .position = {0, Rational{0, 1}}, .keyType = type, .actionType = start});
        pattern.notes.push_back(PatternNote{
            .position = {0, Rational{1, 4}}, .keyType = type, .actionType = start});
        pattern.notes.push_back(PatternNote{
            .position = {0, Rational{2, 4}}, .keyType = type, .actionType = end});

        TaikoMode taiko;
        ModeLoadResult loaded = taiko.CreateSession(pattern);
        Require(loaded.Succeeded(), "Taiko mode must create the long-note session.");
        const auto &notes = loaded.session->Gear().Lanes().front().Notes();
        Require(notes.size() == 1 && notes.front().Timing() == RhythmTime::zero(),
                "A duplicate LNStart must not replace the first active head.");
        Require(loaded.diagnostics.size() == 1 && loaded.diagnostics.front().severity == DiagnosticSeverity::Warning,
                "Every ignored duplicate head must produce a nonfatal diagnostic.");
        pattern.notes.push_back({{0, {3, 4}}, type, end, {}, {}, {{}, 40, 1}});
        pattern.notes.push_back({{0, {1, 8}}, 1, 0, {}, {}, {{}, 50, 1}});
        pattern.notes.push_back({{0, {3, 8}}, 11, end, {}, {}, {{}, 60, 1}});
        pattern.notes.push_back({{1, {}}, type, start, {}, {}, {{}, 70, 1}});
        // The end at 3/4 (line 40) closes the second head (GAME-06), so that long note is removed as a whole and its
        // warning names line 40; it is no longer an orphan end.
        const auto malformed = taiko.CreateSession(pattern);
        Require(malformed.Succeeded() && malformed.diagnostics.size() == 4 &&
                    malformed.session->Gear().Lanes().front().Notes().size() == 1,
                "Overlapped longs, orphan/mismatched ends, swallowed taps and unclosed heads must each be diagnosed "
                "without changing play policy.");
        for (const auto line : {50u, 60u, 70u})
            Require(std::ranges::any_of(malformed.diagnostics, [line](const auto &d) { return d.location.line == line; }),
                    "Discard warnings must retain the authored source location.");
        Require(std::ranges::any_of(malformed.diagnostics,
                                    [](const auto &d) { return d.message.find("line 40") != std::string::npos; }),
                "A removed long note's warning must name the line of its end.");
    }

    namespace
    {
        constexpr std::int64_t MicrosecondsPerSecond = 1'000'000;
        // The fixture's chart lines that tests name: the removed long note B of the A-B-C chain.
        constexpr std::size_t RemovedHeadLine = 3;
        constexpr std::size_t RemovedTailLine = 7;
        constexpr std::size_t InsideKeptLine = 2;
        // The kept long note C, which only B overlaps.
        constexpr std::size_t KeptChainHead = 6;
        constexpr std::size_t KeptChainTail = 8;

        // A note on line `line` of overlap.ymp; the line is also its source ID, so authored order follows the file.
        PatternNote OverlapLine(const std::size_t line, const MusicalPosition position, const TaikoNoteType type,
                                const TaikoPatternAction action = TaikoPatternAction::Down)
        {
            return {.position = position,
                    .keyType = static_cast<int>(type),
                    .actionType = static_cast<int>(action),
                    .source = {"overlap.ymp", line, 1},
                    .sourceOrder = line};
        }

        // 60 BPM: a 4/4 measure lasts four seconds, so {m, n/4} is at 4m + n seconds.
        PatternDocument OverlapPattern(std::vector<PatternNote> notes)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 60;
            pattern.notes = std::move(notes);
            return pattern;
        }

        using Span = std::pair<RhythmTime, RhythmTime>;

        // The long notes a play session built: head time and tail time.
        std::vector<Span> PlayedLongNotes(const ModeLoadResult &loaded)
        {
            std::vector<Span> spans;
            for (const auto &note : loaded.session->Gear().Lanes().front().Notes())
                if (const auto *presentation = loaded.session->FindNotePresentation(note.Id());
                    presentation && presentation->endTime)
                    spans.emplace_back(note.Timing(), *presentation->endTime);
            return spans;
        }

        // The long notes the editor's Compose views draw: the notes play keeps, each head with the next tail of its type.
        std::vector<Span> DrawnLongNotes(const ChartEditor &editor)
        {
            std::vector<Span> spans;
            std::optional<CompiledPatternNote> head;
            for (const auto &note : PlayableInSourceOrder(editor.Notes(), editor.Timeline()))
            {
                if (note.note.actionType == 1 && !head)
                    head = note;
                else if (note.note.actionType == 2 && head && head->note.keyType == note.note.keyType)
                {
                    spans.emplace_back(head->timing, note.timing);
                    head.reset();
                }
            }
            return spans;
        }

        std::vector<RhythmTime> PreviewTimes(const PatternDocument &pattern, const ChartEditor &editor)
        {
            std::vector<RhythmTime> times;
            for (const auto &cue : BuildTaikoAudioPreview(pattern, {}, editor.Timeline(), editor.Notes()).cues)
                times.push_back(cue.time);
            return times;
        }
    } // namespace

    // GAME-06 (user decision 12-02): long notes in one lane never overlap. The earliest is kept; a later one that
    // starts at or before its end (end = start included) is removed with its tail and a Warning on its head line.
    // Confirmed by the user ("맞습니다"): every Taiko note with a length is a long note and ordinary notes are left
    // alone; a long note that overlaps only a removed one stays (A 0-4 s, B 3-6 s, C 5-8 s: only B goes).
    void TestLongNoteOverlapRule()
    {
        using enum LongNoteEndpoint;
        const auto at = [](const double seconds)
        { return RhythmTime{static_cast<std::int64_t>(seconds * MicrosecondsPerSecond)}; };
        constexpr int Don = static_cast<int>(TaikoNoteType::Don);
        constexpr int Roll = static_cast<int>(TaikoNoteType::Roll);
        constexpr int TickRoll = static_cast<int>(TaikoNoteType::TickRoll);
        constexpr int BigRoll = static_cast<int>(TaikoNoteType::BigRoll);
        constexpr int BigTickRoll = static_cast<int>(TaikoNoteType::BigTickRoll);
        constexpr int Balloon = static_cast<int>(TaikoNoteType::Balloon);
        // The rule itself: A 0-4 s, B 3-6 s, C 5-8 s, all of one key type, with an ordinary note between.
        const std::vector<LongNoteMark> chain{{Head, Roll, at(0)},    {Head, Roll, at(3)}, {Tail, Roll, at(4)},
                                              {None, Don, at(4.5)},   {Head, Roll, at(5)}, {Tail, Roll, at(6)},
                                              {Tail, Roll, at(8)}};
        const auto roles = ResolveLongNotes(chain);
        const auto fate = [&roles](const std::size_t i) { return roles[i].fate; };
        Require(fate(0) == LongNoteFate::Played && roles[0].partner == 2u && fate(2) == LongNoteFate::Played,
                "The earliest long note must be kept with its own tail.");
        Require(fate(1) == LongNoteFate::Overlapped && roles[1].partner == 5u && fate(5) == LongNoteFate::Overlapped,
                "A long note starting inside the kept one must be removed together with its own tail.");
        Require(fate(4) == LongNoteFate::Played && roles[4].partner == 6u && fate(6) == LongNoteFate::Played,
                "A long note overlapping only a removed one must stay, closed by its own tail.");
        Require(fate(3) == LongNoteFate::Ordinary && !roles[3].partner, "The rule must leave ordinary notes alone.");
        // End = start is an overlap, whatever the key types and whichever endpoint comes first in the file.
        for (const bool tailFirst : {true, false})
        {
            std::vector<LongNoteMark> touching{
                {Head, Roll, at(0)}, {Tail, Roll, at(4)}, {Head, Balloon, at(4)}, {Tail, Balloon, at(6)}};
            if (!tailFirst)
                std::swap(touching[1], touching[2]);
            const auto touchingRoles = ResolveLongNotes(touching);
            const std::size_t second = tailFirst ? 2 : 1;
            Require(touchingRoles[0].fate == LongNoteFate::Played &&
                        touchingRoles[second].fate == LongNoteFate::Overlapped,
                    "A long note starting exactly where the earlier one ends must be removed.");
        }
        // A tail before its head in time (a negative delay) plays nothing and holds no time; a head no tail closes
        // holds the lane to the end; a tail without a head is unmatched.
        const auto other = ResolveLongNotes(std::vector<LongNoteMark>{
            {Head, Roll, at(2)}, {Tail, Roll, at(1)}, {Head, TickRoll, at(1.5)}, {Tail, TickRoll, at(3)},
            {Tail, BigRoll, at(3.5)}, {Head, BigTickRoll, at(4)}, {Head, Roll, at(5)}, {Tail, Roll, at(6)}});
        Require(other[0].fate == LongNoteFate::Reversed && other[1].fate == LongNoteFate::Reversed &&
                    other[2].fate == LongNoteFate::Played,
                "A reversed long note must neither play nor remove the long note it encloses.");
        Require(other[4].fate == LongNoteFate::Unmatched && other[5].fate == LongNoteFate::Unmatched &&
                    other[6].fate == LongNoteFate::Overlapped,
                "A head without a tail must hold the lane, as play always treated it.");

        // Play, the audio preview and the editor's views on the A-B-C chain, all Roll, from a file.
        const auto pattern = OverlapPattern({
            OverlapLine(1, {0, {}}, TaikoNoteType::Roll, TaikoPatternAction::LongNoteStart),     // A head, 0 s
            OverlapLine(InsideKeptLine, {0, {1, 2}}, TaikoNoteType::Don),                          // inside A, 2 s
            OverlapLine(RemovedHeadLine, {0, {3, 4}}, TaikoNoteType::Roll, TaikoPatternAction::LongNoteStart), // B, 3 s
            OverlapLine(4, {1, {}}, TaikoNoteType::Roll, TaikoPatternAction::LongNoteEnd),       // A tail, 4 s
            OverlapLine(5, {1, {1, 8}}, TaikoNoteType::Don),                                       // inside B only
            OverlapLine(KeptChainHead, {1, {1, 4}}, TaikoNoteType::Roll, TaikoPatternAction::LongNoteStart), // C, 5 s
            OverlapLine(RemovedTailLine, {1, {1, 2}}, TaikoNoteType::Roll, TaikoPatternAction::LongNoteEnd), // 6 s
            OverlapLine(KeptChainTail, {2, {}}, TaikoNoteType::Roll, TaikoPatternAction::LongNoteEnd), // C, 8 s
            OverlapLine(9, {2, {1, 4}}, TaikoNoteType::Don),                                       // after C, 9 s
        });
        const auto loaded = TaikoMode{}.CreateSession(pattern);
        Require(loaded.Succeeded(), "A chart with overlapping long notes must still load.");
        std::vector<RhythmTime> timings;
        for (const auto &note : loaded.session->Gear().Lanes().front().Notes())
            timings.push_back(note.Timing());
        Require(timings == std::vector{at(0), at(4.5), at(5), at(9)},
                "Play must keep A, C and the notes outside A and C, even the one inside the removed B.");
        const std::vector<Span> expected{{at(0), at(4)}, {at(5), at(8)}};
        Require(PlayedLongNotes(loaded) == expected, "C must end at its own tail (8 s), not at B's (6 s).");
        Require(loaded.diagnostics.size() == 2, "Only the note inside A and the removed B must be reported.");
        const auto &removed = loaded.diagnostics.back();
        const auto tailLineText = "line " + std::to_string(RemovedTailLine);
        Require(removed.severity == DiagnosticSeverity::Warning && removed.location.line == RemovedHeadLine &&
                    removed.message.find(tailLineText) != std::string::npos,
                "The removed long note's Warning must point at its head line and name its tail line.");
        Require(loaded.diagnostics.front().location.line == InsideKeptLine, "The ordinary note inside A stays ignored.");

        const auto editor = MakeEditor(pattern);
        Require(DrawnLongNotes(editor) == expected, "The editor's views must draw the long notes play keeps.");
        Require(PreviewTimes(pattern, editor) == std::vector{at(0), at(4.5), at(5), at(9)},
                "The audio preview must sound the notes play keeps.");
        Require(editor.FindNote(RemovedTailLine) &&
                    editor.FindNote(RemovedTailLine)->head.note.sourceOrder == RemovedHeadLine &&
                    editor.FindNote(KeptChainHead)->tail->note.sourceOrder == KeptChainTail,
                "The editor must pair each head with the tail play pairs it with.");
        const auto saved = ChartParser{}.ParsePattern(ChartEditor::WritePattern(editor.Pattern()));
        Require(saved.Succeeded() && saved.document.notes.size() == pattern.notes.size(),
                "Saving must keep the removed long note's lines; only play and the views leave it out.");

        // End = start in a file, with either line first: play keeps A, removes B, and warns on B's head line.
        for (const bool tailFirst : {true, false})
        {
            const std::size_t tailLine = tailFirst ? 2 : 3, headLine = tailFirst ? 3 : 2;
            const auto touching = OverlapPattern({
                OverlapLine(1, {0, {}}, TaikoNoteType::Roll, TaikoPatternAction::LongNoteStart),
                OverlapLine(tailLine, {1, {}}, TaikoNoteType::Roll, TaikoPatternAction::LongNoteEnd),
                OverlapLine(headLine, {1, {}}, TaikoNoteType::Balloon, TaikoPatternAction::LongNoteStart),
                OverlapLine(4, {1, {1, 2}}, TaikoNoteType::Balloon, TaikoPatternAction::LongNoteEnd),
            });
            const auto touchingLoad = TaikoMode{}.CreateSession(touching);
            Require(touchingLoad.Succeeded() && PlayedLongNotes(touchingLoad) == std::vector<Span>{{at(0), at(4)}},
                    "A long note starting on the end of the earlier one must be removed, even of another type.");
            Require(touchingLoad.diagnostics.size() == 1 && touchingLoad.diagnostics.front().location.line == headLine,
                    "The touching long note's Warning must point at its head line.");
            const auto touchingEditor = MakeEditor(touching);
            Require(DrawnLongNotes(touchingEditor) == std::vector<Span>{{at(0), at(4)}} &&
                        PreviewTimes(touching, touchingEditor) == std::vector{at(0)},
                    "The editor and the preview must leave out the touching long note too.");
        }
    }

    void TestTaikoUsesOneLaneForEveryNoteType()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120.0;
        const auto down = static_cast<int>(TaikoPatternAction::Down);
        const auto start = static_cast<int>(TaikoPatternAction::LongNoteStart);
        const auto end = static_cast<int>(TaikoPatternAction::LongNoteEnd);
        const auto add = [&pattern](const std::int64_t numerator, const TaikoNoteType type,
                                    const int action) {
            pattern.notes.push_back(
                PatternNote{.position = {0, Rational{numerator, 8}},
                                   .keyType = static_cast<int>(type),
                                   .actionType = action,
                                   .sourceOrder = pattern.notes.size()});
        };
        add(0, TaikoNoteType::Don, down);
        add(1, TaikoNoteType::Kat, down);
        add(2, TaikoNoteType::BigDon, down);
        add(3, TaikoNoteType::BigKat, down);
        add(4, TaikoNoteType::Roll, start);
        add(5, TaikoNoteType::Don, down); // Ignored inside the roll.
        add(6, TaikoNoteType::Roll, end);

        TaikoMode taiko;
        ModeLoadResult loaded = taiko.CreateSession(pattern);
        Require(loaded.Succeeded(), "Taiko mode must create a mixed session.");
        Require(loaded.session->Gear().LaneCount() == 1 &&
                    loaded.session->Gear().Lanes().front().Notes().size() == 5,
                "Don, Kat, large notes and rolls must share one ordered Lane.");
        Require(loaded.session->FindNotePresentation(1)->visualKind == NoteVisualKind::Don &&
                loaded.session->FindNotePresentation(4)->visualKind == NoteVisualKind::BigKat &&
                loaded.session->FindNotePresentation(5)->visualKind == NoteVisualKind::Roll,
                "Every logical note must expose its mode-owned visual identity.");
        Require(loaded.session->FindNotePresentation(5)->endTime.has_value(),
                "Every logical note must expose its mode-owned visual identity.");
    }

    void TestTaikoInputBindings()
    {
        {
            PlaySession session;
            EffectCommand volume;
            volume.kind = MakeEffectKind(EffectCommandType::BusVolume);
            SetEffectBus(volume.kind, "Music");
            volume.beginValue = volume.endValue = .25;
            auto ramp = volume;
            ramp.beginValue = .5;
            ramp.endValue = 1;
            ramp.curve = AutomationCurve::Linear;
            auto other = volume;
            SetEffectBus(other.kind, "HitSound");
            other.beginValue = other.endValue = .8;
            Require(!session.SetEffects({{volume, RhythmTime{0}, {}},
                                         {ramp, RhythmTime{100'000}, RhythmDuration{100'000}},
                                         {other, RhythmTime{100'000}, {}}}),
                    "Effects without a Whole scroll track always compile.");
            AutomationPlayback automation(session);
            const auto &values = automation.Evaluate(RhythmTime{150'000});
            Require(values.size() == 2 && std::abs(values[0].value - .75) < 1e-9 &&
                    std::abs(values[1].value - .8) < 1e-9,
                    "Automation must select the latest command per target, interpolate and reuse same-time results.");
            Require(automation.Evaluate(RhythmTime{150'000}).data() == values.data(),
                    "Automation must select the latest command per target, interpolate and reuse same-time results.");
            Require(automation.Evaluate(RhythmTime{50'000}).size() == 1 &&
                        automation.Evaluate(RhythmTime{50'000})[0].value == .25 &&
                        automation.Evaluate(RhythmTime{-1}).empty(),
                    "Automation lookup must remain correct after backward seeks and before the first command.");
        }
        Require(TaikoInputBindings.size() == 4,
                "Taiko must expose one input binding for every playfield key.");

        TaikoMode taiko;
        for (const std::string id : {"", "unsupported"})
        {
            PatternDocument invalid;
            invalid.mode = id;
            const auto rejected = taiko.CreateSession(invalid);
            Require(!rejected.Succeeded() && !rejected.session && !rejected.diagnostics.empty(),
                    "Taiko session construction must require an explicitly supported mode.");
        }
        for (std::size_t index = 0; index < TaikoInputBindings.size(); ++index)
        {
            const TaikoInputBinding &binding = TaikoInputBindings[index];
            const std::array physicalKeys{binding.primaryKey, binding.secondaryKeys[0],
                                          binding.secondaryKeys[1]};
            Require(binding.primaryKey != 0 && binding.IsPrimary(binding.primaryKey),
                    "Each configured layout must have a primary input key.");

            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120.0;
            pattern.notes.push_back(PatternNote{
                .position = {0, Rational{0, 1}},
                .keyType = static_cast<int>(binding.action == TaikoAction::Don
                                                ? TaikoNoteType::Don
                                                : TaikoNoteType::Kat),
                .actionType = static_cast<int>(TaikoPatternAction::Down)});
            ModeLoadResult loaded = taiko.CreateSession(pattern);
            Require(loaded.Succeeded(), "Taiko input bindings require a playable session.");
            for (const PhysicalKey physicalKey : physicalKeys)
            {
                if (physicalKey == 0)
                {
                    continue; // Unassigned secondary slot in a customized layout.
                }
                loaded.session->Reset();
                Require(
                    HasEvent(loaded.session->ProcessInput(physicalKey, InputEdge::Pressed,
                                                          RhythmTime::zero()),
                             NoteEventType::HitAccepted),
                    "Every Taiko primary and secondary key must trigger its mapped action.");
            }
        }
    }
} // namespace tests
