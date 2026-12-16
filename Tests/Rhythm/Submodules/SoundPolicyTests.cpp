#include "TestSupport.h"
#include "../../ChartFixtures.h"

namespace tests
{
    void TestIndexedHitSoundChanges()
    {

        ChartParser parser;
        const auto parsed = parser.ParsePattern(R"(
Base BPM: 120
Mode: Taiko
[Time Signature]
--
#measure 3/4
1/4, #bpm 180
)",
                                                "Songs/Pattern/test.ymp");
        Require(parsed.Succeeded(), "Indexed hit sound table must parse.");
        const auto effects = parser.ParseEffect(R"(
Version: 1
[HitSounds]
1: Sounds/pop.wav
2: Sounds/kat.wav
[Sounds]
4, 2/4, #HitSound Kat 1
5, 0/4, #HitSound Don 2
5, 0/4, #HitSound Kat 2
)",
                                                "Songs/Pattern/test.yme");
        Require(effects.Succeeded() && effects.document.hitSoundChanges.size() == 3 &&
                    effects.document.hitSoundChanges.front().position.measure == 3,
                "Explicit YME measures must be one-based, with independently targeted key IDs.");
        TaikoMode mode;
        auto loaded = mode.CreateSession(parsed.document, effects.document);
        Require(loaded.Succeeded(), "Valid indexed changes must load.");
        Require(loaded.session->HitSoundFiles().at("Chart.HitSound.1") ==
                    std::filesystem::path("Songs/Pattern/Sounds/pop.wav"),
                "Hit sound paths must be relative to the YME, not the working directory.");
        auto timeline = MakeTimeline(parsed.document);
        const auto first = timeline.Compile({3, {2, 4}});
        const auto second = timeline.Compile({4, {0, 4}});
        auto sound = [&](PhysicalKey key, RhythmTime time) {
            const auto result = loaded.session->ProcessInput(key, InputEdge::Pressed, time);
            Require(result.audioCues.size() == 1, "One input must produce one cue.");
            return result.audioCues.front().sound;
        };
        Require(sound('D', first - RhythmDuration{1}) == "Taiko.Kat.FreeInput",
                "Change must not apply a microsecond early.");
        Require(sound('D', first) == "Chart.HitSound.1" &&
                    sound('C', first) == "Taiko.Don.FreeInput",
                "Kat-only change must apply at the exact compiled BPM/measure boundary.");
        Require(sound('D', second) == "Chart.HitSound.2" &&
                    sound('C', second) == "Chart.HitSound.2",
                "Two changes at one position must change both actions independently.");
        Require(sound('D', second + RhythmDuration{10'000'000}) == "Chart.HitSound.2",
                "The last change must persist.");
        loaded.session->Reset();
        Require(sound('D', first - RhythmDuration{1}) == "Taiko.Kat.FreeInput",
                "Reset/backward seeking must restore earlier defaults without stale state.");

        for (const std::string row : {"0, 2/4, 1, 2", "4, 2/ 4, 1, 2", "4, 2/4, 1, 3", "4, 2/4, 1",
                                      "4, 2/4, , 2", "4, 2/0, 1, 2", "4, -1/4, 1, 2"})
        {
            Require(!parser.ParseEffect("[Sounds]\n" + row).Succeeded(),
                    "Malformed indexed hit sound rows must be rejected: " + row);
        }
        const auto unknown = parser.ParseEffect("[HitSounds]\n1: a.wav\n[Sounds]\n4, 2/4, #HitSound Kat 999");
        Require(!mode.CreateSession(parsed.document, unknown.document).Succeeded(),
                "Undefined table references must fail chart loading.");
        const auto outside = parser.ParseEffect("[HitSounds]\n1: a.wav\n[Sounds]\n4, 3/4, #HitSound Kat 1");
        Require(!mode.CreateSession(parsed.document, outside.document).Succeeded(),
                "A change at or outside the measure end must be rejected.");
        Require(!parser.ParseEffect("[HitSounds]\n1: a.wav\n1: b.wav").Succeeded(),
                "Duplicate table entries must not be silently discarded.");

        // Explicit note assignments override timed Don/Kat defaults.
        auto pattern = parsed.document;
        pattern.notes.push_back({{3, {2, 4}}, 2, 0, "2"});
        auto explicitNote = mode.CreateSession(pattern, effects.document);
        const auto noteResult =
            explicitNote.session->ProcessInput('D', InputEdge::Pressed, first);
        Require(noteResult.audioCues.size() == 1 &&
                    noteResult.audioCues.front().sound == "Chart.HitSound.2",
                "Explicit per-note hit sound must take precedence.");

        // Both big note first-hit sounds and Kat roll ticks follow Kat changes.
        for (int type : {4, 11, 12, 13, 14})
        {
            pattern = parsed.document;
            pattern.notes.push_back({{3, {2, 4}}, type, type == 4 ? 0 : 1});
            if (type != 4)
                pattern.notes.push_back({{4, {1, 4}}, type, 2});
            auto special = mode.CreateSession(pattern, effects.document);
            Require(special.Succeeded(), "Special-note sound test must load.");
            const auto hit = special.session->ProcessInput('D', InputEdge::Pressed, first);
            Require(hit.audioCues.size() == 1 && hit.audioCues.front().sound == "Chart.HitSound.1",
                    "BigKat and Kat roll inputs must use the current Kat sound.");
        }
    }

    void TestSpecialNoteSoundOverridePriority()
    {
        for (const int type : {15, 16, 17})
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";

            pattern.notes.push_back(
                {{0, {}}, type, 1, "1", {"HitCount=8", "Action=Don", "TickDivision=16"}});
            pattern.notes.push_back({{0, {1, 2}}, type, 2});
            EffectDocument effects;
            effects.hitSounds["1"] = "explicit.wav";
            effects.hitSounds["2"] = "timed.wav";
            effects.hitSoundChanges.push_back({{0, {}}, "2", 1});
            auto loaded = TaikoMode{}.CreateSession(pattern, effects);
            Require(loaded.Succeeded(), "Special sound priority chart must load.");
            const auto head =
                loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{});
            Require(head.audioCues.size() == 1 &&
                        head.audioCues.front().sound == "Chart.HitSound.1",
                    "Balloon, DengDeng and Buzz explicit sounds must override timed Don defaults.");
            if (type == 17)
            {
                const std::array<PhysicalKey, 1> held{'C'};
                const auto tick = loaded.session->Update(RhythmTime{125'000}, held);
                Require(tick.audioCues.size() == 1 &&
                            tick.audioCues.front().sound == "Chart.HitSound.1",
                        "Buzz body ticks must retain the explicit sound assignment.");
            }
        }
    }

    namespace
    {
        // One big note at 0 (BigDon 3 or BigKat 4), optionally with a chart hit sound, in a fresh session.
        [[nodiscard]] ModeLoadResult BigNoteSession(const TaikoNoteType type, const std::string &hitSound = {})
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120.0;
            pattern.notes.push_back(PatternNote{.position = {0, Rational{0, 1}},
                                                .keyType = static_cast<int>(type),
                                                .actionType = static_cast<int>(TaikoPatternAction::Down),
                                                .hitSound = hitSound});
            EffectDocument effects;
            if (!hitSound.empty())
                effects.hitSounds[hitSound] = "explicit.wav";
            ModeLoadResult loaded = TaikoMode{}.CreateSession(pattern, effects);
            Require(loaded.Succeeded(), "A single big-note chart must load.");
            return loaded;
        }

        [[nodiscard]] std::vector<std::string> Sounds(const NoteProcessResult &result)
        {
            std::vector<std::string> sounds;
            for (const auto &cue : result.audioCues)
                sounds.emplace_back(cue.sound.View());
            return sounds;
        }
    } // namespace

    // A big note sounds on both hits: its own sound on the first, the ordinary note's on the second. A second hit
    // the note refuses (the other colour, or too late for GOOD) is ordinary free input; a note left at one hit adds
    // no sound when it ends. Judgement is unchanged: the note completes on its second accepted hit.
    void TestBigNoteBothHitsSound()
    {
        using SoundList = std::vector<std::string>;
        // In order, for both colours: one cue per hit, the big note's then the ordinary one, and the note completes.
        for (const auto &[type, first, second, key, otherKey, ordinary, otherFree] :
             {std::tuple{TaikoNoteType::BigDon, 'C', 'M', "Taiko.BigDon.FirstHit", 'K', "Taiko.Don.Hit",
                         "Taiko.Kat.FreeInput"},
              std::tuple{TaikoNoteType::BigKat, 'D', 'K', "Taiko.BigKat.FirstHit", 'C', "Taiko.Kat.Hit",
                         "Taiko.Don.FreeInput"}})
        {
            auto loaded = BigNoteSession(type);
            const auto firstHit = loaded.session->ProcessInput(static_cast<PhysicalKey>(first), InputEdge::Pressed,
                                                               RhythmTime::zero());
            Require(Sounds(firstHit) == SoundList{key}, "The first hit of a big note plays the big note's sound.");
            Require(!HasEvent(firstHit, NoteEventType::Completed), "One hit does not complete a big note.");
            // The other colour between the hits: refused, heard as free input, the note still waits.
            const auto wrong = loaded.session->ProcessInput(static_cast<PhysicalKey>(otherKey), InputEdge::Pressed,
                                                            RhythmTime{500});
            Require(Sounds(wrong) == SoundList{otherFree} && !HasEvent(wrong, NoteEventType::HitAccepted),
                    "A second hit of the other colour is refused and heard as free input.");
            const auto secondHit = loaded.session->ProcessInput(static_cast<PhysicalKey>(second), InputEdge::Pressed,
                                                                RhythmTime{1'000});
            Require(Sounds(secondHit) == SoundList{ordinary},
                    "The second hit of a big note plays the ordinary note's sound.");
            Require(HasEvent(secondHit, NoteEventType::Completed), "The second accepted hit completes the big note.");
            // After it completes, a third press is free input like any other.
            const auto third = loaded.session->ProcessInput(static_cast<PhysicalKey>(first), InputEdge::Pressed,
                                                            RhythmTime{2'000});
            Require(third.audioCues.size() == 1 && !HasEvent(third, NoteEventType::HitAccepted),
                    "A press after the big note completed is free input.");
        }

        // Both hands at the same time: two cues, the big note's then the ordinary one.
        {
            auto loaded = BigNoteSession(TaikoNoteType::BigDon);
            const auto firstHit = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime::zero());
            const auto secondHit = loaded.session->ProcessInput('M', InputEdge::Pressed, RhythmTime::zero());
            Require(Sounds(firstHit) == SoundList{"Taiko.BigDon.FirstHit"} &&
                        Sounds(secondHit) == SoundList{"Taiko.Don.Hit"},
                    "Two hits at the same time both sound.");
            Require(HasEvent(secondHit, NoteEventType::Completed), "Two hits at the same time complete the big note.");
        }

        // The second hit at the late edge of GOOD sounds; one microsecond later it is refused: free input, never
        // silence, and the note keeps waiting.
        {
            const auto good = AccuracyRange("Taiko.Default", JudgeLevel{}).HalfWindow(JudgementGrade::Good).count();
            auto edge = BigNoteSession(TaikoNoteType::BigDon);
            static_cast<void>(edge.session->ProcessInput('C', InputEdge::Pressed, RhythmTime::zero()));
            const auto inside = edge.session->ProcessInput('M', InputEdge::Pressed, RhythmTime{good});
            Require(HasEvent(inside, NoteEventType::HitAccepted) && Sounds(inside) == SoundList{"Taiko.Don.Hit"},
                    "A second hit at the late edge of GOOD is taken and plays the ordinary sound.");
            auto late = BigNoteSession(TaikoNoteType::BigDon);
            static_cast<void>(late.session->ProcessInput('C', InputEdge::Pressed, RhythmTime::zero()));
            const auto outside = late.session->ProcessInput('M', InputEdge::Pressed, RhythmTime{good + 1});
            Require(!HasEvent(outside, NoteEventType::HitAccepted) &&
                        Sounds(outside) == SoundList{"Taiko.Don.FreeInput"},
                    "A second hit past GOOD is refused and heard as free input.");
        }

        // Left at one hit: the note ends without a sound of its own.
        {
            auto loaded = BigNoteSession(TaikoNoteType::BigDon);
            static_cast<void>(loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime::zero()));
            const auto ended = loaded.session->Update(RhythmTime{2'000'000}, {});
            Require(ended.audioCues.empty(), "A big note left at one hit adds no sound when it ends.");
        }

        // A chart hit sound stands for the two hits.
        {
            auto loaded = BigNoteSession(TaikoNoteType::BigDon, "1");
            const auto firstHit = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime::zero());
            const auto secondHit = loaded.session->ProcessInput('M', InputEdge::Pressed, RhythmTime{1'000});
            Require(Sounds(firstHit) == SoundList{"Chart.HitSound.1"} && Sounds(secondHit) == SoundList{"Chart.HitSound.1"},
                    "A big note's chart hit sound plays on both hits.");
        }
    }
} // namespace tests

namespace tests
{
    namespace
    {
        // One note of type at 0; a long one ends half a measure (one second at 120 BPM) later.
        [[nodiscard]] ModeLoadResult SingleNoteSession(const TaikoNoteType type)
        {
            const bool isLong = static_cast<int>(type) >= static_cast<int>(TaikoNoteType::Roll);
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120.0;
            PatternNote head{.position = {0, Rational{0, 1}},
                             .keyType = static_cast<int>(type),
                             .actionType = static_cast<int>(isLong ? TaikoPatternAction::LongNoteStart
                                                                   : TaikoPatternAction::Down)};
            if (isLong)
                head.extraData = {"HitCount=8", "Action=Don", "TickDivision=16"};
            pattern.notes.push_back(head);
            if (isLong)
                pattern.notes.push_back(PatternNote{.position = {0, Rational{2, 4}},
                                                    .keyType = static_cast<int>(type),
                                                    .actionType = static_cast<int>(TaikoPatternAction::LongNoteEnd)});
            ModeLoadResult loaded = TaikoMode{}.CreateSession(pattern);
            Require(loaded.Succeeded(), "A single-note chart must load.");
            return loaded;
        }

        [[nodiscard]] std::string Describe(const NoteProcessResult &result)
        {
            std::string text;
            for (const auto &event : result.events)
                text += std::to_string(static_cast<int>(event.type)) + "/" + std::to_string(event.hitIndex) + " ";
            return text;
        }
    } // namespace

    // Every press is heard: whatever the note, the time and the key, a press ends in at least one cue (the note's own
    // or free input). Two presses in a row are checked for every pair of keys, so a note that takes a press without a
    // sound of its own is found.
    void TestEveryPressIsHeard()
    {
        constexpr std::array<PhysicalKey, 4> Keys{'D', 'C', 'M', 'K'};
        constexpr std::array<TaikoNoteType, 12> Types{
            TaikoNoteType::Don,      TaikoNoteType::Kat,         TaikoNoteType::BigDon,  TaikoNoteType::BigKat,
            TaikoNoteType::Purple,   TaikoNoteType::Roll,        TaikoNoteType::TickRoll, TaikoNoteType::BigRoll,
            TaikoNoteType::BigTickRoll, TaikoNoteType::Balloon,  TaikoNoteType::DengDeng, TaikoNoteType::Buzz};
        constexpr std::int64_t First = -250'000, Last = 1'250'000, Step = 23'000, Gap = 17'000;
        std::size_t presses = 0;
        for (const TaikoNoteType type : Types)
            for (std::int64_t at = First; at <= Last; at += Step)
                for (const PhysicalKey first : Keys)
                    for (const PhysicalKey second : Keys)
                    {
                        auto loaded = SingleNoteSession(type);
                        for (const auto &[key, time] : {std::pair{first, at}, std::pair{second, at + Gap}})
                        {
                            static_cast<void>(loaded.session->Update(RhythmTime{time}, {}));
                            const auto pressed = loaded.session->ProcessInput(key, InputEdge::Pressed, RhythmTime{time});
                            ++presses;
                            if (!pressed.audioCues.empty())
                                continue;
                            Require(false, "A press made no sound: note type " + std::to_string(static_cast<int>(type)) +
                                               ", key " + std::string(1, static_cast<char>(key)) + ", " +
                                               std::to_string(time) + " us, events " + Describe(pressed));
                        }
                    }
        Require(presses > 10'000, "The sweep pressed every note, time and key pair.");
    }
} // namespace tests
