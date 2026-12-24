#include "Note/Submodules/CountedHitInputRule.h"
#include "Note/Submodules/SequenceInputRule.h"
#include "ReplaySupport.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"

namespace tests
{
    namespace
    {
        constexpr PhysicalKey LeftDon = 'C', RightDon = 'M', LeftKat = 'D', RightKat = 'K';
        // The target note, half a measure into a 120 BPM chart, and the times around it at JudgeLevel 50
        // (GOOD 54.5 ms, BAD 90 ms).
        constexpr RhythmTime Target{1'000'000};
        constexpr RhythmDuration OutOfRange{200'000}, Bad{70'000}, Good{40'000};

        struct TwoHits
        {
            const char *name{};
            TaikoNoteType type{};
            PhysicalKey first{}, last{}; // The two hits.
            PhysicalKey wrong{};         // Refused after the first hit, whenever it comes.
            NoteVisualKind whole{}, half{};
        };
        constexpr std::array TwoHitCases{
            TwoHits{"big don", TaikoNoteType::BigDon, LeftDon, RightDon, LeftKat, NoteVisualKind::BigDon, NoteVisualKind::Don},
            TwoHits{"big kat", TaikoNoteType::BigKat, LeftKat, RightKat, LeftDon, NoteVisualKind::BigKat, NoteVisualKind::Kat},
            TwoHits{"purple, don first", TaikoNoteType::Purple, LeftDon, LeftKat, RightDon, NoteVisualKind::Purple,
                    NoteVisualKind::Kat},
            TwoHits{"purple, kat first", TaikoNoteType::Purple, LeftKat, LeftDon, RightKat, NoteVisualKind::Purple,
                    NoteVisualKind::Don},
        };

        [[nodiscard]] PatternDocument PatternOf(const TaikoNoteType type)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            pattern.judgementLevel = 50;
            pattern.notes.push_back({.position = {0, {1, 2}}, .keyType = static_cast<int>(type)});
            pattern.notes.push_back({.position = {2, {0, 1}}, .keyType = 1, .sourceOrder = 1});
            return pattern;
        }
        [[nodiscard]] std::unique_ptr<PlaySession> SessionOf(const PatternDocument &pattern,
                                                             const PlaySessionOptions &options = {})
        {
            auto loaded = TaikoMode(options).CreateSession(pattern);
            Require(loaded.Succeeded(), "The last-hit fixture must load.");
            return std::move(loaded.session);
        }
        [[nodiscard]] const INote &NoteAt(const PlaySession &session, const std::size_t index = 0)
        {
            return session.Gear().Lanes().front().Notes()[index];
        }
        [[nodiscard]] NoteVisualKind Look(const PlaySession &session, const std::size_t index = 0)
        {
            const INote &note = NoteAt(session, index);
            return session.FindNotePresentation(note.Id())->VisualNow(note);
        }
        void Tap(PlaySession &session, const PhysicalKey key, const RhythmTime at)
        {
            static_cast<void>(session.ProcessInput(key, InputEdge::Pressed, at));
            static_cast<void>(session.ProcessInput(key, InputEdge::Released, at));
        }
        void RequireLook(const PlaySession &session, const NoteVisualKind expected, const std::string &when)
        {
            Require(Look(session) == expected, when);
        }

        // Refused presses first (each leaves the whole look), then the first hit, refused presses again, then the end.
        void CheckRefusedPresses(const TwoHits &note)
        {
            const std::string name = note.name;
            for (const bool earlyBad : {false, true})
            {
                const auto session = SessionOf(PatternOf(note.type));
                RequireLook(*session, note.whole, name + ": whole before any press.");
                Tap(*session, note.first, Target - OutOfRange);
                RequireLook(*session, note.whole, name + ": a press out of range is no hit.");
                if (earlyBad)
                    Tap(*session, note.first, Target - Bad);
                RequireLook(*session, note.whole, name + ": an early BAD is no hit.");
                Tap(*session, note.first, Target - Good);
                RequireLook(*session, note.half, name + ": the taken hit leaves the small note of the other one.");
                Tap(*session, note.wrong, Target);
                RequireLook(*session, note.half, name + ": a POOR on the last hit keeps the small note.");
                Tap(*session, note.last, Target + Bad);
                RequireLook(*session, note.half, name + ": a late BAD on the last hit keeps the small note.");
                static_cast<void>(session->Update(Target + OutOfRange));
                Require(NoteAt(*session).State() == NoteState::Missed && !NoteAt(*session).LastHitAction(),
                        name + ": a missed note waits for no hit.");
            }
        }
    } // namespace

