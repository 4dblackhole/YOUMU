#include "ReplaySupport.h"
#include "Taiko/TaikoModeOptions.h"
#include <format>

namespace tests
{
    namespace
    {
        constexpr RhythmTime Start = ScriptedAttempt::Start;
        constexpr RhythmDuration FrameStep = ScriptedAttempt::FrameStep;

        [[nodiscard]] std::unique_ptr<PlaySession> SessionOf(const PatternDocument &pattern)
        {
            auto loaded = TaikoMode{}.CreateSession(pattern);
            Require(loaded.Succeeded(), "The replay fixture must load.");
            return std::move(loaded.session);
        }

        // Four taps (Don, Kat, Don, Kat) one beat apart, a Don Buzz of one measure, then a Don.
        constexpr RhythmTime BuzzHead{2'000'000}, Finish{6'000'000};
        [[nodiscard]] PatternDocument MixedPattern()
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            pattern.judgementLevel = 50;
            for (std::int64_t i = 0; i < 4; ++i)
                pattern.notes.push_back({.position = {0, {i, 4}}, .keyType = static_cast<int>(i % 2 + 1)});
            pattern.notes.push_back({.position = {1, {0, 1}},
                                     .keyType = static_cast<int>(TaikoNoteType::Buzz),
                                     .actionType = static_cast<int>(TaikoPatternAction::LongNoteStart),
                                     .extraData = {"Action=Don", "TickDivision=8"}});
            pattern.notes.push_back({.position = {1, {3, 4}},
                                     .keyType = static_cast<int>(TaikoNoteType::Buzz),
                                     .actionType = static_cast<int>(TaikoPatternAction::LongNoteEnd)});
            pattern.notes.push_back({.position = {2, {1, 2}}, .keyType = 1});
            for (std::size_t i = 0; i < pattern.notes.size(); ++i)
                pattern.notes[i].sourceOrder = i;
            return pattern;
        }

        // The replay without its clock steps: only what the player's keys and the menu did.
        [[nodiscard]] AttemptReplay WithoutClock(const AttemptReplay &replay)
        {
            AttemptReplay inputs{{}, replay.keys, replay.localOffsetChange};
            for (const auto &step : replay.log.Steps())
                if (!std::holds_alternative<AttemptClock>(step))
                    inputs.log.Add(step);
            return inputs;
        }

        [[nodiscard]] std::size_t ControlCount(const IPlayResult &result, const PlayControlType type)
        {
            return static_cast<std::size_t>(
                std::ranges::count(result.Summary().controls, type, &PlayControlEvent::type));
        }

        // The replay of a finished attempt at the mixed pattern gives its result, and the inputs alone would not:
        // the case proves something only then.
        void CheckMixed(const IPlayResult &result, const std::string &name)
        {
            const auto pattern = MixedPattern();
            RequireReplayMatches(*SessionOf(pattern), result, name);
            RequirePlaybackMatches([&pattern] { return SessionOf(pattern); }, result, name);
            const auto &replay = *result.Summary().replay;
            Require(!CheckReplay(*SessionOf(pattern), replay, result), name + ": the check must accept the replay.");
            Require(CheckReplay(*SessionOf(pattern), WithoutClock(replay), result) == ReplayProblem::ResultDiffers,
                    name + ": the inputs alone must not give this result.");
        }

        [[nodiscard]] std::optional<ReplayProblem> ProblemOf(const std::span<const std::byte> bytes)
        {
            const auto decoded = DecodeReplay(bytes);
            const auto *problem = std::get_if<ReplayProblem>(&decoded);
            return problem ? std::optional{*problem} : std::nullopt;
        }

        constexpr RhythmTime FarthestTime = std::chrono::hours{24 * 365};

