#include "Gauge/PlayHp.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "Mode/Submodules/AutomationPlayback.h"
#include "Taiko/Submodules/TaikoInputBinding.h"
#include "Taiko/TaikoModeOptions.h"
#include "ReplaySupport.h"
#include "TestSupport.h"
#include <format>
#include <functional>
#include <iterator>
#include <utility>

// Judgement regression: every chart below is played under several play options with several scripted input
// streams (exact hits, early/late/wrong/missing hits, roll and balloon counts, random mashing, a pause, a rewind
// and a retire). Each step's note events, hit sounds, finalized accuracies, statistics, HP and automation values,
// and the final result and record detail, are written to a trace whose hash must stay as recorded. A refactor of
// judgement, accuracy, score, HP or result code must not change a single line.
// Every case's replay is then written, read back and judged again on a new session: it must give the same result.
// To see what changed, run YOUMU.Rhythm.Tests with --trace-dir <folder> on both builds and compare the files.
namespace tests
{
    namespace
    {
        constexpr RhythmDuration FrameStep{16'667};
        constexpr RhythmDuration OneMicrosecond{1};

        class JudgementTrace final
        {
          public:
            explicit JudgementTrace(const bool keepText) : keepText_(keepText)
            {
            }
            template <class... Args>
            void Line(const std::format_string<Args...> format, Args &&...args)
            {
                line_.clear();
                std::format_to(std::back_inserter(line_), format, std::forward<Args>(args)...);
                line_.push_back('\n');
                for (const char c : line_)
                {
                    hash_ ^= static_cast<unsigned char>(c);
                    hash_ *= 1'099'511'628'211ULL;
                }
                if (keepText_)
                    text_ += line_;
            }
            [[nodiscard]] std::uint64_t Hash() const noexcept
            {
                return hash_;
            }
            [[nodiscard]] const std::string &Text() const noexcept
            {
                return text_;
            }

          private:
            bool keepText_{};
            std::uint64_t hash_{14'695'981'039'346'656'037ULL};
            std::string line_;
            std::string text_;
        };

        struct ScriptInput
        {
            RhythmTime time{};
            PhysicalKey key{};
            InputEdge edge{InputEdge::Pressed};
        };

        // Taiko's default keys (TaikoInputBindings): two Don and two Kat bindings, each with a secondary key.
        constexpr std::array<PhysicalKey, 4> DonKeys{'C', 'M', 'V', 'N'};
        constexpr std::array<PhysicalKey, 4> KatKeys{'D', 'K', 'F', 'J'};
        // Mashing also presses a key no binding uses.
        constexpr std::array<PhysicalKey, 9> MashKeys{'C', 'M', 'V', 'N', 'D', 'K', 'F', 'J', 'Q'};

        [[nodiscard]] bool IsKatVisual(const NoteVisualKind kind) noexcept
        {
            if (kind == NoteVisualKind::Kat || kind == NoteVisualKind::BigKat)
                return true;
            return kind == NoteVisualKind::KatBuzz;
        }

        void TraceAccuracy(JudgementTrace &trace, const std::string_view tag, const NoteAccuracy &accuracy)
        {
            std::string rates;
            for (const double rate : accuracy.hitScoreRates)
                rates += std::format("{},", rate);
            trace.Line("{} {} {} {} {} [{}] {} {} {} {} {} {} {}", tag, accuracy.noteId,
                       static_cast<int>(accuracy.target.kind), accuracy.target.hits, accuracy.target.ticks, rates,
                       accuracy.acceptedHits, accuracy.acceptedTicks, accuracy.finalized, accuracy.rejectedTiming,
                       static_cast<int>(accuracy.averageGrade), accuracy.Score().Units(),
                       static_cast<int>(accuracy.CompletionGrade()));
        }

        void TraceResult(JudgementTrace &trace, const NoteProcessResult &result)
        {
            for (const auto &event : result.events)
                trace.Line("E {} {} {} {} {} {} {} {} {} {} {} {} {} {} {}", event.noteId,
                           static_cast<int>(event.type), static_cast<int>(event.stateBefore),
                           static_cast<int>(event.stateAfter), static_cast<int>(event.judgement.grade),
                           event.judgement.signedError.count(), event.judgement.scoreRate, event.eventTime.count(),
                           event.hitIndex, event.tickIndex,
                           event.inputAction ? static_cast<std::int64_t>(*event.inputAction) : -1, event.recovery,
                           event.leftAtEarlyBad, event.leftAtPoor, event.wrongPress);
            for (const auto &cue : result.audioCues)
                trace.Line("C {} {} {} {} {} {} {} {}", cue.sound.View(), cue.bus.View(), cue.timelineTime.count(), cue.volume,
                           cue.pitch, cue.pan, cue.reverbSend, cue.priority);
            for (const auto &accuracy : result.finalizedAccuracies)
                TraceAccuracy(trace, "A", accuracy);
        }

        void TraceSessionState(JudgementTrace &trace, const PlaySession &session, const PlayHp &gauges)
        {
            const auto statistics = session.Statistics();
            const auto rate = session.AccuracyRate();
            trace.Line("S {} {} {} {} {} {} {} {} {} {} {} {} {} {} {}", rate ? std::format("{}", *rate) : "-",
                       session.Score(), statistics.combo, statistics.maximumCombo, statistics.judgements[0],
                       statistics.judgements[1], statistics.judgements[2], statistics.judgements[3],
                       statistics.judgements[4], statistics.judgements[5], statistics.okCount, statistics.poorCount,
                       statistics.timingErrorSum.count(), statistics.timingErrorCount, session.FinalizedNoteCount());
            if (const auto &last = session.LastNoteAccuracy())
                TraceAccuracy(trace, "L", *last);
            // The gauge on screen, then every gauge the play counts.
            const HpGaugeState hp = gauges.Shown().value_or(HpShown{}).gauge;
            trace.Line("H {} {} {} {} {} {} {} {}", static_cast<int>(hp.kind), hp.percent, hp.applicable, hp.passed,
                       gauges.JudgedHistory().size(), session.CanUseHp(), session.HpDisabled(), session.HpRanOut());
            for (const HpGaugeState &state : gauges.States())
                trace.Line("G {} {} {}", static_cast<int>(state.kind), state.percent, state.passed);
        }

        void TraceFrame(JudgementTrace &trace, const PlaySession &session, AutomationPlayback &automation,
                        const RhythmTime now)
        {
            std::string values;
            for (const auto &value : automation.Evaluate(now))
                values += std::format("{}:{}={} ", static_cast<int>(value.type), value.target, value.value);
            trace.Line("F {} {} {} [{}] {}", now.count(), automation.IsHighlightActive(now),
                       session.ScrollDistance(now + RhythmDuration{1'000'000}, now), values, automation.Error());
        }

        // Plays the session frame by frame like the gameplay controller: before each input the session resolves
        // expiry up to just before it, then takes the input, then the frame's own update.
        class ScriptedPlay final
        {
          public:
            // Both are borrowed for one case; the case owns them and outlives this player.
            ScriptedPlay(PlaySession &session, const PlayHp &gauge, JudgementTrace &trace)
                : session_(session), automation_(session), gauge_(gauge), trace_(trace)
            {
            }
            void Run(const std::span<const ScriptInput> inputs, const RhythmTime from, const RhythmTime to)
            {
                std::size_t next = 0;
                while (next < inputs.size() && inputs[next].time < from)
                    ++next;
                for (auto now = from;; now += FrameStep)
                {
                    const auto frame = std::min(now, to);
                    Advance(inputs, next, frame);
                    if (frame == to)
                        break;
                }
            }
            void ForgetHeldKeys() noexcept
            {
                held_.clear();
            }

          private:
            void Advance(const std::span<const ScriptInput> inputs, std::size_t &next, const RhythmTime now)
            {
                while (next < inputs.size() && inputs[next].time <= now)
                {
                    const auto &input = inputs[next++];
                    Record(session_.Update(input.time - OneMicrosecond, held_));
                    trace_.Line("I {} {} {}", input.time.count(), input.key, static_cast<int>(input.edge));
                    Record(session_.ProcessInput(input.key, input.edge, input.time));
                    if (input.edge == InputEdge::Pressed)
                        held_.push_back(input.key);
                    else
                        std::erase(held_, input.key);
                }
                Record(session_.Update(now, held_));
                TraceFrame(trace_, session_, automation_, now);
            }
            void Record(const NoteProcessResult &result)
            {
                if (result.events.empty() && result.audioCues.empty())
                    return;
                TraceResult(trace_, result);
                TraceSessionState(trace_, session_, gauge_);
            }

            PlaySession &session_;
            AutomationPlayback automation_;
            const PlayHp &gauge_;
            JudgementTrace &trace_;
            std::vector<PhysicalKey> held_;
        };

        struct NoteScriptInfo
        {
            RhythmTime timing{};
            RhythmTime end{};
            NoteVisualKind visual{NoteVisualKind::Unknown};
            NoteAccuracyTarget target;
            std::vector<RhythmTime> ticks;
        };

        [[nodiscard]] std::vector<NoteScriptInfo> ScriptNotes(const PlaySession &session)
        {
            std::vector<NoteScriptInfo> notes;
            for (const auto &lane : session.Gear().Lanes())
                for (const auto &note : lane.Notes())
                {
                    const auto &view = *session.FindNotePresentation(note.Id());
                    notes.push_back({note.Timing(), view.endTime.value_or(note.Timing()), view.visualKind,
                                     note.Accuracy().target, view.tickTimes});
                }
            std::ranges::stable_sort(notes, {}, &NoteScriptInfo::timing);
            return notes;
        }

        class ScriptBuilder final
        {
          public:
            void Tap(const RhythmTime time, const PhysicalKey key, const RhythmDuration hold = OneMicrosecond)
            {
                inputs_.push_back({time, key, InputEdge::Pressed});
                inputs_.push_back({time + hold, key, InputEdge::Released});
            }
            [[nodiscard]] std::vector<ScriptInput> Take()
            {
                std::ranges::stable_sort(inputs_, {}, &ScriptInput::time);
                return std::move(inputs_);
            }

          private:
            std::vector<ScriptInput> inputs_;
        };

        // Every note played to 100%: the inputs of the mode's own perfect play (IPlayGameMode::CreateAutoPlay).
        [[nodiscard]] std::vector<ScriptInput> ExactScript(const TaikoMode &mode, const PlaySession &session)
        {
            std::vector<ScriptInput> script;
            for (const auto &input : mode.CreateAutoPlay(session).value().log.Inputs())
                script.push_back({input.time, input.key, input.edge});
            return script;
        }

        // Early, late, wrong-colour, doubled and missing hits, under- and over-counted rolls, partial tick rolls and
        // early-released holds, chosen per note from fixed tables.
        [[nodiscard]] std::vector<ScriptInput> OffsetScript(const std::span<const NoteScriptInfo> notes)
        {
            static constexpr std::array<long long, 14> Offsets{0,       -8'000,  15'000, -27'000, 33'000,
                                                               -45'000, 52'000,  -70'000, 85'000, -100'000,
                                                               120'000, -140'000, 5'000,  -3'000};
            ScriptBuilder script;
            for (std::size_t i = 0; i < notes.size(); ++i)
            {
                const auto &note = notes[i];
                if (i % 11 == 5)
                    continue;
                const RhythmDuration offset{Offsets[i % Offsets.size()]};
                const bool kat = IsKatVisual(note.visual);
                const auto &right = kat ? KatKeys : DonKeys;
                const auto &wrong = kat ? DonKeys : KatKeys;
                if (i % 13 == 7)
                    script.Tap(note.timing + offset, wrong[2]);
                switch (note.target.kind)
                {
                case NoteAccuracyKind::Hold:
                {
                    const RhythmDuration hold = i % 2 == 0 ? note.end - note.timing + OneMicrosecond
                                                           : (note.end - note.timing) / 2;
                    script.Tap(note.timing + offset, right[i % 2], hold);
                    break;
                }
                case NoteAccuracyKind::Ticks:
                    for (std::size_t tick = 0; tick < note.ticks.size(); ++tick)
                        if ((tick + i) % 3 != 0)
                            script.Tap(note.ticks[tick] + RhythmDuration{static_cast<long long>(tick % 5) * 3'000},
                                       right[tick % 2]);
                    break;
                case NoteAccuracyKind::HitCount:
                {
                    const std::size_t hits = note.target.hits + i % 3;
                    const RhythmDuration spacing{60'000 + static_cast<long long>(i % 4) * 15'000};
                    for (std::size_t hit = 0; hit + 1 < hits; ++hit)
                    {
                        const bool other = note.visual == NoteVisualKind::DengDeng && hit % 2 != 0;
                        script.Tap(note.timing + offset / 2 + spacing * static_cast<long long>(hit),
                                   other ? wrong[hit % 2] : right[hit % 2]);
                    }
                    break;
                }
                case NoteAccuracyKind::TimingHits:
                    script.Tap(note.timing + offset, right[0]);
                    if (i % 19 == 3)
                        script.Tap(note.timing + offset + RhythmDuration{20'000}, right[2]);
                    if (note.target.hits == 2)
                    {
                        const RhythmDuration second{Offsets[(i + 5) % Offsets.size()] / 3};
                        script.Tap(note.timing + offset + second,
                                   note.visual == NoteVisualKind::Purple ? KatKeys[1] : right[1]);
                    }
                    break;
                }
            }
            return script.Take();
        }

        // Seeded random presses of every key, held for random lengths, never pressing a key that is still held.
        [[nodiscard]] std::vector<ScriptInput> MashScript(std::uint64_t seed, const RhythmTime from,
                                                          const RhythmTime to)
        {
            const auto next = [&seed]
            {
                seed = seed * 6'364'136'223'846'793'005ULL + 1'442'695'040'888'963'407ULL;
                return seed >> 33;
            };
            ScriptBuilder script;
            std::array<RhythmTime, MashKeys.size()> releasedAt{};
            releasedAt.fill(from - RhythmDuration{1});
            for (auto time = from; time < to;)
            {
                time += RhythmDuration{4'000 + static_cast<long long>(next() % 140'000)};
                const auto index = static_cast<std::size_t>(next() % MashKeys.size());
                const RhythmDuration hold{1 + static_cast<long long>(next() % 250'000)};
                if (releasedAt[index] >= time)
                    continue;
                script.Tap(time, MashKeys[index], hold);
                releasedAt[index] = time + hold;
            }
            return script.Take();
        }

        // The inputs whose press and release both fall before `limit`.
        [[nodiscard]] std::vector<ScriptInput> CompletedBefore(const std::span<const ScriptInput> inputs,
                                                               const RhythmTime limit)
        {
            std::vector<ScriptInput> kept;
            std::array<std::optional<RhythmTime>, 256> pressed{};
            for (const auto &input : inputs)
            {
                if (input.edge == InputEdge::Pressed)
                {
                    pressed[input.key] = input.time;
                    continue;
                }
                const auto press = std::exchange(pressed[input.key], std::nullopt);
                if (!press || input.time >= limit)
                    continue;
                kept.push_back({*press, input.key, InputEdge::Pressed});
                kept.push_back(input);
            }
            std::ranges::stable_sort(kept, {}, &ScriptInput::time);
            return kept;
        }

        enum class ScriptKind
        {
            Exact,
            Offsets,
            Mash,
            MashWithPause,
            Rewind,
            Retire,
        };
        constexpr std::array<std::pair<ScriptKind, std::string_view>, 6> Scripts{{
            {ScriptKind::Exact, "exact"},
            {ScriptKind::Offsets, "offsets"},
            {ScriptKind::Mash, "mash"},
            {ScriptKind::MashWithPause, "mash-pause"},
            {ScriptKind::Rewind, "rewind"},
            {ScriptKind::Retire, "retire"},
        }};

        // How the rewind script goes back: as the game does, or after a Debug seek to the same place.
        enum class RewindKind
        {
            Game,
            AfterSeek
        };

        struct OptionCase
        {
            std::string_view name;
            PlaySessionOptions options;
            // Max stroke 1 judges big notes by other rules (GAME-02.16), so it has a hash of its own.
            bool oneStroke{};
        };

        [[nodiscard]] std::vector<OptionCase> OptionCases()
        {
            std::vector<OptionCase> cases;
            cases.push_back({"default", {}});
            PlaySessionOptions mirror;
            mirror.play.mirror = true;
            cases.push_back({"mirror", mirror});
            PlaySessionOptions random;
            random.play.random.enabled = true;
            random.play.randomSeed = 0xC0FFEE;
            random.play.random.attemptProbability = .35;
            cases.push_back({"random", random});
            PlaySessionOptions randomMirror;
            randomMirror.play.random.enabled = randomMirror.play.mirror = true;
            randomMirror.play.randomSeed = 7;
            cases.push_back({"random-mirror", randomMirror});
            PlaySessionOptions strict;
            strict.play.judgeLevel = JudgeLevel{20};
            strict.play.accelerate = 1.5;
            strict.globalOffset = RhythmDuration{-12'000};
            cases.push_back({"judge20-accelerate", strict});
            PlaySessionOptions loose;
            loose.play.judgeLevel = JudgeLevel{90};
            loose.play.ignoreScrollEffects = true;
            cases.push_back({"judge90-ignore-scroll", loose});
            PlaySessionOptions oneStroke;
            oneStroke.play.modeOptions.Set(TaikoMaxStrokesKey, 1);
            Require(!TaikoMode{}.PrepareOptions(oneStroke.play.modeOptions), "Max strokes 1 must be a valid option.");
            cases.push_back({"max-strokes-1", oneStroke, true});
            PlaySessionOptions oneStrokeStrict = strict;
            oneStrokeStrict.play.modeOptions = oneStroke.play.modeOptions;
            cases.push_back({"max-strokes-1-judge20-accelerate", oneStrokeStrict, true});
            return cases;
        }

        struct ChartCase
        {
            std::string name;
            std::function<ModeLoadResult(const TaikoMode &)> load;
            std::uint64_t expectedHash{};  // Every option case with two or more strokes.
            std::uint64_t oneStrokeHash{}; // The max stroke 1 cases.
        };

        [[nodiscard]] PatternNote Note(const std::int64_t measure, const Rational fraction, const TaikoNoteType type,
                                       const TaikoPatternAction action = TaikoPatternAction::Down,
                                       std::vector<std::string> extra = {})
        {
            return {.position = {measure, fraction},
                    .keyType = static_cast<int>(type),
                    .actionType = static_cast<int>(action),
                    .extraData = std::move(extra)};
        }

        void AddLong(PatternDocument &pattern, const std::int64_t measure, const Rational begin, const Rational end,
                     const TaikoNoteType type, std::vector<std::string> extra)
        {
            pattern.notes.push_back(Note(measure, begin, type, TaikoPatternAction::LongNoteStart, std::move(extra)));
            pattern.notes.push_back(Note(measure, end, type, TaikoPatternAction::LongNoteEnd));
        }

        // Dense sixteenths of every tap kind around a tempo change and a delay, then each long kind beside taps.
        [[nodiscard]] PatternDocument DenseMixPattern()
        {
            static constexpr std::array<TaikoNoteType, 11> Taps{
                TaikoNoteType::Don,    TaikoNoteType::Kat, TaikoNoteType::Don, TaikoNoteType::BigDon,
                TaikoNoteType::Kat,    TaikoNoteType::BigKat, TaikoNoteType::Purple, TaikoNoteType::Don,
                TaikoNoteType::Kat,    TaikoNoteType::Kat, TaikoNoteType::Don};
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 150;
            pattern.judgementLevel = 50;
            pattern.timing = {{{4, {}}, TimingDirectiveType::Bpm, 210},
                              {{6, {1, 2}}, TimingDirectiveType::DelayMilliseconds, 250}};
            const auto taps = [&pattern](const std::int64_t first, const std::int64_t last)
            {
                for (auto measure = first; measure <= last; ++measure)
                    for (std::int64_t slot = 0; slot < 16; ++slot)
                    {
                        const auto index = static_cast<std::size_t>(measure * 16 + slot);
                        if (index % 3 != 2)
                            pattern.notes.push_back(Note(measure, {slot, 16}, Taps[index % Taps.size()]));
                    }
            };
            taps(1, 6);
            AddLong(pattern, 7, {0, 1}, {1, 4}, TaikoNoteType::Roll, {"HitCount=6"});
            pattern.notes.push_back(Note(7, {3, 8}, TaikoNoteType::Don));
            pattern.notes.push_back(Note(7, {7, 16}, TaikoNoteType::Kat));
            AddLong(pattern, 7, {1, 2}, {3, 4}, TaikoNoteType::BigRoll, {"HitCount=8"});
            pattern.notes.push_back(Note(7, {7, 8}, TaikoNoteType::BigDon));
            AddLong(pattern, 8, {0, 1}, {3, 8}, TaikoNoteType::TickRoll, {"TickDivision=16"});
            pattern.notes.push_back(Note(8, {1, 2}, TaikoNoteType::Kat));
            AddLong(pattern, 8, {5, 8}, {7, 8}, TaikoNoteType::BigTickRoll, {"TickDivision=32"});
            AddLong(pattern, 9, {0, 1}, {1, 4}, TaikoNoteType::Balloon, {"HitCount=5"});
            pattern.notes.push_back(Note(9, {5, 16}, TaikoNoteType::Don));
            AddLong(pattern, 9, {1, 2}, {3, 4}, TaikoNoteType::DengDeng, {"HitCount=6"});
            pattern.notes.push_back(Note(9, {13, 16}, TaikoNoteType::Kat));
            AddLong(pattern, 10, {0, 1}, {3, 8}, TaikoNoteType::Buzz, {"Action=Don", "TickDivision=32"});
            AddLong(pattern, 10, {1, 2}, {7, 8}, TaikoNoteType::Buzz, {"Action=Kat", "TickDivision=16"});
            taps(11, 12);
            for (std::size_t order = 0; order < pattern.notes.size(); ++order)
                pattern.notes[order].sourceOrder = order;
            return pattern;
        }

        // Curves that pass load-time sampling (129 points, u = k/128) but go negative between two samples for longer
        // than a frame while playing: the session keeps each track's last valid value and shows the first error.
        [[nodiscard]] EffectDocument BrokenAutomationEffects()
        {
            const auto parsed = ChartParser{}.ParseEffect(R"([Interpolation]
Singular: 1/(u-0.1)^2
DipNearTenth: (u-0.09766)^2-0.000008
DipNearThird: (u-0.30078)^2-0.000008
[Speed]
5,0/1,Area,7,0/1,#ScrollSpeed,From=1,To=1,Curve=DipNearThird
[Sounds]
1,0/1,Area,3,0/1,#Volume HitSound,From=1,To=1,Curve=Singular
3,0/1,Area,5,0/1,#Volume TickSound,From=1,To=1,Curve=DipNearTenth
8,0/1,Area,11,0/1,#Volume HitSound,From=2,To=2,Curve=DipNearThird
[Zone]
2,0/1,#Syncopation ON
4,0/1,#Syncopation OFF
3,0/1,#Highlight ON
6,0/1,#Highlight OFF
)",
                                                          "judgement-regression.yme");
            Require(parsed.Succeeded(), "The broken-automation fixture must pass load-time validation.");
            return parsed.document;
        }

        [[nodiscard]] std::vector<ChartCase> ChartCases(const std::filesystem::path &songsRoot)
        {
            const auto charts = songsRoot / "Takahashi yoko - Angel Dream Handshaking/Chart";
            const auto file = [&charts](const char *relative)
            { return [path = charts / relative](const TaikoMode &mode) { return mode.LoadSession(path); }; };
            // Hashes of the current rules, the same in Debug and Release. Never update them to make a refactor pass:
            // a different hash means a judgement, accuracy, score, HP, hit-sound or result change.
            // The four HP gauges (HP-01) changed every hash: the traced HP lines are those of Floating's four gauges and
            // the result detail names each gauge's kind. Every other line stayed as it was.
            // The second hash is the max stroke 1 cases. A one-stroke big note plays as an ordinary one (GAME-02.16), so they left the
            // first hash, which is otherwise what it was.
            // Floating shows the deciding gauge after the last note (HP-01.9), so the first number of the traced HP lines
            // from there on is Easy's or Normal's where it was Normal's. measure-test and all-notes have no
            // such line and kept their hashes. With the shown gauge chosen as before the others are as they were too.
            return {
                {"dream", file("Konpaku Sariel - Dream/angeldream.ymp"), 0x0ab1f5912ad99bc6, 0xbb3834ee1e211308},
                {"measure-test", file("Konpaku Sariel - measure test/angeldream [measure test].ymp"),
                 0xbfe091d28dea8a1b, 0x3319a3a3c35bc916},
                {"test", file("Konpaku Sariel - test/angeldream [test].ymp"), 0x28ae5256272d25c6, 0xe138bb56980b15b9},
                {"all-notes", file("Unknown - All Notes Verification/angeldream [all notes test].ymp"),
                 0x1998e0cb1cf0f8c8, 0x27724f513ac4ed52},
                // effects and broken-automation: the speed effects lost their Whole/Separate targets (FMT-01.21), so
                // the traced automation lines read "0:=" and "[]" where they read "0:Whole=" and "[Whole]".
                {"effects", file("Unknown - YME Effects Verification/angeldream [effects test].ymp"),
                 0xc925d05d9232e8ef, 0x43bfb3c76c116da6},
                {"dense-mix", [](const TaikoMode &mode) { return mode.CreateSession(DenseMixPattern()); },
                 0x9a777025c85e8348, 0xeb60bf8e1f7f60da},
                {"broken-automation",
                 [](const TaikoMode &mode) { return mode.CreateSession(DenseMixPattern(), BrokenAutomationEffects()); },
                 0x46e8f4c69c559885, 0xf4833efe3327e5ab},
            };
        }

        [[nodiscard]] std::unique_ptr<IPlayResult> TraceNotesAndResult(JudgementTrace &trace, PlaySession &session,
                                                                       const PlayEndReason reason,
                                                                       const RhythmTime end)
        {
            for (const auto &lane : session.Gear().Lanes())
                for (const auto &note : lane.Notes())
                {
                    trace.Line("N {} {} {}", note.Id(), note.Timing().count(), static_cast<int>(note.State()));
                    TraceAccuracy(trace, "N", note.Accuracy());
                }
            auto result = session.TakeResult(reason, end);
            Require(result != nullptr, "Every regression case must produce a result.");
            const auto &summary = result->Summary();
            Require(summary.replay.has_value(), "Every attempt must leave its replay.");
            const auto inputs = summary.replay->log.Inputs();
            trace.Line("R {} {} {} {} {} {} {} {} {} {} {} {} {} {} {}", summary.accuracy.Units(), summary.score,
                       summary.totalNotes, summary.processedNotes, summary.unprocessedNotes, summary.maximumCombo,
                       static_cast<int>(summary.endReason), summary.initialTime.count(), summary.endTime.count(),
                       summary.judgementLevel.Format(), inputs.size(), summary.controls.size(),
                       summary.pauseMenuUsed, summary.CanUseHp(), summary.IsCleared());
            for (const auto &input : inputs)
                trace.Line("RI {} {} {} {}", input.time.count(), session.InputMapping().at(input.key), input.key,
                           static_cast<int>(input.edge));
            for (const auto &control : summary.controls)
                trace.Line("RK {} {} {} {} {}", static_cast<int>(control.type), control.from.count(),
                           control.to.count(), control.inputIndex, control.pauseMenuShown);
            for (const auto &hp : summary.hpGauges)
                trace.Line("RG {} {} {} {}", static_cast<int>(hp.kind), hp.percent, hp.applicable, hp.passed);
            if (summary.hpHistory)
                for (const auto &point : *summary.hpHistory)
                    trace.Line("RP {} {}", point.time.count(), point.percent);
            for (const auto &count : result->JudgementCounts())
                trace.Line("RJ {} {}", count.key, count.count);
            trace.Line("RD {}", result->SaveDetail());
            return result;
        }

        struct CaseCounts
        {
            std::size_t cases{};
            std::size_t notes{};
            std::size_t inputs{};
        };

        void PlayCase(const ChartCase &chart, const OptionCase &option, const ScriptKind script,
                      const std::string_view scriptName, const RewindKind rewind, JudgementTrace &trace,
                      CaseCounts &counts)
        {
            const TaikoMode mode(option.options);
            auto loaded = chart.load(mode);
            Require(loaded.Succeeded(), "Regression chart " + chart.name + " must load.");
            auto &session = *loaded.session;
            // The session borrows its HP for this case only; both end with it. The options' default gauge, Floating,
            // counts all four.
            PlayHp gauge = CreateSessionHp(session);
            session.SetHp(&gauge);

            const auto notes = ScriptNotes(session);
            Require(!notes.empty(), "Regression chart " + chart.name + " must have notes.");
            const auto first = notes.front().timing;
            const auto last = std::ranges::max(notes, {}, &NoteScriptInfo::end).end;
            const auto from = first - RhythmDuration{2'000'000};
            const auto to = last + RhythmDuration{1'000'000};
            const auto at = [from, to](const long long percent) { return from + (to - from) * percent / 100; };
            session.SetResultInitialTime(from);
            ScriptedPlay play(session, gauge, trace);
            std::vector<ScriptInput> inputs;
            PlayEndReason reason = PlayEndReason::Completed;
            RhythmTime end = to;
            switch (script)
            {
            case ScriptKind::Exact:
                inputs = ExactScript(mode, session);
                play.Run(inputs, from, to);
                break;
            case ScriptKind::Offsets:
                inputs = OffsetScript(notes);
                play.Run(inputs, from, to);
                break;
            case ScriptKind::Mash:
                inputs = MashScript(0x5EED'0001, from, to);
                play.Run(inputs, from, to);
                break;
            case ScriptKind::MashWithPause:
            {
                inputs = MashScript(0x5EED'0002, from, to);
                const auto pause = at(40);
                play.Run(inputs, from, pause);
                session.RecordPause(pause, true);
                session.RecordResume(pause, pause);
                trace.Line("P {}", pause.count());
                play.Run(inputs, pause + OneMicrosecond, to);
                break;
            }
            case ScriptKind::Rewind:
            {
                const auto rewindAt = at(60);
                const auto &starts = session.Timing().measureStarts;
                RhythmTime target = from;
                if (!starts.empty() && rewindAt >= starts.front())
                {
                    const auto after = std::ranges::upper_bound(starts, rewindAt);
                    const auto index = static_cast<std::size_t>(std::distance(starts.begin(), after) - 1);
                    target = starts[index > 2 ? index - 2 : 0];
                }
                inputs = CompletedBefore(MashScript(0x5EED'0003, from, to), rewindAt);
                play.Run(inputs, from, rewindAt);
                // The recorded traces judge HP again up to the target first, as the Debug seek does.
                if (rewind == RewindKind::AfterSeek)
                    session.RewindJudgements(target);
                session.Rewind(rewindAt, target);
                play.ForgetHeldKeys();
                trace.Line("W {} {}", rewindAt.count(), target.count());
                TraceSessionState(trace, session, gauge);
                const auto again = OffsetScript(notes);
                play.Run(again, target, to);
                inputs.insert(inputs.end(), again.begin(), again.end());
                break;
            }
            case ScriptKind::Retire:
                end = at(55);
                inputs = ExactScript(mode, session);
                play.Run(inputs, from, end);
                session.RetireRemaining(end);
                reason = PlayEndReason::Interrupted;
                TraceSessionState(trace, session, gauge);
                break;
            }
            const auto result = TraceNotesAndResult(trace, session, reason, end);
            ++counts.cases;
            counts.notes += notes.size();
            counts.inputs += inputs.size();
            if (script == ScriptKind::Rewind && rewind == RewindKind::AfterSeek)
                return; // A seek is not in the log; the case is played again the game's way.
            const auto again = chart.load(mode);
            RequireReplayMatches(*again.session, *result,
                                 chart.name + " " + std::string(option.name) + " " + std::string(scriptName));
        }
    } // namespace

    void TestJudgementRegression(const std::filesystem::path &songsRoot,
                                 const std::optional<std::filesystem::path> &traceDirectory)
    {
        const auto options = OptionCases();
        CaseCounts total;
        std::size_t mismatches = 0;
        for (const auto &chart : ChartCases(songsRoot))
        {
            JudgementTrace chartTrace(false), oneStrokeTrace(false);
            CaseCounts counts;
            std::string dump;
            for (const auto &option : options)
                for (const auto &[script, scriptName] : Scripts)
                {
                    JudgementTrace trace(traceDirectory.has_value());
                    PlayCase(chart, option, script, scriptName, RewindKind::AfterSeek, trace, counts);
                    if (script == ScriptKind::Rewind)
                    {
                        JudgementTrace untraced(false);
                        CaseCounts uncounted;
                        PlayCase(chart, option, script, scriptName, RewindKind::Game, untraced, uncounted);
                    }
                    JudgementTrace &hashed = option.oneStroke ? oneStrokeTrace : chartTrace;
                    hashed.Line("{} {} {:016x}", option.name, scriptName, trace.Hash());
                    if (traceDirectory)
                        dump += std::format("### {} {} {:016x}\n{}", option.name, scriptName, trace.Hash(),
                                            trace.Text());
                }
            if (traceDirectory)
                WriteTextFile(*traceDirectory / (chart.name + ".txt"), dump);
            const bool twoStrokes = chartTrace.Hash() == chart.expectedHash;
            const bool oneStroke = oneStrokeTrace.Hash() == chart.oneStrokeHash;
            const bool matches = twoStrokes && oneStroke;
            std::cout << std::format("Judgement regression {}: {} cases, {} notes, {} inputs, hash {:016x}{}, "
                                     "one stroke {:016x}{}\n",
                                     chart.name, counts.cases, counts.notes, counts.inputs, chartTrace.Hash(),
                                     twoStrokes ? "" : " (differs)", oneStrokeTrace.Hash(),
                                     oneStroke ? "" : " (differs)");
            if (!matches)
                ++mismatches;
            total.cases += counts.cases;
            total.notes += counts.notes;
            total.inputs += counts.inputs;
        }
        std::cout << std::format("Judgement regression total: {} cases, {} notes judged, {} inputs\n", total.cases,
                                 total.notes, total.inputs);
        Require(mismatches == 0, "Judgement, accuracy, score, HP or result traces changed. Run with --trace-dir on "
                                 "this build and on main and compare the files.");
    }
} // namespace tests