    // A big or purple note shows the small note of the one hit it still needs, and only while it waits for that hit.
    void TestLastHitLook()
    {
        for (const TwoHits &note : TwoHitCases)
        {
            const std::string name = note.name;
            CheckRefusedPresses(note);
            const auto session = SessionOf(PatternOf(note.type));
            Tap(*session, note.first, Target);
            const auto action = NoteAt(*session).LastHitAction();
            Require(action && action == session->InputMapping().at(note.last), name + ": the rule names the last hit.");
            RequireLook(*session, note.half, name + ": one hit left.");
            Tap(*session, note.last, Target + RhythmDuration{1});
            Require(NoteAt(*session).State() == NoteState::Completed && !NoteAt(*session).LastHitAction(),
                    name + ": a finished note waits for no hit.");
            Require(Look(*session, 1) == NoteVisualKind::Don, name + ": the next note keeps its look.");
        }
        // A wrong colour before the first hit (a purple note has none).
        for (const TwoHits &note : {TwoHitCases[0], TwoHitCases[1]})
        {
            const auto session = SessionOf(PatternOf(note.type));
            Tap(*session, note.wrong, Target);
            RequireLook(*session, note.whole, std::string(note.name) + ": a POOR is no hit.");
            Tap(*session, note.first, Target);
            RequireLook(*session, note.half, std::string(note.name) + ": the hit after a POOR is taken.");
        }
    }

