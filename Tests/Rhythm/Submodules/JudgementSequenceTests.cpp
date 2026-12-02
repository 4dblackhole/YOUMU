#include "Gauge/BasicHpGauge.h"
#include "TestSupport.h"

namespace tests
{
    namespace
    {
        constexpr std::size_t Max = 0, Bad = 4, Miss = 5;
        // Four notes worth one quarter each, HP 1.00: a clean note adds 30%p and a BAD, POOR or MISS takes 30%p.
        constexpr std::size_t NoteCount = 4;
        constexpr std::int64_t FirstNote = 0, SecondNote = 500'000, TargetNote = 1'000'000, LastNote = 2'000'000;
        constexpr std::int64_t BeforeTarget = 900'000, AfterTarget = 1'700'000;
        constexpr double HpUnit = 120.0 / NoteCount;
        constexpr std::uint32_t FullScore = 100'000'000;

        // One key press, as microseconds from the target note. Held keys are released only after the target ended.
        struct Press
        {
            char key{};
            std::int64_t at{};
            bool held{};
        };
        enum class Outcome
        {
            Clean,
            Bad,
            Poor,
            Miss
        };
        // `waiting` presses come first and leave the note unfinished: until the next one nothing may be lost yet.
        struct Sequence
        {
            const char *name{};
            int keyType{};
            Outcome outcome{};
            std::vector<Press> presses;
            std::size_t waiting{};
        };
        // What the play shows, after the target note and after the clean note behind it.
        struct Expected
        {
            std::size_t bad{}, poor{}, miss{};
            std::size_t combo{}, maximumCombo{};
            double targetScore{}; // Part of the note's score the target keeps.
            double hp{};          // Percent after the target, before the cap.
        };

        Expected ExpectedOf(const Sequence &sequence)
        {
            const bool buzz = sequence.keyType == static_cast<int>(TaikoNoteType::Buzz);
            Expected expected;
            if (sequence.outcome == Outcome::Clean)
            {
                expected.combo = expected.maximumCombo = 3;
                expected.targetScore = 1.0;
                expected.hp = 3 * HpUnit;
                return expected;
            }
            expected.bad = sequence.outcome == Outcome::Bad ? 1 : 0;
            expected.poor = sequence.outcome == Outcome::Poor ? 1 : 0;
            expected.miss = sequence.outcome == Outcome::Miss ? 1 : 0;
            expected.maximumCombo = 2;
            // A Buzz loses only its head half; the body held to the end keeps its half (GAME-03, GAME-04).
            expected.targetScore = buzz ? 0.5 : 0.0;
            expected.hp = buzz ? 2 * HpUnit : HpUnit;
            return expected;
        }

        PatternDocument PatternFor(const int keyType)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120.0;
            pattern.judgementLevel = 50;
            pattern.hpLevel = 1;
            const auto add = [&](const MusicalPosition position, const int type, const int action = 0) {
                pattern.notes.push_back({.position = position, .keyType = type, .actionType = action,
                                         .sourceOrder = pattern.notes.size()});
            };
            const int don = static_cast<int>(TaikoNoteType::Don);
            add({0, {0, 1}}, don);
            add({0, {1, 4}}, don);
            if (keyType == static_cast<int>(TaikoNoteType::Buzz))
            {
                add({0, {1, 2}}, keyType, static_cast<int>(TaikoPatternAction::LongNoteStart));
                pattern.notes.back().extraData = {"Action=Don", "TickDivision=16"};
                add({0, {3, 4}}, keyType, static_cast<int>(TaikoPatternAction::LongNoteEnd));
            }
            else
                add({0, {1, 2}}, keyType);
            add({1, {0, 1}}, don);
            return pattern;
        }

        // A play of one sequence with the HP gauge the game uses.
        class SequencePlay final
        {
          public:
            explicit SequencePlay(const Sequence &sequence) : sequence_(sequence)
            {
                auto loaded = TaikoMode{}.CreateSession(PatternFor(sequence.keyType));
                Require(loaded.Succeeded(), Name("the fixture must load."));
                session_ = std::move(loaded.session);
                Require(session_->PlayableNoteCount() == NoteCount, Name("the fixture has four notes."));
                std::vector<HpNoteDefinition> notes;
                for (const auto &lane : session_->Gear().Lanes())
                    for (const auto &note : lane.Notes())
                        notes.push_back({note.Id(), note.Accuracy().target, note.Profile().HalfWindow(JudgementGrade::Great),
                                         note.Profile().HalfWindow(JudgementGrade::Good)});
                gauge_.emplace(session_->HealthLevel(), notes);
                const std::array<std::reference_wrapper<IHpGauge>, 1> gauges{*gauge_};
                session_->SetHpGauges(gauges);
            }
            SequencePlay(const SequencePlay &) = delete;
            SequencePlay &operator=(const SequencePlay &) = delete;

