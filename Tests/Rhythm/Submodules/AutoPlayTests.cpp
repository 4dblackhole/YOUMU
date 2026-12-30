#include "ChartBuilder.h"
#include "GameFlow/AutoPlayLaunch.h"
#include "Mode/PlayGameModeFactory.h"
#include "Mode/Replay/AutoPlay.h"
#include "ReplaySupport.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "Taiko/TaikoModeOptions.h"
#include <array>
#include <format>

namespace tests
{
    namespace
    {
        constexpr RhythmTime Start{-2'000'000};
        constexpr RhythmDuration OneMicrosecond{1};
        constexpr std::array CountedKinds{TaikoNoteType::Roll, TaikoNoteType::BigRoll, TaikoNoteType::Balloon,
                                          TaikoNoteType::DengDeng};
        constexpr std::array LongKinds{TaikoNoteType::Roll,        TaikoNoteType::BigRoll, TaikoNoteType::Balloon,
                                       TaikoNoteType::DengDeng,    TaikoNoteType::TickRoll,
                                       TaikoNoteType::BigTickRoll, TaikoNoteType::Buzz};
        constexpr std::array TapKinds{TaikoNoteType::Don, TaikoNoteType::Kat, TaikoNoteType::BigDon,
                                      TaikoNoteType::BigKat, TaikoNoteType::Purple};

        using LoadChart = std::function<ModeLoadResult(const TaikoMode &)>;

        [[nodiscard]] LoadChart Document(const PatternDocument &pattern)
        {
            return [&pattern](const TaikoMode &mode) { return mode.CreateSession(pattern); };
        }
        [[nodiscard]] std::unique_ptr<PlaySession> Load(const TaikoMode &mode, const LoadChart &chart,
                                                        const std::string &name)
        {
            auto loaded = chart(mode);
            Require(loaded.Succeeded(), name + ": the chart must load.");
            return std::move(loaded.session);
        }
        [[nodiscard]] std::unique_ptr<IPlayResult> PlayItself(const LoadChart &chart, const std::string &name,
                                                              const PlaySessionOptions &options = {})
        {
            const TaikoMode mode(options);
            auto run = RunAutoPlay(mode, *Load(mode, chart, name), Start);
            Require(run && run->result, name + ": Taiko plays itself.");
            return std::move(run->result);
        }

        // Comparing every state of a whole song takes far longer than the rest of its check.
        constexpr std::size_t PlaybackCheckedNotes = 100;

        // Every note at 100% in one combo with nothing refused, and the log gives the same play on a new session, also
        // through the stored format.
        void RequirePerfect(const LoadChart &chart, const std::string &name, const PlaySessionOptions &options = {})
        {
            const auto result = PlayItself(chart, name, options);
            const auto &taiko = dynamic_cast<const TaikoPlayResult &>(*result);
            const auto &summary = taiko.summary;
            Require(IsPerfectPlay(summary), std::format("{}: {} of 100000000, combo {} of {}", name,
                                                        summary.accuracy.Units(), summary.maximumCombo, summary.totalNotes));
            Require(summary.processedNotes == summary.totalNotes && summary.score == 100'000'000,
                    name + ": every note is finished and the score is full.");
            const auto otherGrades = std::span(taiko.judgements).subspan(1);
            Require(std::ranges::all_of(otherGrades, [](const std::size_t count) { return count == 0; }) &&
                        taiko.poorCount == 0 && taiko.missedTicks == 0,
                    name + ": nothing but MAX and OK is counted, and no tick is missed.");
            Require(std::ranges::all_of(taiko.timingErrors, [](const TimingErrorSample &sample)
                                        { return sample.error == RhythmDuration::zero(); }),
                    name + ": every timed hit is on its note to the microsecond.");
            Require(summary.controls.empty() && summary.CanUseHp(), name + ": no control, and HP stays on.");
            RequireReplayMatches(*Load(TaikoMode{options}, chart, name), *result, name);
            if (summary.totalNotes < PlaybackCheckedNotes)
                RequirePlaybackMatches([&] { return Load(TaikoMode{options}, chart, name); }, *result, name);
        }