    // The look follows the note's state whichever way the state came: rewinds, a retry, a replay moved to any time.
    void TestLastHitLookFollowsState()
    {
        for (const TwoHits &note : TwoHitCases)
        {
            const std::string name = note.name;
            const auto pattern = PatternOf(note.type);
            const auto session = SessionOf(pattern);
            Tap(*session, note.first, Target);
            Tap(*session, note.last, Target + Good);
            session->RecordPause(Target + OutOfRange, true);
            session->Rewind(Target + OutOfRange, Target + Good);
            RequireLook(*session, note.half, name + ": a rewind between the hits keeps the first.");
            session->Rewind(Target + Good, Target);
            RequireLook(*session, note.whole, name + ": a rewind to before the first hit.");
            // Purple may be hit in the other order this time.
            Tap(*session, note.last, Target);
            const bool purple = note.type == TaikoNoteType::Purple;
            const auto other = note.half == NoteVisualKind::Don ? NoteVisualKind::Kat : NoteVisualKind::Don;
            RequireLook(*session, purple ? other : note.half, name + ": the hit after the rewind decides.");
            session->Reset();
            RequireLook(*session, note.whole, name + ": a retry starts whole.");

            ScriptedAttempt attempt(SessionOf(pattern));
            attempt.Run(ScriptedAttempt::Start, Target - Good);
            attempt.Tap(note.first, Target - Good + RhythmDuration{1'000});
            attempt.Run(Target - RhythmDuration{20'000}, Target + RhythmDuration{20'000});
            attempt.Tap(note.last, Target + Good);
            attempt.Run(Target + OutOfRange, RhythmTime{6'000'000});
            const auto result = attempt.End(PlayEndReason::Completed, RhythmTime{6'000'000});
            RequirePlaybackMatches([&pattern] { return SessionOf(pattern); }, *result, name);
            auto opened = OpenReplay(*SessionOf(pattern), *result->Summary().replay, *result);
            Require(std::holds_alternative<ReplayScript>(opened), name + ": the replay opens.");
            const auto played = SessionOf(pattern);
            Require(UseReplayKeys(*played, *result->Summary().replay), name + ": the replay's keys fit.");
            ReplayPlayback playback(std::get<ReplayScript>(opened).steps);
            for (int round = 0; round < 3; ++round)
            {
                playback.MoveTo(*played, Target);
                RequireLook(*played, note.half, name + ": a replay moved between the hits.");
                playback.MoveTo(*played, Target - Bad);
                RequireLook(*played, note.whole, name + ": a replay moved to before them.");
            }
        }
    }

    // Mirror and Random change the note that plays, so its last hit and small look change with it.
    void TestLastHitLookOptions()
    {
        for (const std::uint64_t seed : {0ULL, 1ULL, 2ULL, 3ULL, 4ULL, 5ULL})
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            constexpr std::array types{TaikoNoteType::BigDon, TaikoNoteType::BigKat, TaikoNoteType::Purple};
            constexpr std::size_t count = 24;
            for (std::size_t i = 0; i < count; ++i)
                pattern.notes.push_back({.position = {static_cast<std::int64_t>(i), {0, 1}},
                                         .keyType = static_cast<int>(types[i % types.size()]),
                                         .sourceOrder = i});
            PlaySessionOptions options;
            options.play.mirror = seed % 2 == 0;
            options.play.random.enabled = seed != 0; // Seed 0: Mirror alone.
            options.play.random.attemptProbability = 1;
            options.play.random.seed = seed;
            const auto session = SessionOf(pattern, options);
            for (std::size_t i = 0; i < count; ++i)
            {
                const INote &note = NoteAt(*session, i);
                const NoteVisualKind whole = Look(*session, i);
                const bool purple = whole == NoteVisualKind::Purple;
                Require(purple == (types[i % types.size()] == TaikoNoteType::Purple), "Purple stays purple.");
                if (seed == 0 && !purple)
                    Require((whole == NoteVisualKind::BigKat) == (types[i % types.size()] == TaikoNoteType::BigDon),
                            "Mirror swaps the big notes.");
                const bool kat = whole == NoteVisualKind::BigKat;
                Tap(*session, kat ? LeftKat : LeftDon, note.Timing());
                Require(Look(*session, i) == (kat || purple ? NoteVisualKind::Kat : NoteVisualKind::Don),
                        "The small note has the colour the played note still needs.");
                Tap(*session, kat || purple ? RightKat : RightDon, note.Timing());
                Require(note.State() == NoteState::Completed, "That colour finishes the note.");
            }
        }
    }

    // Only a note that ends on a fixed list of hits names its last one, whatever their number.
    void TestLastHitOfOtherNotes()
    {
        const AccuracyRange profile;
        const auto hit = [](INote &note, const NoteAction action)
        { static_cast<void>(note.ProcessInput({.time = {}, .action = action, .physicalKey = 'C'})); };
        RuleBasedNote three(1, {}, profile, std::make_unique<CountedHitInputRule>(1, 3));
        hit(three, 1);
        Require(!three.LastHitAction(), "Two of three hits are left.");
        hit(three, 1);
        Require(three.LastHitAction() == NoteAction{1}, "One of three hits is left.");
        RuleBasedNote anyOrder(2, {}, profile,
                               std::make_unique<SequenceInputRule>(std::vector<NoteAction>{1, 2, 3}, JudgementGrade::Good, true));
        hit(anyOrder, 3);
        Require(!anyOrder.LastHitAction(), "Two different hits are left.");
        hit(anyOrder, 1);
        Require(anyOrder.LastHitAction() == NoteAction{2}, "The hit not taken yet is the last.");
        RuleBasedNote inOrder(3, {}, profile, std::make_unique<SequenceInputRule>(std::vector<NoteAction>{2, 1}));
        hit(inOrder, 2);
        Require(inOrder.LastHitAction() == NoteAction{1}, "The sequence's own last hit.");

        for (const TaikoNoteType type : {TaikoNoteType::Roll, TaikoNoteType::BigRoll, TaikoNoteType::TickRoll,
                                         TaikoNoteType::BigTickRoll, TaikoNoteType::Balloon, TaikoNoteType::DengDeng,
                                         TaikoNoteType::Buzz})
        {
            auto pattern = MakeLongPattern(type, {"HitCount=3", "TickDivision=8", "Action=Don"});
            const auto session = SessionOf(pattern);
            const NoteVisualKind whole = session->FindNotePresentation(1)->visualKind;
            for (int press = 0; press < 4; ++press)
            {
                Tap(*session, press % 2 == 0 ? LeftDon : LeftKat, RhythmTime{press * 100'000});
                RequireLook(*session, whole, "A long note keeps its look at every hit.");
            }
        }
        for (const TaikoNoteType type : {TaikoNoteType::Don, TaikoNoteType::Kat})
        {
            const auto session = SessionOf(PatternOf(type));
            const NoteVisualKind whole = Look(*session);
            Tap(*session, type == TaikoNoteType::Don ? LeftKat : LeftDon, Target);
            RequireLook(*session, whole, "A small note keeps its look.");
        }
    }
} // namespace tests