            void PlayBeforeTarget()
            {
                Tap('C', FirstNote);
                Tap('C', SecondNote);
                CheckBeforeTarget("after two clean notes");
            }
            // Nothing is lost while the note still waits (GAME-05: combo, HP and accuracy settle when it finishes).
            void CheckBeforeTarget(const std::string &when) const
            {
                const auto statistics = session_->Statistics();
                Require(statistics.combo == 2 && statistics.maximumCombo == 2, Name(when + ": the combo stays 2."));
                Require(statistics.judgements[Max] == 2 && statistics.judgements[Bad] + statistics.judgements[Miss] == 0,
                        Name(when + ": only the two MAX are counted."));
                Require(session_->Score() == FullScore / 2, Name(when + ": the score stays at two of four notes."));
                Require(session_->Accuracy() == AccuracyScore::FromUnits(AccuracyScore::MaximumUnits),
                        Name(when + ": the accuracy stays 100%."));
                CheckHp(2 * HpUnit, when);
            }
            void PlayTarget()
            {
                std::vector<PhysicalKey> held;
                for (std::size_t i = 0; i < sequence_.presses.size(); ++i)
                {
                    const auto &press = sequence_.presses[i];
                    static_cast<void>(session_->ProcessInput(press.key, InputEdge::Pressed, RhythmTime{TargetNote + press.at}));
                    if (press.held)
                        held.push_back(static_cast<PhysicalKey>(press.key));
                    else
                        static_cast<void>(
                            session_->ProcessInput(press.key, InputEdge::Released, RhythmTime{TargetNote + press.at + 1}));
                    if (i < sequence_.waiting)
                        CheckBeforeTarget("after press " + std::to_string(i + 1));
                }
                static_cast<void>(session_->Update(RhythmTime{AfterTarget}, held));
                for (const auto key : held)
                    static_cast<void>(session_->ProcessInput(key, InputEdge::Released, RhythmTime{AfterTarget}));
                const auto expected = ExpectedOf(sequence_);
                Check(expected, 3, "after the target note");
            }
            void PlayLastNote()
            {
                Tap('C', LastNote);
                auto expected = ExpectedOf(sequence_);
                ++expected.combo;
                expected.maximumCombo = (std::max)(expected.maximumCombo, expected.combo);
                expected.hp += HpUnit;
                Check(expected, 4, "after the next clean note");
            }
            void RewindBeforeTarget()
            {
                session_->RewindJudgements(RhythmTime{BeforeTarget});
                CheckBeforeTarget("after a rewind");
                Require(session_->Statistics().poorCount == 0, Name("a rewind takes the POOR back."));
            }
            void Retry()
            {
                session_->Reset();
                CheckHp(0.0, "after Retry");
                Require(session_->Score() == 0 && !session_->Accuracy(), Name("Retry clears the score and accuracy."));
            }

