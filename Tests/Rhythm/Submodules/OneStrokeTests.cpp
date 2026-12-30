#include "Gauge/HpGaugeSet.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "Taiko/TaikoModeOptions.h"
#include "ReplaySupport.h"
#include "TestSupport.h"
#include <format>

// Max Stroke 1 (GAME-02.16): a big Don or Kat only looks big. It is judged, heard and counted as a Don or Kat, so a
// chart with big notes and the same chart with ordinary ones must show the same play. JudgeLevel 50: GOOD 54.5 ms,
// BAD 90 ms. Default keys with one stroke: D and K are Kat, C and M are Don.
namespace tests
{
    namespace
    {
        // 240 BPM in 4/4: a sixteenth is 62.5 ms. The first note is at 1 s.
        constexpr std::int64_t SixteenthsPerMeasure = 16, Sixteenth = 62'500, ClosingAt = 1'000'000;
        // Times after the first note, in microseconds.
        struct Press
        {
            char key{};
            std::int64_t at{};
        };
        using ChartNotes = std::vector<std::pair<std::int64_t, TaikoNoteType>>; // Sixteenth from the first note, type.

        [[nodiscard]] PatternDocument RowPattern(const ChartNotes &notes)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 240.0;
            pattern.judgementLevel = 50;
            for (const auto &[sixteenth, type] : notes)
                pattern.notes.push_back({.position = {1 + sixteenth / SixteenthsPerMeasure,
                                                      Rational{sixteenth % SixteenthsPerMeasure, SixteenthsPerMeasure}},
                                         .keyType = static_cast<int>(type),
                                         .sourceOrder = pattern.notes.size()});
            return pattern;
        }

        [[nodiscard]] PlaySessionOptions Strokes(const int count)
        {
            PlaySessionOptions options;
            SetTaikoMaxStrokes(options.play, count);
            options.play.hpGauge = HpGaugeKind::Hard;
            return options;
        }
        [[nodiscard]] PlaySessionOptions OneStroke()
        {
            return Strokes(TaikoMinimumStrokes);
        }

        // One play with the HP gauge the game uses. Every press is released a microsecond later.
        class Play final
        {
          public:
            Play(const PatternDocument &pattern, const PlaySessionOptions &options = OneStroke(),
                 const EffectDocument &effects = {})
            {
                auto loaded = TaikoMode{options}.CreateSession(pattern, effects);
                Require(loaded.Succeeded(), "A one-stroke chart must load.");
                session_ = std::move(loaded.session);
                session_->SetResultInitialTime(RhythmTime::zero());
                gauge_.emplace(CreateSessionHp(*session_));
                session_->SetHp(&*gauge_);
                first_ = Notes().front().Timing();
            }
            Play(const Play &) = delete;
            Play &operator=(const Play &) = delete;

            void Tap(const char key, const std::int64_t at)
            {
                const auto time = first_ + RhythmDuration{at};
                Record(session_->ProcessInput(key, InputEdge::Pressed, time));
                Record(session_->ProcessInput(key, InputEdge::Released, time + RhythmDuration{1}));
            }
            void Finish()
            {
                Record(session_->Update(first_ + RhythmDuration{3'000'000}, {}));
            }
            [[nodiscard]] PlaySession &Session() noexcept
            {
                return *session_;
            }
            [[nodiscard]] auto Notes() const
            {
                return session_->Gear().Lanes().front().Notes();
            }
            [[nodiscard]] RhythmTime FirstNote() const noexcept
            {
                return first_;
            }
            // Everything the play shows of its judgements: counts, combo, score, accuracy, HP and the notes.
            [[nodiscard]] std::string State() const
            {
                const auto statistics = session_->Statistics();
                const auto accuracy = session_->Accuracy();
                std::string state = std::format(
                    "score {} accuracy {} combo {}/{} poor {} ok {} errors {}/{} hp {}", session_->Score(),
                    accuracy ? accuracy->Units() : 0, statistics.combo, statistics.maximumCombo, statistics.poorCount,
                    statistics.okCount, statistics.timingErrorSum.count(), statistics.timingErrorCount,
                    gauge_->Shown()->percent);
                for (const auto count : statistics.judgements)
                    state += std::format(" {}", count);
                for (const auto &note : Notes())
                    state += std::format(" [{} {}]", static_cast<int>(note.State()), note.Accuracy().Score().Units());
                return state;
            }
            // The judgement events and hit sounds of every step.
            [[nodiscard]] const std::string &Heard() const noexcept
            {
                return heard_;
            }
            // Ends the play and describes its result: each note's type and accuracy, and the note groups.
            [[nodiscard]] std::string Result()
            {
                const auto taken =
                    session_->TakeResult(PlayEndReason::Completed, first_ + RhythmDuration{3'000'000});
                const auto *result = dynamic_cast<const TaikoPlayResult *>(taken.get());
                Require(result != nullptr, "A one-stroke play must give a Taiko result.");
                std::string text;
                for (const auto &note : result->notes)
                    text += std::format("{} {};", static_cast<int>(note.type), note.accuracy.Units());
                for (const auto &group : result->groups)
                    text += std::format(" {}/{}/{} {};", group.succeeded, group.processed, group.total,
                                        group.accuracy.Units());
                return text;
            }