        struct OptionCase
        {
            std::string name;
            PlaySessionOptions options;
        };
        [[nodiscard]] std::vector<OptionCase> OptionCases()
        {
            std::vector<OptionCase> cases{{"default", {}}};
            const auto add = [&cases](const std::string &name, const auto &change)
            {
                cases.push_back({name, {}});
                change(cases.back().options);
            };
            add("mirror", [](auto &o) { o.play.mirror = true; });
            add("random", [](auto &o) { o.play.random = {true, .5}; o.play.randomSeed = 0xC0FFEE; });
            add("judge 1", [](auto &o) { o.play.judgeLevel = JudgeLevel{1}; });
            add("judge 100", [](auto &o) { o.play.judgeLevel = JudgeLevel{100}; });
            add("accelerate 2", [](auto &o) { o.play.accelerate = 2; });
            add("offset", [](auto &o) { o.globalOffset = RhythmDuration{-37'123}; });
            add("max strokes 1", [](auto &o) { o.play.modeOptions.Set(TaikoMaxStrokesKey, 1); });
            add("no keys", [](auto &o)
                {
                    for (const char *column : {"LeftKat", "LeftDon", "RightDon", "RightKat"})
                        o.inputKeys[column] = {0, 0, 0, 0};
                });
            return cases;
        }

        // Every kind of note, stacked and dense, with long notes touched by the notes after them.
        [[nodiscard]] PatternDocument MixedChart()
        {
            ChartBuilder chart;
            auto at = RhythmTime{};
            for (const auto type : TapKinds)
                for (int i = 0; i < 4; ++i, at += RhythmDuration{70'000})
                    chart.Tap(type, at);
            for (const auto type : LongKinds)
                for (const char *side : {"Action=Don", "Action=Kat"})
                {
                    // The other colour right before a Buzz; its key must be up by then.
                    chart.Tap(TaikoNoteType::Don, at).Tap(TaikoNoteType::Kat, at + RhythmDuration{10'000});
                    const auto head = at + RhythmDuration{20'000}, tail = head + RhythmDuration{400'000};
                    chart.Long(type, head, tail, {side, "HitCount=7", "TickDivision=64"});
                    chart.Tap(TaikoNoteType::Don, tail).Tap(TaikoNoteType::Purple, tail).Tap(TaikoNoteType::Don, tail);
                    at = tail + RhythmDuration{150'000};
                }
            return chart.Pattern();
        }

        struct TimedPress
        {
            RhythmTime time{};
            PhysicalKey key{};
        };
        [[nodiscard]] std::vector<TimedPress> PressesOf(const AttemptLog &log)
        {
            std::vector<TimedPress> presses;
            for (const auto &input : log.Inputs())
                if (input.edge == InputEdge::Pressed)
                    presses.push_back({input.time, input.key});
            return presses;
        }
        [[nodiscard]] AttemptReplay PlanOf(const PatternDocument &pattern)
        {
            const TaikoMode mode;
            return mode.CreateAutoPlay(*Load(mode, Document(pattern), "plan")).value();
        }

        // A mode that says nothing about playing itself: only what IPlayGameMode requires.
        class SilentMode final : public IPlayGameMode
        {
          public:
            ModeInputLayout InputLayout() const override { return TaikoMode{}.InputLayout(); }
            std::string_view Id() const noexcept override { return "Silent"; }
            ModeLoadResult LoadSession(const std::filesystem::path &path,
                                       const std::optional<std::filesystem::path> &effects,
                                       std::stop_token stop) const override
            {
                return TaikoMode{}.LoadSession(path, effects, stop);
            }
            ModeLoadResult CreateSession(const PatternDocument &pattern, const EffectDocument &effects,
                                         std::stop_token stop) const override
            {
                return TaikoMode{}.CreateSession(pattern, effects, stop);
            }
        };
    } // namespace

    void TestAutoPlayIsPerfect()
    {
        const auto mixed = MixedChart();
        for (const auto &[name, options] : OptionCases())
            RequirePerfect(Document(mixed), "mixed chart, " + name, options);
    }

    // Roll, big roll, balloon and DengDeng: the first hit on the head, the last on the tail, the rest evenly between
    // them; a single hit is on the head (user decision).
    void TestAutoPlayCountedHits()
    {
        for (const auto type : CountedKinds)
            for (const std::int64_t count : {1, 2, 3, 7, 100, 1024})
                for (const std::int64_t length : {1, 2, 999, 1'000, 100'000, 1'000'000})
                {
                    const auto name = std::format("type {} count {} length {}", static_cast<int>(type), count, length);
                    const RhythmTime head{500'000}, tail = head + RhythmDuration{length};
                    const auto chart = ChartBuilder{}.Long(type, head, tail, {std::format("HitCount={}", count)});
                    RequirePerfect(Document(chart.Pattern()), name);
                    const auto presses = PressesOf(PlanOf(chart.Pattern()).log);
                    Require(std::ssize(presses) == count, name + ": exactly the required hits.");
                    Require(presses.front().time == head, name + ": the first hit is on the head.");
                    Require(count == 1 || presses.back().time == tail, name + ": the last hit is on the tail.");
                    auto shortest = RhythmDuration::max(), longest = RhythmDuration::zero();
                    for (std::size_t i = 1; i < presses.size(); ++i)
                    {
                        shortest = std::min(shortest, presses[i].time - presses[i - 1].time);
                        longest = std::max(longest, presses[i].time - presses[i - 1].time);
                    }
                    Require(count == 1 || longest - shortest <= OneMicrosecond, name + ": the hits are even to 1 us.");
                }
    }

    // A note on a long note's tail or right after it is still hit on its own time.
    void TestAutoPlayAfterLongNotes()
    {
        constexpr RhythmTime Head{500'000}, Tail{900'000};
        const std::vector<std::string> extra{"Action=Don", "HitCount=5", "TickDivision=32"};
        std::size_t needClock = 0;
        for (const auto type : LongKinds)
            for (const std::int64_t gap : {0, 1, 3})
            {
                const auto next = Tail + RhythmDuration{gap};
                const auto name = std::format("type {} with a note {} us after", static_cast<int>(type), gap);
                for (const auto tap : TapKinds)
                {
                    const auto chart = ChartBuilder{}.Long(type, Head, Tail, extra).Tap(tap, next).Tap(tap, next);
                    RequirePerfect(Document(chart.Pattern()), std::format("{}, two taps {}", name, static_cast<int>(tap)));
                }
                // A long note may not start on the tail (GAME-06).
                if (gap != 0)
                    for (const auto after : LongKinds)
                    {
                        const auto chart = ChartBuilder{}.Long(type, Head, Tail, extra).Long(after, next, next + RhythmDuration{400'000}, extra);
                        RequirePerfect(Document(chart.Pattern()), std::format("{}, long {}", name, static_cast<int>(after)));
                    }
                if (gap != 0)
                    continue;

                const auto chart = ChartBuilder{}.Long(type, Head, Tail, extra).Tap(TaikoNoteType::Don, next);
                const auto plan = PlanOf(chart.Pattern());
                const auto steps = plan.log.Steps();
                // The note's press is the last one; a roll's own last hit comes before it in the same microsecond.
                bool clockBefore = false, clockSeen = false;
                for (const auto &step : steps)
                {
                    const auto *input = std::get_if<AttemptInput>(&step);
                    clockSeen |= std::holds_alternative<AttemptClock>(step) && StepTime(step) == Tail;
                    if (input != nullptr && input->edge == InputEdge::Pressed && input->time == Tail)
                        clockBefore = clockSeen;
                }
                Require(clockBefore == (type == TaikoNoteType::Buzz),
                        name + ": only a Buzz needs the clock on its tail before the next note's press.");

                AttemptReplay withoutClock{{}, plan.keys, {}};
                for (const auto &step : steps)
                    if (!std::holds_alternative<AttemptClock>(step))
                        withoutClock.log.Add(step);
                PlayResultSummary span;
                span.initialTime = Start;
                span.endTime = Tail + RhythmDuration{100'000};
                auto run = RunReplay(*Load(TaikoMode{}, Document(chart.Pattern()), name), withoutClock, span);
                needClock += !IsPerfectPlay(std::get<ReplayRun>(run).result->Summary());
            }
        Require(needClock == 1, "Without its clock step the Buzz takes the next note's input; nothing else does.");
    }

    void TestAutoPlayHardCharts()
    {
        const auto extra = [](const std::string &value) { return std::vector<std::string>{"Action=Don", value}; };
        {
            ChartBuilder stacked;
            for (int i = 0; i < 12; ++i)
                stacked.Tap(TapKinds[static_cast<std::size_t>(i) % TapKinds.size()], RhythmTime{1'000'000});
            RequirePerfect(Document(stacked.Pattern()), "twelve notes in one microsecond");
        }
        for (const bool kat : {false, true})
        {
            const auto chart = ChartBuilder{}
                                   .Tap(kat ? TaikoNoteType::BigDon : TaikoNoteType::BigKat, RhythmTime{499'999})
                                   .Long(TaikoNoteType::Buzz, RhythmTime{500'000}, RhythmTime{1'500'000},
                                         {kat ? "Action=Kat" : "Action=Don", "TickDivision=1024"})
                                   .Tap(kat ? TaikoNoteType::Don : TaikoNoteType::Kat, RhythmTime{1'500'000});
            RequirePerfect(Document(chart.Pattern()), "a dense Buzz 1 us after both keys of the other colour");
        }
        {
            // Measure 1's first half is taken back, so the Buzz and the roll have no length left.
            for (const auto type : LongKinds)
            {
                if (type == TaikoNoteType::TickRoll || type == TaikoNoteType::BigTickRoll)
                    continue; // Its ticks in the cut are gone; the next test plays that chart.
                const auto chart = ChartBuilder{}
                                       .Long(type, RhythmTime{2'000'000}, RhythmTime{3'000'000}, extra("HitCount=3"))
                                       .Delay(RhythmTime{3'000'000}, -1'000)
                                       .Tap(TaikoNoteType::Don, RhythmTime{3'500'000});
                const auto name = std::format("type {} of no length", static_cast<int>(type));
                const auto session = Load(TaikoMode{}, Document(chart.Pattern()), name);
                const auto &note = session->Gear().Lanes().front().Notes().front();
                Require(session->FindNotePresentation(note.Id())->endTime == note.Timing(), name + ": head and tail meet.");
                RequirePerfect(Document(chart.Pattern()), name);
            }
        }
        {
            ChartBuilder trill;
            for (std::int64_t i = 0; i < 1'024; ++i)
                trill.Tap(i % 2 == 0 ? TaikoNoteType::Don : TaikoNoteType::Kat, RhythmTime{1'000'000 + i});
            RequirePerfect(Document(trill.Pattern()), "1,024 notes in 1 ms");
        }
    }

    // Charts nobody can play to 100% still run to their end, and every note that can be hit is hit.
    void TestAutoPlayImpossibleCharts()
    {
        // The delay pulls a Kat into the roll before it.
        const auto inside = ChartBuilder{}
                                .Long(TaikoNoteType::Roll, RhythmTime{500'000}, RhythmTime{1'500'000}, {"HitCount=4"})
                                .Tap(TaikoNoteType::Kat, RhythmTime{2'100'000})
                                .Tap(TaikoNoteType::Don, RhythmTime{3'000'000})
                                .Delay(RhythmTime{2'050'000}, -800);
        const auto pulled = PlayItself(Document(inside.Pattern()), "a note inside a roll");
        Require(!IsPerfectPlay(pulled->Summary()) && pulled->Summary().processedNotes == pulled->Summary().totalNotes,
                "A note no one can reach is not called perfect, and the play still ends.");
        Require(dynamic_cast<const TaikoPlayResult &>(*pulled).notes.back().accuracy.Units() == 100'000'000,
                "The note after it is hit.");
        RequireReplayMatches(*Load(TaikoMode{}, Document(inside.Pattern()), "inside"), *pulled, "a note inside a roll");

        // Ticks overwritten by the delay: whatever is left is played.
        for (const auto type : {TaikoNoteType::TickRoll, TaikoNoteType::Buzz})
        {
            const auto cut = ChartBuilder{}
                                 .Long(type, RhythmTime{2'000'000}, RhythmTime{3'000'000}, {"Action=Don", "TickDivision=16"})
                                 .Delay(RhythmTime{3'000'000}, -1'000)
                                 .Tap(TaikoNoteType::Don, RhythmTime{3'500'000});
            const auto result = PlayItself(Document(cut.Pattern()), "cut ticks");
            Require(dynamic_cast<const TaikoPlayResult &>(*result).notes.back().accuracy.Units() == 100'000'000 &&
                        result->Summary().processedNotes == result->Summary().totalNotes,
                    "The note after a cut long note is hit.");
            RequireReplayMatches(*Load(TaikoMode{}, Document(cut.Pattern()), "cut"), *result, "cut ticks");
        }
        const auto empty = PlayItself(Document(ChartBuilder{}.Pattern()), "no notes");
        Require(empty->Summary().totalNotes == 0 && empty->Summary().endTime == Start, "A chart without notes ends at once.");
    }

    // The log's keys are the mode's own, whatever the player set, and they move like hands: sides alternate, no key is
    // pressed while it is down, each is up 60 ms later at the latest, and a Buzz starts with every other key up.
    void TestAutoPlayKeys()
    {
        const auto pattern = MixedChart();
        auto options = OptionCases().back().options; // No keys at all.
        const TaikoMode mode(options);
        const auto session = Load(mode, Document(pattern), "keys");
        const auto before = KeysOf(session->InputLayout());
        const auto plan = mode.CreateAutoPlay(*session).value();
        Require(plan.keys == KeysOf(TaikoMode{}.InputLayout()), "The plan brings the mode's default columns.");
        Require(KeysOf(session->InputLayout()) == before && session->InputMapping().empty(),
                "Planning changes nothing of the session or the player's keys.");

        std::map<PhysicalKey, RhythmTime> down;
        for (const auto &step : plan.log.Steps())
        {
            if (const auto *clock = std::get_if<AttemptClock>(&step))
            {
                for (const auto &[key, since] : down)
                    Require(clock->heldKeys.Contains(key), "A clock step holds exactly the keys that are down.");
                continue;
            }
            const auto &input = std::get<AttemptInput>(step);
            if (input.edge == InputEdge::Pressed)
                Require(down.emplace(input.key, input.time).second, "No key is pressed while it is down.");
            else
                Require(down.erase(input.key) == 1, "Only a key that is down goes up.");
            constexpr RhythmDuration LongestBuzz{400'001};
            Require(std::ranges::all_of(down, [&](const auto &key) { return input.time - key.second <= LongestBuzz; }),
                    "No key stays down for good.");
        }
        Require(down.empty(), "Every key is up at the end.");

        ChartBuilder dons;
        for (int i = 0; i < 6; ++i)
            dons.Tap(TaikoNoteType::Don, RhythmTime{i * 100'000});
        const auto inputs = PlanOf(dons.Pattern()).log.Inputs();
        for (std::size_t i = 0; i < inputs.size(); i += 2)
        {
            Require(inputs[i].key == (i % 4 == 0 ? 'C' : 'M'), "Single notes alternate between left and right.");
            Require(inputs[i + 1].time - inputs[i].time == RhythmDuration{60'000}, "A tap looks pressed for 60 ms.");
        }
        const auto purple = PressesOf(PlanOf(ChartBuilder{}.Tap(TaikoNoteType::Purple, {}).Pattern()).log);
        Require(purple.size() == 2 && purple[0].key == 'C' && purple[1].key == 'K',
                "A purple note takes a hand for each colour.");

        // The hands take turns whatever the colour: Kat, Don, Don, Kat is left, right, left, right.
        ChartBuilder mixed;
        const std::array notes{TaikoNoteType::Kat, TaikoNoteType::Don, TaikoNoteType::Don, TaikoNoteType::Kat, TaikoNoteType::Kat,
                               TaikoNoteType::BigDon, TaikoNoteType::Don, TaikoNoteType::Purple, TaikoNoteType::Kat};
        for (std::size_t i = 0; i < notes.size(); ++i)
            mixed.Tap(notes[i], RhythmTime{static_cast<std::int64_t>(i) * 100'000});
        const auto hands = PressesOf(PlanOf(mixed.Pattern()).log);
        constexpr std::array<PhysicalKey, 11> Expected{'D', 'M', 'C', 'K', 'D', 'M', 'C', 'M', 'C', 'K', 'D'};
        Require(hands.size() == Expected.size(), "A big note and a purple note are two presses each.");
        for (std::size_t i = 0; i < hands.size(); ++i)
            Require(hands[i].key == Expected[i], std::format("Press {} is the other hand's, with the key of its colour.", i));
    }

    void TestAutoPlayModeWithoutPlan()
    {
        const auto pattern = MixedChart();
        const SilentMode mode;
        const auto loaded = mode.CreateSession(pattern, {}, {});
        Require(!mode.CreateAutoPlay(*loaded.session) && !RunAutoPlay(mode, *loaded.session, Start),
                "A mode that does not say how has no auto play.");
        Require(!mode.CanAutoPlay() && TaikoMode{}.CanAutoPlay(), "And says so before there is a session.");
        Require(loaded.session->FinalizedNoteCount() == 0 &&
                    HasEvent(loaded.session->ProcessInput('C', InputEdge::Pressed, {}), NoteEventType::HitAccepted),
                "Its session is untouched and plays as ever.");
    }

    // It goes on as long after its last note as a player's does: 3 real seconds, whatever Accelerate is.
    void TestAutoPlayEnd()
    {
        const auto pattern = MixedChart();
        for (const double accelerate : {0.5, 1.0, 2.0})
        {
            PlaySessionOptions options;
            options.play.accelerate = accelerate;
            const auto result = PlayItself(Document(pattern), "end", options);
            const auto last = StepTime(result->Summary().replay->log.Steps().back());
            const RhythmDuration delay{static_cast<std::int64_t>(3'000'000 * accelerate)};
            Require(result->Summary().endTime == last + delay,
                    std::format("At {}x the play ends 3 real seconds after its last step.", accelerate));
            Require(result->Summary().endReason == PlayEndReason::Completed, "It is a completed play.");
        }
    }

    // What song select and Retry hand to the play Scene: the script a checked replay of the same play gives, on a session
    // with the mode's keys whatever the player set, and no result to go back to.
    void TestAutoPlayLaunch()
    {
        const auto pattern = MixedChart();
        for (auto [name, options] : OptionCases())
        {
            options.play.autoPlay = true;
            const TaikoMode mode(options);
            const auto load = [&] { return Load(mode, Document(pattern), name); };
            auto launch = OpenAutoPlay(mode, *load(), load());
            Require(launch && launch->result && launch->replay.session, name + ": Taiko opens its own play.");
            Require(launch->tagKey == "Replay.autoPlay" && !launch->record && !launch->backToResult,
                    name + ": it is named an auto play, belongs to no record and goes back to song select.");
            const auto &summary = launch->result->Summary();
            Require(summary.playOptions.autoPlay && IsPerfectPlay(summary), name + ": its result says what it is.");

            auto checked = OpenReplay(*load(), *summary.replay, *launch->result);
            Require(std::holds_alternative<ReplayScript>(checked), name + ": its log is a replay like any other.");
            const auto &expected = std::get<ReplayScript>(checked);
            const auto &script = launch->replay.script;
            Require(std::ranges::equal(script.steps, expected.steps, {}, &ReplayStep::playsAt, &ReplayStep::playsAt) &&
                        script.start == expected.start && script.end == expected.end,
                    name + ": the script is the one the check would give.");
            Require(script.hp.At(script.end).percent == expected.hp.At(script.end).percent &&
                        script.hp.At(script.end).kind == expected.hp.At(script.end).kind,
                    name + ": with the same HP on the same gauge.");
            Require(!script.cues.empty() && std::ranges::is_sorted(script.cues, {}, &AudioCueRequest::timelineTime),
                    name + ": its sounds are known beforehand.");

            auto &session = *launch->replay.session;
            Require(KeysOf(session.InputLayout()) == KeysOf(TaikoMode{}.InputLayout()),
                    name + ": the screen shows the mode's own keys.");
            ReplayPlayback playback(std::move(launch->replay.script.steps));
            while (playback.Next(session, summary.endTime))
            {
            }
            Require(session.Score() == summary.score && session.Accuracy() == summary.accuracy,
                    name + ": what is shown ends with the result's score.");
        }
        const SilentMode silent;
        const auto load = [&] { return std::move(silent.CreateSession(pattern, {}, {}).session); };
        Require(!OpenAutoPlay(silent, *load(), load()), "A mode without auto play opens none.");
    }

    // Every chart of the catalog plays itself to 100%, and how long that takes beside loading it.
    void TestAutoPlayCatalog(const std::filesystem::path &songsRoot)
    {
        std::size_t charts = 0, notes = 0;
        std::chrono::duration<double, std::milli> loading{}, playing{}, slowest{};
        const auto now = [] { return std::chrono::steady_clock::now(); };
        for (const auto &entry : std::filesystem::recursive_directory_iterator(songsRoot))
        {
            if (entry.path().extension() != ".ymp")
                continue;
            const LoadChart chart = [&entry](const TaikoMode &mode) { return mode.LoadSession(entry.path()); };
            const auto name = "catalog chart " + std::to_string(++charts);
            for (const auto &[option, options] : OptionCases())
                RequirePerfect(chart, name + ", " + option, options);
            const TaikoMode mode;
            const auto begin = now();
            const auto session = Load(mode, chart, name);
            const auto loaded = now();
            notes += RunAutoPlay(mode, *session, Start)->result->Summary().totalNotes;
            const std::chrono::duration<double, std::milli> play = now() - loaded;
            loading += loaded - begin;
            playing += play;
            slowest = std::max(slowest, play);
        }
        Require(charts != 0, "The catalog must hold charts.");
        std::cout << std::format("Auto play: {} charts, {} notes perfect; load {:.1f} ms, play {:.1f} ms, slowest {:.1f} ms\n",
                                 charts, notes, loading.count(), playing.count(), slowest.count());
    }

    // The size of the longest chart seen: 28,341 notes in 46 minutes, with a long note in every sixteen.
    void TestAutoPlayLongChart()
    {
        const auto measure = [](const std::int64_t notes)
        {
            ChartBuilder chart;
            for (std::int64_t i = 0; i < notes; ++i)
            {
                const RhythmTime at{i * 98'000};
                const auto turn = static_cast<std::size_t>(i);
                if (i % 16 == 15)
                    chart.Long(LongKinds[turn / 16 % LongKinds.size()], at, at + RhythmDuration{90'000},
                               {"Action=Don", "HitCount=4", "TickDivision=64"});
                else
                    chart.Tap(TapKinds[turn % TapKinds.size()], at);
            }
            const TaikoMode mode;
            const auto session = Load(mode, Document(chart.Pattern()), "long chart");
            auto playing = Load(mode, Document(chart.Pattern()), "long chart");
            const auto begin = std::chrono::steady_clock::now();
            const auto launch = OpenAutoPlay(mode, *session, std::move(playing));
            const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;
            Require(launch && IsPerfectPlay(launch->result->Summary()), "The long chart is played to 100%.");
            const auto steps = launch->replay.script.steps.size();
            std::cout << std::format("Auto play of {} notes: {} steps ({} KB), {:.1f} ms\n", notes, steps,
                                     steps * sizeof(AttemptStep) / 1024, spent.count());
        };
        constexpr std::int64_t LongestChart = 28'341;
        for (const auto notes : {LongestChart / 8, LongestChart / 2, LongestChart})
            measure(notes);
    }
} // namespace tests