          private:
            [[nodiscard]] std::string Name(const std::string &text) const
            {
                return std::string(sequence_.name) + ": " + text;
            }
            void Tap(const char key, const std::int64_t at)
            {
                static_cast<void>(session_->ProcessInput(key, InputEdge::Pressed, RhythmTime{at}));
                static_cast<void>(session_->ProcessInput(key, InputEdge::Released, RhythmTime{at + 1}));
            }
            void CheckHp(const double percent, const std::string &when) const
            {
                const double expected = (std::min)(percent, 100.0);
                Require(std::abs(gauge_->State().percent - expected) < 1e-6,
                        Name(when + ": HP is " + std::to_string(gauge_->State().percent) + ", expected " + std::to_string(expected)));
            }
            // `finished` notes are over: the clean ones count fully and the target keeps its part.
            void Check(const Expected &expected, const std::size_t finished, const std::string &when) const
            {
                const auto statistics = session_->Statistics();
                Require(statistics.judgements[Bad] == expected.bad, Name(when + ": wrong BAD count."));
                Require(statistics.poorCount == expected.poor, Name(when + ": wrong POOR count."));
                Require(statistics.judgements[Miss] == expected.miss, Name(when + ": wrong MISS count."));
                // A recovery counts as its BAD or POOR only: no GOOD..MAX of its own.
                std::size_t graded = statistics.poorCount + statistics.okCount;
                for (const auto count : statistics.judgements)
                    graded += count;
                Require(graded == finished, Name(when + ": each note counts exactly one judgement."));
                Require(statistics.combo == expected.combo && statistics.maximumCombo == expected.maximumCombo,
                        Name(when + ": wrong combo " + std::to_string(statistics.combo) + "/" +
                             std::to_string(statistics.maximumCombo)));
                const double earned = static_cast<double>(finished - 1) + expected.targetScore;
                const auto score = static_cast<std::uint32_t>(FullScore * earned / NoteCount);
                Require(session_->Score() == score, Name(when + ": the score is " + std::to_string(session_->Score()) +
                                                         ", expected " + std::to_string(score)));
                const auto accuracy = static_cast<std::uint32_t>(AccuracyScore::MaximumUnits * earned / static_cast<double>(finished));
                Require(session_->Accuracy() == AccuracyScore::FromUnits(accuracy), Name(when + ": wrong accuracy."));
                CheckHp(expected.hp, when);
            }

            const Sequence &sequence_;
            std::unique_ptr<PlaySession> session_;
            std::optional<BasicHpGauge> gauge_; // The session borrows it, so it stays until the play is destroyed.
        };