        // A step of every kind with the widest values the format takes, and nine keys so that the held ones need a
        // second byte.
        [[nodiscard]] AttemptReplay WidestReplay()
        {
            AttemptReplay replay;
            replay.keys = {{"First", {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H'}}, {"Second", {0, 255}}};
            replay.localOffsetChange = RhythmDuration{-1'000'000};
            PhysicalKeySet held;
            held.Insert('A');
            held.Insert(255);
            replay.log.Add(AttemptClock{-FarthestTime, held});
            replay.log.Add(AttemptInput{FarthestTime, 255, InputEdge::Released});
            replay.log.Add(AttemptInput{FarthestTime, 'A', InputEdge::Pressed});
            replay.log.Add(AttemptClock{RhythmTime{-1}, {}});
            replay.log.Add(AttemptRewind{RhythmTime{64}, RhythmTime{-1'000'000}});
            replay.log.Add(AttemptSkip{RhythmTime{-65}, RhythmTime{8'192}});
            replay.log.Add(AttemptPause{RhythmTime{8'193}, true});
            replay.log.Add(AttemptPause{RhythmTime{8'193}, false});
            replay.log.Add(AttemptResume{RhythmTime{8'193}, -FarthestTime});
            replay.log.Add(AttemptRetire{RhythmTime{}});
            return replay;
        }
    } // namespace

    // What decides a judgement without being an input edge must be in the log: keys held before the clock started,
    // keys that changed during a pause, a key let go without a release event, and equal times in order.
    void TestReplayHeldKeysWithoutInput()
    {
        const auto pattern = MixedPattern();
        {
            // C goes down during Loading: there is no press to judge, but it holds the Buzz ticks.
            ScriptedAttempt attempt(SessionOf(pattern));
            attempt.SetHeld({'C'});
            attempt.Run(Start, BuzzHead - RhythmDuration{20'000});
            attempt.Press('M', BuzzHead);
            attempt.Release('M', BuzzHead + RhythmDuration{30'000});
            attempt.Run(BuzzHead + FrameStep, Finish);
            CheckMixed(*attempt.End(PlayEndReason::Completed, Finish), "held during Loading");
        }
        {
            // The head's key is let go during one pause, and another Don key goes down during the next.
            ScriptedAttempt attempt(SessionOf(pattern));
            attempt.Run(Start, BuzzHead - RhythmDuration{20'000});
            attempt.Press('C', BuzzHead);
            const auto first = BuzzHead + RhythmDuration{400'000}, second = first + RhythmDuration{400'000};
            attempt.Run(BuzzHead + FrameStep, first);
            attempt.Pause(first);
            attempt.Session().RecordResume(first, first);
            attempt.SetHeld({});
            attempt.Run(first + FrameStep, second);
            attempt.Pause(second);
            attempt.Session().RecordResume(second, first);
            attempt.SetHeld({'V'});
            attempt.Run(first, Finish);
            CheckMixed(*attempt.End(PlayEndReason::Completed, Finish), "changed during Pause");
        }
        {
            // The window loses focus in the very frame of the press: the next frame sees no key, and no release came.
            ScriptedAttempt attempt(SessionOf(pattern));
            attempt.Run(Start, BuzzHead - RhythmDuration{20'000});
            attempt.Press('C', BuzzHead);
            attempt.SetHeld({});
            attempt.Run(BuzzHead + FrameStep, Finish);
            CheckMixed(*attempt.End(PlayEndReason::Completed, Finish), "lost without a release");
        }
        {
            // Four edges in one microsecond, in the order they came: the Kat press is judged first.
            ScriptedAttempt attempt(SessionOf(pattern));
            attempt.Run(Start, RhythmTime{-20'000});
            attempt.Press('D', {});
            attempt.Press('C', {});
            attempt.Release('D', {});
            attempt.Release('C', {});
            attempt.Run({}, Finish);
            const auto result = attempt.End(PlayEndReason::Completed, Finish);
            const auto inputs = result->Summary().replay->log.Inputs();
            Require(inputs.size() == 4 && inputs[0].key == 'D' && inputs[3].edge == InputEdge::Released,
                    "Equal times keep the order they came in.");
            CheckMixed(*result, "one microsecond");
        }
    }

    // A Rewind judges the steps before its target again from the same log, so a key let go without an event must not stay
    // down there either. It shows when the target lies between a tick and the frame that judged it: that frame is undone,
    // and the rewind judges the tick itself with the keys its history left.
    void TestRewindAfterLostKey()
    {
        const auto pattern = MixedPattern();
        ScriptedAttempt attempt(SessionOf(pattern));
        const auto ticks = [&attempt]
        {
            const auto &buzz = attempt.Session().Gear().Lanes().front().Notes()[4];
            return std::pair{buzz.Accuracy().acceptedTicks, buzz.ProcessedTickCount()};
        };
        attempt.Run(Start, BuzzHead - RhythmDuration{20'000});
        attempt.Press('C', BuzzHead);
        attempt.SetHeld({}); // The window lost focus in the frame of the press.
        constexpr RhythmTime FirstTick = BuzzHead + RhythmDuration{250'000};
        constexpr RhythmTime Target = FirstTick + RhythmDuration{5'000}, Judged = FirstTick + RhythmDuration{10'000};
        attempt.Run(BuzzHead + FrameStep, FirstTick - RhythmDuration{10'000});
        static_cast<void>(attempt.Session().Update(Judged));
        const auto before = ticks();
        Require(before == std::pair<std::size_t, std::size_t>{0, 1}, "A tick passed while no key was held is missed.");
        attempt.Pause(Judged);
        attempt.Session().Rewind(Judged, Target);
        Require(ticks() == before, "Rewind must not accept a tick with a key that was already let go.");
        attempt.SetHeld({'V'});
        attempt.Run(Target, Finish);
        const auto result = attempt.End(PlayEndReason::Completed, Finish);
        CheckMixed(*result, "rewind after a lost key");
    }

    // Frames that judge nothing and change no key add no step, however many there are and whatever is held, and neither
    // does the frame after a press or a release.
    void TestReplayIdleFrames()
    {
        const auto pattern = MixedPattern();
        const auto stepsAfter = [&pattern](const RhythmTime start)
        {
            ScriptedAttempt attempt(SessionOf(pattern));
            attempt.Run(start, RhythmTime{-1'000'000});
            attempt.SetHeld({'C', 'D'});
            attempt.Run(RhythmTime{-1'000'000}, RhythmTime{-500'000});
            attempt.Release('D', RhythmTime{-400'000});
            attempt.Run(RhythmTime{-400'000}, RhythmTime{-300'000});
            return attempt.End(PlayEndReason::Interrupted, RhythmTime{-300'000})->Summary().replay->log.Steps().size();
        };
        // One clock step for the keys first seen held, and the release.
        Require(stepsAfter(Start) == 2, "Only what changed is logged.");
        Require(stepsAfter(RhythmTime{-600'000'000}) == 2, "Ten idle minutes add nothing.");
    }

    // The clock goes back, jumps ahead and stops: a local offset change before the first note, SKIP, a resume with a
    // lead-in, two rewinds (the second to before the first) and a retire.
    void TestReplayTransport()
    {
        const auto pattern = MixedPattern();
        {
            ScriptedAttempt attempt(SessionOf(pattern));
            attempt.Run(Start, RhythmTime{-1'000'000});
            attempt.Session().RecordSkip(RhythmTime{-1'000'000}, RhythmTime{-500'000});
            attempt.SetHeld({'F'});
            attempt.Run(RhythmTime{-500'000}, RhythmTime{-100'000});
            attempt.Run(RhythmTime{-115'000}, RhythmTime{-10'000}); // +15 ms: the chart clock moves back as much.
            attempt.SetHeld({});
            attempt.Tap('C', RhythmTime{8'000});
            attempt.Run(RhythmTime{60'000}, Finish);
            constexpr RhythmDuration change{15'000};
            const auto result = attempt.End(PlayEndReason::Completed, Finish, change);
            RequireReplayMatches(*SessionOf(pattern), *result, "offset change and skip");
            RequirePlaybackMatches([&pattern] { return SessionOf(pattern); }, *result, "offset change and skip");
            const auto decoded = DecodeReplay(EncodeReplay(*result->Summary().replay));
            Require(std::get<AttemptReplay>(decoded).localOffsetChange == change,
                    "The replay keeps how far the local offset moved.");
            Require(ControlCount(*result, PlayControlType::Skip) == 1 && result->Summary().CanUseHp(),
                    "SKIP stays a marker that keeps HP.");
        }
        ScriptedAttempt attempt(SessionOf(pattern));
        attempt.Run(Start, RhythmTime{-20'000});
        attempt.Tap('C', RhythmTime{-9'000});
        attempt.Run(RhythmTime{50'000}, RhythmTime{480'000});
        attempt.Tap('C', RhythmTime{500'000}); // POOR: the second note is a Kat.
        attempt.Run(RhythmTime{550'000}, RhythmTime{1'200'000});
        attempt.Pause(RhythmTime{1'200'000});
        attempt.Session().RecordResume(RhythmTime{1'200'000}, RhythmTime{700'000});
        attempt.Tap('D', RhythmTime{900'000});
        attempt.Run(RhythmTime{950'000}, RhythmTime{1'900'000});
        attempt.Press('C', BuzzHead);
        attempt.Run(BuzzHead + FrameStep, RhythmTime{2'900'000});
        attempt.Pause(RhythmTime{2'900'000});
        attempt.Session().Rewind(RhythmTime{2'900'000}, BuzzHead); // The press that held C is undone with the Buzz.
        attempt.Run(BuzzHead, RhythmTime{2'300'000});
        attempt.Pause(RhythmTime{2'300'000});
        attempt.Session().Rewind(RhythmTime{2'300'000}, RhythmTime{500'000});
        attempt.SetHeld({});
        attempt.Tap('K', RhythmTime{511'000});
        attempt.Run(RhythmTime{560'000}, RhythmTime{2'005'000});
        attempt.Press('M', RhythmTime{2'010'000});
        attempt.Run(RhythmTime{2'020'000}, RhythmTime{3'100'000});
        attempt.Pause(RhythmTime{3'100'000});
        attempt.Session().RetireRemaining(RhythmTime{3'100'000});
        const auto result = attempt.End(PlayEndReason::Interrupted, RhythmTime{3'100'000});
        CheckMixed(*result, "pauses, rewinds and retire");
        Require(ControlCount(*result, PlayControlType::Rewind) == 2 &&
                    ControlCount(*result, PlayControlType::Pause) == 4,
                "Every control marker survives the rewinds.");
        Require(result->Summary().unprocessedNotes == 0 && !result->Summary().CanUseHp(),
                "A retired attempt ends every note and keeps HP off.");
        Require(!result->Summary().hpHistory->empty() && result->Summary().hpHistory->back().time < RhythmTime{1'200'000},
                "HP stays where the first pause froze it.");
    }

    // Playing a replay shows at every time what the attempt showed there: the steps up to a time, run one after another,
    // are the reference. Sounds come from the steps that play on time only.
    void TestReplayPlaybackStates()
    {
        const auto pattern = MixedPattern();
        ScriptedAttempt attempt(SessionOf(pattern));
        attempt.Run(Start, RhythmTime{-20'000});
        attempt.Tap('C', RhythmTime{-9'000});
        attempt.Run(RhythmTime{50'000}, RhythmTime{480'000});
        attempt.Tap('C', RhythmTime{500'000});
        attempt.Run(RhythmTime{560'000}, BuzzHead - RhythmDuration{20'000});
        attempt.Press('M', BuzzHead);
        attempt.Run(BuzzHead + FrameStep, Finish);
        const auto result = attempt.End(PlayEndReason::Completed, Finish);
        auto opened = OpenReplay(*SessionOf(pattern), *result->Summary().replay, *result);
        const auto &script = std::get<ReplayScript>(opened);
        const auto played = SessionOf(pattern), reference = SessionOf(pattern);
        ReplayPlayback playback(script.steps);
        const auto steps = result->Summary().replay->log.Steps();
        std::size_t done = 0, cues = 0, presses = 0;
        for (auto now = Start; now <= Finish; now += RhythmDuration{7'001})
        {
            while (const auto step = playback.Next(*played, now))
            {
                cues += step->result.audioCues.size();
                presses += step->pressedKey ? 1 : 0;
            }
            for (; done < steps.size() && StepTime(steps[done]) <= now; ++done)
                RunAttemptStep(*reference, steps[done]);
            Require(JudgedState(*played) == JudgedState(*reference),
                    std::format("The state at {} us must be the attempt's.", now.count()));
        }
        Require(presses == 3 && cues != 0, "Each press is told with its key, and its sounds play.");

        // Resume 1.5 s back over the judged note: its steps play at the latest time reached, silent and at once.
        ScriptedAttempt resumed(SessionOf(pattern));
        resumed.Run(Start, RhythmTime{-20'000});
        resumed.Tap('C', {});
        resumed.Run(RhythmTime{50'000}, RhythmTime{480'000});
        resumed.Tap('D', RhythmTime{500'000});
        resumed.Run(RhythmTime{560'000}, RhythmTime{900'000});
        resumed.Pause(RhythmTime{900'000});
        resumed.Session().RecordResume(RhythmTime{900'000}, RhythmTime{-600'000});
        resumed.Tap('C', RhythmTime{520'000}); // Earlier than the last judged step, the release at 540 ms.
        resumed.Run(RhythmTime{750'000}, Finish);
        const auto second = resumed.End(PlayEndReason::Completed, Finish);
        RequirePlaybackMatches([&pattern] { return SessionOf(pattern); }, *second, "resume over judged notes");
        auto reopened = OpenReplay(*SessionOf(pattern), *second->Summary().replay, *second);
        const auto &late = std::get<ReplayScript>(reopened).steps;
        Require(std::ranges::is_sorted(late, {}, &ReplayStep::playsAt), "Steps play in time order.");
        ReplayPlayback again(late);
        const auto session = SessionOf(pattern);
        std::size_t lateSteps = 0;
        for (const auto &step : late)
        {
            const auto shown = again.Next(*session, step.playsAt);
            if (StepTime(step.judged.step) == step.playsAt)
                continue;
            ++lateSteps;
            Require(shown->result.audioCues.empty(), "A step that plays late is silent.");
        }
        Require(lateSteps != 0, "The lead-in's press plays late.");
    }

    // HP of a replay is the attempt's own curve: nothing before the first point, each point from its time on, and off
    // from the first pause menu or Rewind.
    void TestRecordedHp()
    {
        PlayResultSummary summary;
        HpGaugeState gauge;
        gauge.clearPercent = 70.0;
        summary.hpGauges.push_back(gauge);
        summary.hpHistory = std::vector<HpHistoryPoint>{{RhythmTime{100}, 1.0}, {RhythmTime{300}, 3.0},
                                                        {RhythmTime{200}, 2.0}, {RhythmTime{400}, 4.0}};
        const auto control = [](const PlayControlType type, const std::int64_t at, const bool menu)
        {
            PlayControlEvent event;
            event.type = type;
            event.from = event.to = RhythmTime{at};
            event.pauseMenuShown = menu;
            return event;
        };
        summary.controls = {control(PlayControlType::Skip, 50, false), control(PlayControlType::Pause, 350, true)};
        const RecordedHp hp(summary);
        Require(hp.ClearPercent() == 70.0 && hp.PercentAt(RhythmTime{99}) == 0.0, "HP starts empty.");
        Require(hp.PercentAt(RhythmTime{100}) == 1.0 && hp.PercentAt(RhythmTime{299}) == 1.0,
                "A point holds until the next.");
        Require(hp.PercentAt(RhythmTime{300}) == 2.0, "A point the clock went back for counts with the one before it.");
        Require(hp.PercentAt(RhythmTime{1'000}) == 4.0, "The last point stays.");
        Require(!hp.OffAt(RhythmTime{349}) && hp.OffAt(RhythmTime{350}),
                "The first pause menu turns HP off; SKIP does not.");
        summary.controls = {control(PlayControlType::Rewind, 500, false)};
        Require(RecordedHp(summary).OffAt(RhythmTime{500}), "So does a Rewind.");
        summary.controls.clear();
        Require(!RecordedHp(summary).OffAt(FarthestTime), "Without one HP stays on.");
        Require(RecordedHp(PlayResultSummary{}).PercentAt({}) == 0.0, "A result without HP shows none.");
    }

    // A new attempt of the same session starts a new log, and a play whose clock a Debug seek moved keeps none.
    void TestReplayAttemptLifetime()
    {
        const auto pattern = MixedPattern();
        ScriptedAttempt attempt(SessionOf(pattern));
        attempt.Run(Start, RhythmTime{-20'000});
        attempt.Tap('D', RhythmTime{});
        attempt.Session().DropReplay();
        attempt.Session().Reset();
        attempt.Run(Start, RhythmTime{-20'000});
        attempt.Tap('C', RhythmTime{});
        attempt.Run(RhythmTime{50'000}, Finish);
        const auto second = attempt.End(PlayEndReason::Completed, Finish);
        RequireReplayMatches(*SessionOf(pattern), *second, "second attempt");
        Require(second->Summary().replay->log.Inputs().size() == 2, "Retry starts an empty log.");

        ScriptedAttempt seeked(SessionOf(pattern));
        seeked.Run(Start, {});
        seeked.Session().DropReplay();
        Require(!seeked.End(PlayEndReason::Completed, {})->Summary().replay,
                "An attempt that dropped its replay keeps none.");
    }

    void TestReplayFormat()
    {
        const auto replay = WidestReplay();
        const auto bytes = EncodeReplay(replay);
        const auto decoded = DecodeReplay(bytes);
        Require(std::holds_alternative<AttemptReplay>(decoded), "The widest values must read back.");
        const auto &again = std::get<AttemptReplay>(decoded);
        Require(EncodeReplay(again) == bytes && again.keys == replay.keys,
                "Every field must survive the round trip.");
        Require(again.localOffsetChange == replay.localOffsetChange, "A negative local offset change survives.");
        const auto &clock = std::get<AttemptClock>(again.log.Steps()[0]);
        Require(clock.time == -FarthestTime && clock.heldKeys == std::get<AttemptClock>(replay.log.Steps()[0]).heldKeys,
                "Held keys beyond the first byte survive.");
        const auto controls = again.log.Controls();
        constexpr std::array Types{PlayControlType::Rewind, PlayControlType::Skip,   PlayControlType::Pause,
                                   PlayControlType::Pause,  PlayControlType::Resume, PlayControlType::Retire};
        Require(std::ranges::equal(controls, Types, {}, &PlayControlEvent::type),
                "Every control step is its own marker, in order.");
        Require(controls[0].from == RhythmTime{64} && controls[0].to == RhythmTime{-1'000'000} &&
                    controls[4].to == -FarthestTime,
                "The markers keep where the clock was and went.");
        Require(controls[0].inputIndex == 2 && controls[2].pauseMenuShown && !controls[3].pauseMenuShown,
                "The markers keep the inputs before them and whether the menu showed.");
        Require(!ProblemOf(EncodeReplay({})), "An empty replay reads back.");
    }

    void TestReplayFormatDamage()
    {
        const auto replay = WidestReplay();
        const auto bytes = EncodeReplay(replay);
        for (std::size_t size = 0; size < bytes.size(); ++size)
            Require(ProblemOf(std::span(bytes).first(size)) == ReplayProblem::Damaged,
                    "A replay cut to " + std::to_string(size) + " bytes must be damaged.");
        auto longer = bytes;
        longer.push_back({});
        Require(ProblemOf(longer) == ReplayProblem::Damaged, "Bytes after the last step are damage.");

        // "YMRP", version u16, local offset change i64, columns u8, { id length u8, id, slots u8, keys u8 }..., steps u32.
        constexpr std::size_t VersionAt = 4, ColumnsAt = 14, FirstIdLengthAt = 15, FirstSlotsAt = 21, FirstKeyAt = 22;
        constexpr std::size_t SecondIdAt = 31, SecondKeyAt = 39, StepsAt = 40, FirstStepAt = 44;
        const auto with = [&bytes](const std::size_t at, const std::uint8_t value)
        {
            auto changed = bytes;
            changed[at] = std::byte{value};
            return ProblemOf(changed);
        };
        Require(with(0, 'X') == ReplayProblem::Damaged, "Other data is not a replay.");
        Require(with(VersionAt, 2) == ReplayProblem::UnknownVersion, "A newer format is named as such.");
        Require(with(VersionAt, 0) == ReplayProblem::Damaged, "There is no version 0.");
        for (const auto count : {ColumnsAt, FirstIdLengthAt, FirstSlotsAt})
            Require(with(count, 0xFF) == ReplayProblem::Damaged, "More columns, letters or slots than bytes are damage.");
        Require(with(FirstIdLengthAt, 0) == ReplayProblem::Damaged, "A column has a name.");
        Require(with(SecondIdAt, 'A') == ReplayProblem::Damaged, "Columns out of order are damage.");
        Require(with(FirstKeyAt, 'B') == ReplayProblem::Damaged, "A key in two slots of a column is damage.");
        Require(with(SecondKeyAt, 'A') == ReplayProblem::Damaged, "A key in two columns is damage.");
        Require(with(StepsAt + 3, 0xFF) == ReplayProblem::Damaged,
                "A huge step count is refused before anything is reserved for it.");
        Require(with(FirstStepAt, 8) == ReplayProblem::Damaged, "An unknown step is damage.");

        const auto single = [&replay](AttemptStep step)
        {
            AttemptReplay one{{}, replay.keys, {}};
            one.log.Add(std::move(step));
            return EncodeReplay(one);
        };
        Require(ProblemOf(single(AttemptInput{{}, 'Z', InputEdge::Pressed})) == ReplayProblem::Damaged,
                "A key of no column is damage.");
        Require(ProblemOf(single(AttemptRetire{FarthestTime + RhythmDuration{1}})) == ReplayProblem::Damaged,
                "A time beyond a year is damage.");
        Require(ProblemOf(single(AttemptRewind{{}, RhythmTime::min()})) == ReplayProblem::Damaged,
                "The rewind target the session refuses never reaches it.");
        for (const auto change : {FarthestTime + RhythmDuration{1}, -FarthestTime - RhythmDuration{1}, RhythmDuration::min(),
                                  RhythmDuration::max()})
            Require(ProblemOf(EncodeReplay({{}, {}, change})) == ReplayProblem::Damaged,
                    "A local offset change beyond a year is damage: the music position is computed from it.");
        Require(!ProblemOf(EncodeReplay({{}, {}, -FarthestTime})), "A change of exactly a year still reads.");
        auto flag = single(AttemptPause{{}, true});
        flag.back() = std::byte{2};
        Require(ProblemOf(flag) == ReplayProblem::Damaged, "A flag is 0 or 1.");
    }

    // A replay keeps which column of the mode each key played, left or right, and its slot: the settings may change after
    // the play, and the action is the same on both sides.
    void TestReplayKeyColumns()
    {
        const auto pattern = MixedPattern();
        const auto sessionWith = [&pattern](const InputKeyOverrides &keys, const int maxStrokes)
        {
            PlaySessionOptions options;
            options.inputKeys = keys;
            options.play.modeOptions.Set(TaikoMaxStrokesKey, maxStrokes);
            auto loaded = TaikoMode{options}.CreateSession(pattern);
            Require(loaded.Succeeded(), "The key column fixture must load.");
            return std::move(loaded.session);
        };
        const InputKeyOverrides left{{"LeftKat", {'Q', 'W', 'E', 'R'}}, {"LeftDon", {'A', 'S', 0, 'G'}},
                                     {"RightDon", {'B', 'N', 'M', 'L'}}, {"RightKat", {'U', 'I', 'O', 'P'}}};
        const InputKeyOverrides swapped{{"LeftKat", left.at("RightKat")}, {"LeftDon", left.at("RightDon")},
                                        {"RightDon", left.at("LeftDon")}, {"RightKat", left.at("LeftKat")}};
        const InputKeyOverrides emptyColumn{{"LeftKat", {0, 0, 0, 0}}, {"LeftDon", {'A', 0, 0, 0}},
                                            {"RightDon", {0, 0, 0, 0}}, {"RightKat", {0, 0, 'O', 0}}};
        const auto play = [](std::unique_ptr<PlaySession> session)
        {
            // Every key the session has, in turn, so each slot is in the log.
            ScriptedAttempt attempt(std::move(session));
            const auto keys = KeysOf(attempt.Session().InputLayout());
            attempt.Run(Start, RhythmTime{-1'900'000});
            RhythmTime at{-1'800'000};
            for (const auto &[id, slots] : keys)
                for (const auto key : slots)
                    if (key != 0)
                    {
                        attempt.Tap(key, at);
                        at += RhythmDuration{110'000};
                    }
            attempt.Run(at, Finish);
            return attempt.End(PlayEndReason::Completed, Finish);
        };
        const auto check = [&](const InputKeyOverrides &played, const InputKeyOverrides &now, const std::string &name)
        {
            for (int strokes = 1; strokes <= 4; ++strokes)
            {
                const auto result = play(sessionWith(played, strokes));
                const auto expected = KeysOf(sessionWith(played, strokes)->InputLayout());
                const auto where = name + ", max strokes " + std::to_string(strokes);
                Require(result->Summary().replay->keys == expected, where + ": the replay keeps the keys that played.");
                for (const auto &[id, slots] : expected)
                    Require(std::ranges::count_if(slots, [](const PhysicalKey key) { return key != 0; }) <= strokes,
                            where + ": no column keeps more keys than Max strokes.");
                // Played again by someone whose keys and Max strokes are others.
                const auto session = sessionWith(now, 5 - strokes);
                RequireReplayMatches(*session, *result, where);
                Require(KeysOf(session->InputLayout()) == expected &&
                            session->InputMapping() == InputMappingOf(session->InputLayout()),
                        where + ": the replay brings its own columns, whatever the settings are now.");
            }
        };
        check(left, {}, "own keys, then the defaults");
        check({}, left, "the defaults, then own keys");
        check(left, swapped, "left and right swapped after the play");
        check(swapped, left, "left and right swapped back");
        check(emptyColumn, left, "columns without a key");
        check(left, emptyColumn, "columns emptied after the play");
        Require(play(sessionWith(left, 4))->Summary().replay->keys != play(sessionWith(swapped, 4))->Summary().replay->keys,
                "The same keys on the other side are another layout, though every action is the same.");

        // Columns that are not the mode's.
        const auto result = play(sessionWith(left, 2));
        const auto problemOf = [&](const auto &change)
        {
            auto replay = *result->Summary().replay;
            change(replay.keys);
            return CheckReplay(*sessionWith({}, 2), replay, *result);
        };
        Require(problemOf([](auto &keys) { keys.erase("RightKat"); }) == ReplayProblem::Damaged, "A missing column.");
        Require(problemOf([](auto &keys) { keys.emplace("Pedal", std::vector<PhysicalKey>{'Z'}); }) ==
                    ReplayProblem::Damaged,
                "A column too many.");
        Require(problemOf([](auto &keys) { keys.clear(); }) == ReplayProblem::Damaged, "No column at all.");
        Require(problemOf([](auto &keys)
                          {
                              auto column = keys.extract("LeftKat");
                              column.key() = "LeftRim";
                              keys.insert(std::move(column));
                          }) == ReplayProblem::Damaged,
                "As many columns, one of another name.");
        Require(problemOf([](auto &keys) { keys.at("LeftKat").push_back('Z'); }) == ReplayProblem::Damaged,
                "More slots than the mode has.");
        Require(!problemOf([](auto &keys) { keys.at("LeftKat").resize(2); }), "Fewer slots leave the rest unassigned.");
    }

    // Any one byte of a played replay changed: it is refused, or what it now says is played without an exception and
    // then compared with the result.
    void TestReplayChangedBytes()
    {
        const auto pattern = MixedPattern();
        ScriptedAttempt attempt(SessionOf(pattern));
        attempt.Run(Start, RhythmTime{-20'000});
        attempt.Tap('C', RhythmTime{-5'000});
        attempt.Run(RhythmTime{50'000}, RhythmTime{700'000});
        attempt.Pause(RhythmTime{700'000});
        attempt.Session().Rewind(RhythmTime{700'000}, RhythmTime{});
        attempt.Tap('C', RhythmTime{3'000});
        attempt.Run(RhythmTime{50'000}, RhythmTime{1'600'000});
        attempt.Pause(RhythmTime{1'600'000});
        attempt.Session().RetireRemaining(RhythmTime{1'600'000});
        const auto result = attempt.End(PlayEndReason::Interrupted, RhythmTime{1'600'000});
        const auto played = EncodeReplay(*result->Summary().replay);
        std::size_t refused = 0, differed = 0, same = 0;
        for (std::size_t at = 0; at < played.size(); ++at)
            for (const std::uint8_t flip : std::array<std::uint8_t, 4>{0x01, 0x10, 0x80, 0xFF})
            {
                auto changed = played;
                changed[at] ^= std::byte{flip};
                const auto read = DecodeReplay(changed);
                const auto *replay = std::get_if<AttemptReplay>(&read);
                if (replay == nullptr)
                    ++refused;
                else if (CheckReplay(*SessionOf(pattern), *replay, *result))
                    ++differed;
                else
                    ++same;
            }
        std::cout << std::format("Replay with a changed byte: {} refused, {} with another result, {} harmless\n",
                                 refused, differed, same);
        Require(refused != 0 && differed != 0, "Changed bytes must be refused or give another result.");
    }

    // The longest chart seen so far has 28,341 notes in 46 minutes. Its replay must stay small, and judging it again
    // must take time in proportion to its steps.
    void TestReplayLongChart()
    {
        const auto measure = [](const std::int64_t notes)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 153.4;
            pattern.judgementLevel = 50;
            for (std::int64_t i = 0; i < notes; ++i)
                pattern.notes.push_back({.position = {i / 16, {i % 16, 16}},
                                         .keyType = i % 3 == 0 ? 2 : 1,
                                         .sourceOrder = static_cast<std::size_t>(i)});
            auto session = SessionOf(pattern);
            std::vector<RhythmTime> times;
            for (const auto &note : session->Gear().Lanes().front().Notes())
                times.push_back(note.Timing());
            ScriptedAttempt attempt(std::move(session));
            auto now = Start;
            std::uint64_t seed = 7;
            for (std::size_t i = 0; i < times.size(); ++i)
            {
                // Up to 25 ms early or late, with one note in 37 left out.
                seed = seed * 6'364'136'223'846'793'005ULL + 1'442'695'040'888'963'407ULL;
                const auto at = times[i] + RhythmDuration{static_cast<std::int64_t>((seed >> 33) % 50'001) - 25'000};
                attempt.Run(now, at - RhythmDuration{1});
                if (i % 37 != 5)
                {
                    const std::array<PhysicalKey, 2> keys = i % 3 == 0 ? std::array<PhysicalKey, 2>{'D', 'K'}
                                                                       : std::array<PhysicalKey, 2>{'C', 'M'};
                    attempt.Press(keys[i % 2], at);
                    attempt.Run(at, at + RhythmDuration{20'000});
                    attempt.Release(keys[i % 2], at + RhythmDuration{21'000});
                }
                now = at + RhythmDuration{22'000};
            }
            const auto end = times.back() + RhythmDuration{3'000'000};
            attempt.Run(now, end);
            const auto result = attempt.End(PlayEndReason::Completed, end);
            const auto bytes = EncodeReplay(*result->Summary().replay);
            const auto decoded = DecodeReplay(bytes);
            const auto fresh = SessionOf(pattern);
            const auto begin = std::chrono::steady_clock::now();
            const auto problem = CheckReplay(*fresh, std::get<AttemptReplay>(decoded), *result);
            const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;
            Require(!problem, "The long chart's replay must give the same result.");
            std::cout << std::format("Replay of {} notes: {} steps, {} bytes, detail {} bytes, checked in {:.1f} ms\n",
                                     notes, result->Summary().replay->log.Steps().size(), bytes.size(),
                                     result->SaveDetail().size(), spent.count());
            // The bar's far end and back to the start: the whole log once, then the session emptied.
            const auto playing = SessionOf(pattern);
            auto opened = OpenReplay(*SessionOf(pattern), std::get<AttemptReplay>(decoded), *result);
            ReplayPlayback playback(std::move(std::get<ReplayScript>(opened).steps));
            const auto moved = [&](const RhythmTime to)
            {
                const auto from = std::chrono::steady_clock::now();
                playback.MoveTo(*playing, to);
                return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
            };
            const double ahead = moved(end), back = moved(end - RhythmDuration{5'000'000}), home = moved(Start);
            std::cout << std::format("Moving in it: to the end {:.1f} ms, 5 s back {:.1f} ms, to the start {:.1f} ms\n", ahead,
                                     back, home);
            constexpr std::size_t LargestNote = 32;
            Require(bytes.size() < static_cast<std::size_t>(notes) * LargestNote,
                    "A replay stays within 32 bytes a note.");
        };
        constexpr std::int64_t LongestChart = 28'341;
        for (const auto notes : {LongestChart / 8, LongestChart / 2, LongestChart})
            measure(notes);
    }
} // namespace tests