          private:
            void Record(const NoteProcessResult &result)
            {
                for (const auto &event : result.events)
                    heard_ += std::format("{} {} {} {} {} {} {} {};", event.noteId, static_cast<int>(event.type),
                                          static_cast<int>(event.judgement.grade), event.judgement.signedError.count(),
                                          event.recovery, event.leftAtEarlyBad, event.leftAtPoor, event.wrongPress);
                for (const auto &cue : result.audioCues)
                    heard_ += std::format("{};", cue.sound.View());
            }

            std::unique_ptr<PlaySession> session_;
            std::optional<HpGaugeSet> gauge_; // The session borrows it, so it stays until the play is destroyed.
            RhythmTime first_{};
            std::string heard_;
        };

        // Big notes a sixteenth apart, and the same chart written with ordinary notes.
        const ChartNotes BigChart{{0, TaikoNoteType::BigDon},
                                  {1, TaikoNoteType::BigKat},
                                  {2, TaikoNoteType::BigDon},
                                  {SixteenthsPerMeasure, TaikoNoteType::Don}};
        const ChartNotes SmallChart{{0, TaikoNoteType::Don},
                                    {1, TaikoNoteType::Kat},
                                    {2, TaikoNoteType::Don},
                                    {SixteenthsPerMeasure, TaikoNoteType::Don}};
    } // namespace

    // The same presses give the big chart exactly what they give the ordinary one: counts, combo, score, accuracy, HP,
    // every event and hit sound, and the result's notes and groups. One hand or two, early or late, at any rate and
    // judge level.
    void TestOneStrokeBigNoteIsOrdinary()
    {
        const std::vector<std::vector<Press>> scripts{
            {},
            {{'C', 0}},
            {{'C', 15'000}, {'K', Sixteenth}, {'C', 2 * Sixteenth}},
            {{'C', 40'000}},
            {{'C', -54'500}},
            {{'C', 70'000}},
            {{'C', -70'000}},
            {{'C', -70'000}, {'C', 0}},
            {{'C', -70'000}, {'C', 70'000}},
            {{'K', -20'000}},
            {{'K', -20'000}, {'C', 0}},
            {{'K', 60'000}, {'C', 70'000}},
            {{'C', -70'000}, {'K', -60'000}, {'C', 0}},
            // Both hands on a big note: the second press is whatever it is after an ordinary note.
            {{'C', 0}, {'M', 0}, {'K', Sixteenth}, {'D', Sixteenth}},
            {{'C', 0}, {'M', 5'000}, {'K', Sixteenth}},
            {{'C', 0}, {'M', 30'000}, {'K', Sixteenth}},
            {{'C', 70'000}, {'M', 75'000}},
        };
        const auto syncopation = ChartParser{}.ParseEffect("[Zone]\n1,0/1,#Syncopation ON\n3,0/1,#Syncopation OFF\n",
                                                           "one-stroke.yme");
        Require(syncopation.Succeeded(), "The syncopation fixture must parse.");
        std::array<PlaySessionOptions, 3> options{OneStroke(), OneStroke(), OneStroke()};
        options[1].play.accelerate = 1.5;
        options[2].play.judgeLevel = JudgeLevel{20};
        const std::array<std::pair<PlaySessionOptions, EffectDocument>, 4> settings{
            {{options[0], {}}, {options[1], {}}, {options[2], {}}, {options[0], syncopation.document}}};
        for (const auto &[chosen, effects] : settings)
            for (std::size_t i = 0; i < scripts.size(); ++i)
            {
                Play big(RowPattern(BigChart), chosen, effects);
                Play ordinary(RowPattern(SmallChart), chosen, effects);
                for (Play *play : {&big, &ordinary})
                {
                    for (const auto &press : scripts[i])
                        play->Tap(press.key, press.at);
                    play->Tap('C', ClosingAt);
                    play->Finish();
                }
                const std::string name = std::format("Script {}: a one-stroke big note plays as an ordinary one.", i);
                Require(big.State() == ordinary.State(), name + "\n" + big.State() + "\n" + ordinary.State());
                Require(big.Heard() == ordinary.Heard(), name + "\n" + big.Heard() + "\n" + ordinary.Heard());
                const std::string bigResult = big.Result(), ordinaryResult = ordinary.Result();
                Require(bigResult == ordinaryResult, name + "\n" + bigResult + "\n" + ordinaryResult);
            }
    }

    // Only the look stays big. Two to four strokes still take two hits, and a purple note takes Don and Kat.
    void TestOneStrokeOtherNotes()
    {
        const auto big = RowPattern({{0, TaikoNoteType::BigDon}});
        Play one(big);
        Require(one.Session().FindNotePresentation(1)->visualKind == NoteVisualKind::BigDon,
                "A one-stroke big note keeps the big note's picture.");
        one.Tap('C', 0);
        Require(one.Notes().front().State() == NoteState::Completed, "One hit finishes a one-stroke big note.");

        for (const int count : {2, 3, 4})
        {
            Play two(big, Strokes(count));
            two.Tap('C', 0);
            Require(two.Notes().front().State() != NoteState::Completed, "A big note takes two hits.");
            two.Tap('M', 5'000);
            Require(two.Notes().front().State() == NoteState::Completed, "The second hit finishes a big note.");
        }

        Play purple(RowPattern({{0, TaikoNoteType::Purple}}));
        purple.Tap('C', 0);
        Require(purple.Notes().front().State() != NoteState::Completed, "A purple note takes two hits.");
        purple.Tap('K', 5'000);
        Require(purple.Notes().front().State() == NoteState::Completed, "A purple note takes Don and Kat.");

        // Mirror swaps the side first, then the big note plays as that side's ordinary one.
        PlaySessionOptions mirrored = OneStroke();
        mirrored.play.mirror = true;
        Play swapped(big, mirrored);
        Require(swapped.Session().FindNotePresentation(1)->visualKind == NoteVisualKind::BigKat,
                "A mirrored big Don looks like a big Kat.");
        swapped.Tap('D', 0);
        Require(swapped.Notes().front().State() == NoteState::Completed, "A mirrored big Don takes one Kat.");
    }

    // A replay and a rewind judge a one-stroke play as it was; autoplay presses each big note once.
    void TestOneStrokeRestore()
    {
        const auto pattern = RowPattern(BigChart);
        Play play(pattern);
        play.Tap('C', 0);
        play.Tap('M', 5'000);
        const std::string before = play.State();
        play.Session().RewindJudgements(play.FirstNote() + RhythmDuration{5'002});
        Require(play.State() == before, "A rewind judges a one-stroke play again as it was.");
        play.Tap('K', Sixteenth);
        play.Finish();
        const auto result =
            play.Session().TakeResult(PlayEndReason::Completed, play.FirstNote() + RhythmDuration{3'000'000});
        Require(result != nullptr, "The one-stroke play must give a result.");
        Play again(pattern);
        RequireReplayMatches(again.Session(), *result, "one stroke");

        const auto options = OneStroke();
        const TaikoMode mode{options};
        Play watched(pattern);
        const auto automatic = mode.CreateAutoPlay(watched.Session());
        Require(automatic.has_value(), "Autoplay must play a one-stroke chart.");
        std::size_t presses = 0;
        for (const auto &input : automatic->log.Inputs())
        {
            presses += input.edge == InputEdge::Pressed ? 1 : 0;
            static_cast<void>(watched.Session().ProcessInput(input.key, input.edge, input.time));
        }
        const auto statistics = watched.Session().Statistics();
        Require(presses == BigChart.size() && statistics.judgements.front() == BigChart.size(),
                "Autoplay presses each note once, all MAX.");
    }
} // namespace tests