        void Run(const Sequence &sequence)
        {
            SequencePlay play(sequence);
            // The same presses give the same result the first time, after a rewind and after Retry.
            play.PlayBeforeTarget();
            play.PlayTarget();
            play.PlayLastNote();
            play.RewindBeforeTarget();
            play.PlayTarget();
            play.PlayLastNote();
            play.Retry();
            play.PlayBeforeTarget();
            play.PlayTarget();
            play.PlayLastNote();
        }
    } // namespace

    // The order of BAD, POOR and recovery on one note, for each kind of note that judges timing (GAME-03, GAME-05, the
    // table in Docs/Features/Gameplay/Rules.md): counts, combo, score, accuracy and HP are all checked while the note
    // waits, when it ends and after the next note. JudgeLevel 50: GOOD 54.5 ms, BAD 90 ms.
    void TestBadPoorSequences()
    {
        constexpr int Don = static_cast<int>(TaikoNoteType::Don), Big = static_cast<int>(TaikoNoteType::BigDon),
                      Purple = static_cast<int>(TaikoNoteType::Purple), Buzz = static_cast<int>(TaikoNoteType::Buzz);
        const std::vector<Sequence> sequences{
            // Normal notes. C and M are Don, D and K are Kat.
            {"Don MAX", Don, Outcome::Clean, {{'C', 0}}, 0},
            {"Don left alone", Don, Outcome::Miss, {}, 0},
            {"Don early BAD, MAX", Don, Outcome::Bad, {{'C', -70'000}, {'C', 0}}, 1},
            {"Don early BAD, GOOD", Don, Outcome::Bad, {{'C', -70'000}, {'C', 40'000}}, 1},
            {"Don early BAD twice, MAX", Don, Outcome::Bad, {{'C', -80'000}, {'C', -65'000}, {'C', 0}}, 2},
            {"Don early BAD, left", Don, Outcome::Bad, {{'C', -70'000}}, 1},
            {"Don early BAD, late BAD", Don, Outcome::Bad, {{'C', -70'000}, {'C', 70'000}}, 1},
            {"Don early BAD, POOR, left", Don, Outcome::Bad, {{'C', -70'000}, {'K', -60'000}}, 2},
            {"Don early BAD, POOR, MAX", Don, Outcome::Bad, {{'C', -70'000}, {'K', -20'000}, {'C', 0}}, 2},
            {"Don late BAD", Don, Outcome::Bad, {{'C', 70'000}}, 0},
            {"Don late BAD, wrong colour", Don, Outcome::Bad, {{'C', 70'000}, {'K', 80'000}}, 0},
            {"Don POOR, left", Don, Outcome::Poor, {{'K', -20'000}}, 1},
            {"Don POOR, MAX", Don, Outcome::Poor, {{'K', -20'000}, {'C', 0}}, 1},
            {"Don POOR, GOOD", Don, Outcome::Poor, {{'K', -20'000}, {'C', 40'000}}, 1},
            {"Don POOR three times, MAX", Don, Outcome::Poor, {{'K', -80'000}, {'D', -70'000}, {'K', -60'000}, {'C', 0}}, 3},
            {"Don POOR, early BAD range, MAX", Don, Outcome::Poor, {{'K', -80'000}, {'C', -65'000}, {'C', 0}}, 2},
            {"Don POOR, early BAD range, left", Don, Outcome::Poor, {{'K', -80'000}, {'C', -65'000}}, 2},
            {"Don POOR, late BAD range, left", Don, Outcome::Poor, {{'K', 60'000}, {'C', 70'000}}, 2},
            // Big notes need both hands.
            {"Big MAX", Big, Outcome::Clean, {{'C', 0}, {'M', 2'000}}, 1},
            {"Big one hand only", Big, Outcome::Miss, {{'C', 0}}, 1},
            {"Big early BAD, both hands", Big, Outcome::Bad, {{'C', -70'000}, {'C', 0}, {'M', 2'000}}, 2},
            {"Big early BAD, left", Big, Outcome::Bad, {{'C', -70'000}}, 1},
            {"Big early BAD, one hand only", Big, Outcome::Bad, {{'C', -70'000}, {'C', 0}}, 2},
            {"Big early BAD, POOR, both hands", Big, Outcome::Bad, {{'C', -70'000}, {'D', -60'000}, {'C', 0}, {'M', 2'000}}, 3},
            {"Big early BAD, POOR, left", Big, Outcome::Bad, {{'C', -70'000}, {'D', -60'000}}, 2},
            {"Big one hand, late BAD", Big, Outcome::Bad, {{'C', 0}, {'M', 70'000}}, 2},
            {"Big late BAD, POOR", Big, Outcome::Bad, {{'C', 60'000}, {'K', 70'000}}, 2},
            {"Big POOR, both hands", Big, Outcome::Poor, {{'D', -20'000}, {'C', 0}, {'M', 2'000}}, 2},
            {"Big POOR between the hands", Big, Outcome::Poor, {{'C', 0}, {'D', 2'000}, {'M', 4'000}}, 2},
            {"Big POOR, left", Big, Outcome::Poor, {{'D', -20'000}}, 1},
            {"Big POOR, early BAD range, both hands", Big, Outcome::Poor, {{'D', -80'000}, {'C', -65'000}, {'C', 0}, {'M', 2'000}}, 3},
            {"Big POOR, late BAD range", Big, Outcome::Poor, {{'K', 60'000}, {'C', 70'000}}, 2},
            // Purple notes need one Don and one Kat, so the same colour twice is the wrong action.
            {"Purple MAX", Purple, Outcome::Clean, {{'C', 0}, {'D', 2'000}}, 1},
            {"Purple early BAD, both colours", Purple, Outcome::Bad, {{'C', -70'000}, {'C', 0}, {'D', 2'000}}, 2},
            {"Purple early BAD, POOR, both colours", Purple, Outcome::Bad, {{'C', -70'000}, {'C', 0}, {'M', 2'000}, {'D', 4'000}}, 3},
            {"Purple POOR, other colour", Purple, Outcome::Poor, {{'C', 0}, {'M', 2'000}, {'D', 4'000}}, 2},
            {"Purple POOR, left", Purple, Outcome::Poor, {{'C', 0}, {'M', 2'000}}, 2},
            {"Purple POOR, late BAD range", Purple, Outcome::Poor, {{'C', 0}, {'M', 2'000}, {'D', 70'000}}, 3},
            // A Buzz head. The last press is held to the end of the body.
            {"Buzz head early BAD, held", Buzz, Outcome::Bad, {{'C', -70'000}, {'C', 0, true}}, 1},
            {"Buzz head POOR, held", Buzz, Outcome::Poor, {{'K', -20'000}, {'C', 0, true}}, 1},
            {"Buzz head early BAD, POOR, held", Buzz, Outcome::Bad, {{'C', -70'000}, {'K', -60'000}, {'C', 0, true}}, 2},
            {"Buzz head POOR, early BAD range, held", Buzz, Outcome::Poor, {{'K', -80'000}, {'C', -65'000}, {'C', 0, true}}, 2},
        };
        for (const auto &sequence : sequences)
            Run(sequence);
    }
} // namespace tests
