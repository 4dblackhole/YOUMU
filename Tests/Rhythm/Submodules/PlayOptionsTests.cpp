#include "Records/LocalOffsetStore.h"
#include "Records/PlayRecordStore.h"
#include "Records/RecordFilter.h"
#include "Records/RecordJudgements.h"
#include "Records/RecordOptionText.h"
#include "Records/RecordReplayCheck.h"
#include "Mode/PlayGameModeFactory.h"
#include "Mode/Replay/ReplayFormat.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "Taiko/Results/TaikoResultArchive.h"
#include "Taiko/TaikoModeOptions.h"
#include "TestSupport.h"
#include "../../CountedSeeds.h"
#include "../../RecordStoreResults.h"
#include <thread>
#include <map>
#include <set>
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <format>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <tuple>
#include <winsqlite/winsqlite3.h>
#pragma comment(lib, "winsqlite3.lib")

namespace tests
{
    namespace
    {
        // Runs SQL on a record database fixture outside the store.
        void RunSql(const std::filesystem::path &file, const std::string &sql)
        {
            sqlite3 *raw{};
            Require(sqlite3_open16(file.c_str(), &raw) == SQLITE_OK, "Record fixture opens.");
            const int status = sqlite3_exec(raw, sql.c_str(), nullptr, nullptr, nullptr);
            sqlite3_close_v2(raw);
            Require(status == SQLITE_OK, "Record fixture SQL runs.");
        }
        // The first column of the first row of a query on a record database outside the store; -1 without one.
        std::int64_t ScalarOf(const std::filesystem::path &file, const char *sql)
        {
            sqlite3 *raw{};
            sqlite3_stmt *statement{};
            std::int64_t value = -1;
            const bool opened = sqlite3_open16(file.c_str(), &raw) == SQLITE_OK;
            if (opened && sqlite3_prepare_v2(raw, sql, -1, &statement, nullptr) == SQLITE_OK)
            {
                if (sqlite3_step(statement) == SQLITE_ROW)
                    value = sqlite3_column_int64(statement, 0);
            }
            sqlite3_finalize(statement);
            sqlite3_close_v2(raw);
            return value;
        }
    } // namespace
    void TestAcceleratedClockAndWindows()
    {
        AccuracyRange range("test", 60);
        for (double rate : {.125, .25, .5, 1., 1.5, 2., 4.})
        {
            RhythmTimer timer;
            timer.Start(1'000'000, 1'000'000, RhythmTime{-100'000}, rate);
            timer.AnchorDspClock(RhythmTime{-100'000}, 48'000, 48'000);
            const auto at = timer.Now(2'000'000);
            Require(at == RhythmTime{static_cast<RhythmTime::rep>(rate * 1'000'000 - 100'000)},
                    "Rate scales QPC chart time once.");
            Require(timer.ToDspClock(at) == 96'000 && timer.FromDspClock(96'000) == at,
                    "Rate preserves roundtrip QPC/DSP mapping.");
            const auto window = range.HalfWindow(JudgementGrade::Good);
            const auto wallEdge = static_cast<std::int64_t>(std::ceil(window.count() / rate));
            timer.Start(0, 1'000'000, RhythmTime{}, rate);
            Require(timer.Now(wallEdge).count() >= window.count(),
                    "Real-time judgement half-window is chart window divided by rate.");
            timer.Pause(2'000'000);
            const auto frozen = timer.Now(9'000'000);
            timer.Resume(9'000'000);
            Require(timer.Now(10'000'000) == frozen + RhythmTime{static_cast<RhythmTime::rep>(rate * 1'000'000)},
                    "Pause/resume preserves rate.");
            timer.Seek(RhythmTime{123}, 11'000'000);
            Require(timer.Now(11'000'000) == RhythmTime{123}, "Seek uses original chart coordinates.");
        }
    }
    void TestTaikoPlayOptions()
    {
        // HP gauge choice (UI-02 Play options): Floating first, then the four gauges.
        PlayOptions gauge;
        const auto choices = HpGaugeSetOf(gauge.hpGauge).Choices();
        Require(gauge.hpGauge == HpGaugeKind::Floating && choices.size() == 5 && choices.back() == HpGaugeKind::Lunatic,
                "Play options start with Floating and offer five gauges.");
        gauge.hpGauge = static_cast<HpGaugeKind>(7);
        Require(gauge.Problem().has_value(), "An unknown HP gauge is not a valid play option.");
        gauge.hpGauge = HpGaugeKind::Legacy;
        Require(!gauge.Problem().has_value() && std::ranges::find(choices, HpGaugeKind::Legacy) == choices.end(),
                "The gauge of the old records is read, and cannot be chosen.");
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.judgementLevel = 50;
        auto add = [&](int measure, int type, int action, std::vector<std::string> extra = {})
        {
            PatternNote n;
            n.position = {measure, {}};
            n.keyType = type;
            n.actionType = action;
            n.extraData = std::move(extra);
            n.sourceOrder = pattern.notes.size();
            pattern.notes.push_back(n);
        };
        add(0, 1, 0);
        add(1, 2, 0);
        add(2, 3, 0);
        add(3, 4, 0);
        add(4, 5, 0);
        add(5, 17, 1, {"Action=Don", "TickDivision=16"});
        add(6, 17, 2);
        add(7, 17, 1, {"Action=Kat", "TickDivision=16"});
        add(8, 17, 2);
        EffectDocument effects;
        EffectCommand speed;
        speed.kind = MakeEffectKind(EffectCommandType::ScrollSpeed);
        speed.beginValue = speed.endValue = 3;
        effects.commands.push_back(speed);
        speed.kind = MakeEffectKind(EffectCommandType::NoteSpeed);
        speed.beginValue = speed.endValue = 2;
        effects.commands.push_back(speed);
        speed.kind = MakeEffectKind(EffectCommandType::OverallSpeed);
        speed.beginValue = speed.endValue = .25;
        effects.commands.push_back(speed);
        PlaySessionOptions options;
        options.play.mirror = true;
        options.play.judgeLevel = JudgeLevel{60};
        options.play.scrollUnit = PlayOptions::ScrollUnit::Bpm;
        options.play.scrollSpeed = 240;
        options.play.ignoreScrollEffects = true;
        options.play.metronome = true;
        auto loaded = TaikoMode(options).CreateSession(pattern, effects);
        Require(loaded.Succeeded(), "Option fixture loads.");
        const std::array expected{NoteVisualKind::Kat,    NoteVisualKind::Don,    NoteVisualKind::BigKat,
                                  NoteVisualKind::BigDon, NoteVisualKind::Purple, NoteVisualKind::KatBuzz,
                                  NoteVisualKind::DonBuzz};
        for (std::size_t i = 0; i < expected.size(); ++i)
            Require(loaded.session->FindNotePresentation(i + 1)->visualKind == expected[i],
                    "Mirror changes all eligible color groups, preserving purple and long pairing.");
        Require(loaded.session->Effects().empty(), "NSV removes the Scroll, Note and Overall speed effects.");
        Require(loaded.session->MinimumOverallSpeed() == 1 && loaded.session->OverallSpeedAt(RhythmTime{}) == 1,
                "Without Overall speed effects the lane keeps its spacing.");
        Require(loaded.session->ScrollDistance(RhythmTime{1'000'000}, RhythmTime{}) == 2'000'000,
                "BPM scroll target scales against base BPM.");
        Require(loaded.session->MinimumScrollMultiplier() == 2, "Visibility expansion uses global scroll multiplier.");
        Require(!loaded.session->metronomeBeats.empty() && loaded.session->metronomeBeats.front().accent,
                "Metronome compiles quarter beats and measure accents off the update thread.");
        const auto hit = loaded.session->ProcessInput('D', InputEdge::Pressed, RhythmTime{});
        Require(HasEvent(hit, NoteEventType::Completed) && hit.audioCues.front().sound == "Taiko.Kat.Hit",
                "Mirrored gameplay action and default sound match presentation.");
        auto result = loaded.session->TakeResult(PlayEndReason::Interrupted, RhythmTime{});
        Require(result->Summary().judgementLevel == 60 && result->Summary().playOptions.mirror,
                "Result freezes effective JudgeLevel and options.");
        Require(pattern.notes.front().keyType == 1, "Play options never mutate source pattern documents.");
        // A scroll speed in BPM on a chart whose base BPM leaves no multiplier (1e-300 / 1e30 underflows to 0) fails
        // that chart's load with the reason, with no session; the same chart plays at a multiplier.
        {
            PatternDocument fast;
            fast.mode = "Taiko";
            fast.baseBpm = 1e30;
            fast.notes = {{{0, {}}, 1}};
            PlaySessionOptions tiny;
            tiny.play.scrollUnit = PlayOptions::ScrollUnit::Bpm;
            tiny.play.scrollSpeed = 1e-300;
            Require(!tiny.play.Problem() && !tiny.play.ScrollMultiplier(fast.baseBpm),
                    "A valid scroll speed may still have no multiplier on an extreme chart.");
            const auto refused = TaikoMode(tiny).CreateSession(fast);
            Require(!refused.Succeeded() && !refused.session && refused.diagnostics.size() == 1,
                    "A chart the scroll speed cannot play fails its load.");
            Require(refused.diagnostics.front().message == PlayOptions::UnrepresentableScroll,
                    "The load error names the scroll speed.");
            tiny.play.scrollUnit = PlayOptions::ScrollUnit::Multiplier;
            tiny.play.scrollSpeed = 2;
            Require(TaikoMode(tiny).CreateSession(fast).Succeeded(), "The same chart plays at a multiplier.");
        }
        // Accelerate by target BPM: the chart's base BPM (120) turns it into the session's multiplier, within 0.5..2x.
        {
            PlaySessionOptions bpm;
            bpm.play.accelerateUnit = PlayOptions::ScrollUnit::Bpm;
            const auto multiplierFor = [&](const double target) {
                bpm.play.accelerate = target;
                auto session = TaikoMode(bpm).CreateSession(pattern);
                Require(session.Succeeded(), "A positive target BPM is a valid Accelerate.");
                Require(session.session->Options().accelerateUnit == PlayOptions::ScrollUnit::Multiplier,
                        "The session keeps the resolved Accelerate multiplier, not the target BPM.");
                const auto multiplier = session.session->Options().accelerate;
                auto result = session.session->TakeResult(PlayEndReason::Interrupted, RhythmTime{});
                Require(result->Summary().playOptions.accelerate == multiplier &&
                            result->Summary().playOptions.accelerateUnit == PlayOptions::ScrollUnit::Multiplier,
                        "Results and records keep the multiplier that was played.");
                return multiplier;
            };
            Require(multiplierFor(180) == 1.5, "Target BPM 180 on a 120 BPM chart plays at 1.5x.");
            Require(multiplierFor(300) == 2.0 && multiplierFor(30) == 0.5,
                    "A target BPM beyond 0.5..2x of the chart plays at the nearest limit.");
            PlayOptions invalid;
            invalid.accelerateUnit = PlayOptions::ScrollUnit::Bpm;
            invalid.accelerate = 0;
            const bool zeroRejected = invalid.Problem().has_value();
            invalid.accelerateUnit = PlayOptions::ScrollUnit::Multiplier;
            invalid.accelerate = 2.5;
            const bool multiplierRejected = invalid.Problem().has_value();
            Require(zeroRejected && multiplierRejected, "Target BPM must be positive and a multiplier stays 0.5..2.");
        }
        // Max strokes: each column plays only its first assigned keys in slot order (default 2, range 1..4).
        {
            PlaySessionOptions strokes;
            strokes.inputKeys["LeftKat"] = {'D', 'F', 'G', 'H'};
            strokes.inputKeys["LeftDon"] = {0, 'V', 0, 'B'};
            const auto keysFor = [&](const int limit, const std::string &id) {
                SetTaikoMaxStrokes(strokes.play, limit);
                auto session = TaikoMode(strokes).CreateSession(pattern);
                Require(session.Succeeded(), "Max strokes 1..4 is a valid play option.");
                const auto &bindings = session.session->InputLayout().bindings;
                return std::ranges::find(bindings, id, &ModeInputBinding::id)->keys;
            };
            Require(TaikoMaxStrokes(PlayOptions{}) == 2 && PlayOptions{}.modeOptions.Empty(),
                    "Max strokes starts at 2; the common options hold no mode option until one is chosen.");
            Require(keysFor(2, "LeftKat") == std::vector<PhysicalKey>{'D', 'F', 0, 0},
                    "Two strokes keep the primary key and the first secondary key.");
            Require(keysFor(4, "LeftKat") == std::vector<PhysicalKey>{'D', 'F', 'G', 'H'},
                    "Four strokes keep every assigned key.");
            Require(keysFor(1, "LeftDon") == std::vector<PhysicalKey>{0, 'V', 0, 0},
                    "Empty slots do not count as strokes; the first assigned key stays.");
            const auto cuesFor = [&](const PhysicalKey key) {
                SetTaikoMaxStrokes(strokes.play, 3);
                auto session = TaikoMode(strokes).CreateSession(pattern);
                return session.session->ProcessInput(key, InputEdge::Pressed, RhythmTime{}).audioCues.size();
            };
            Require(cuesFor('G') > 0 && cuesFor('H') == 0, "A key beyond the limit plays nothing, not even a free hit.");
            // Taiko declares max strokes and checks it against that definition, as a value, not an exception.
            const TaikoMode taiko;
            const auto definitions = taiko.OptionDefinitions();
            Require(definitions.size() == 1 && definitions[0].key == "maxStrokes", "Taiko declares max strokes.");
            Require(definitions[0].minimum == 1 && definitions[0].maximum == 4 && definitions[0].defaultValue == 2,
                    "Max strokes is 1..4, default 2.");
            Require(definitions[0].textKey == "maxStrokes" && definitions[0].iconKey == L"Options.MaxStrokes" &&
                        definitions[0].recordTextKey == "Records.stroke",
                    "Max strokes keeps its label, range text, record text and icon.");
            for (const int outside : {0, 5})
            {
                ModeOptionValues invalid;
                invalid.Set("maxStrokes", outside);
                const auto before = invalid;
                const auto problem = taiko.PrepareOptions(invalid);
                Require(problem == "Invalid play options: max strokes 1..4 required." && invalid == before,
                        "Max strokes stays within 1..4; a refused value leaves the options as they were.");
                PlaySessionOptions refused;
                SetTaikoMaxStrokes(refused.play, outside);
                const auto session = TaikoMode(refused).CreateSession(pattern);
                Require(!session.Succeeded() && session.diagnostics.front().message == *problem,
                        "A session with max strokes outside 1..4 fails with the same message.");
            }
            ModeOptionValues chosen;
            chosen.Set("otherMode", 9);
            Require(!taiko.PrepareOptions(chosen) && chosen.All().size() == 1 && chosen.Find("maxStrokes") == 2,
                    "Preparing keeps only Taiko's own options and fills the default 2.");
            PlaySessionOptions plain;
            const auto played = TaikoMode(plain).CreateSession(pattern);
            Require(played.Succeeded() && played.session->Options().modeOptions.Find("maxStrokes") == 2,
                    "A session keeps the default max strokes it played with, for its result and record.");
            ModeInputLayout fixed{"Fixed", {{"A", "A", 1, {'A', 'S'}}}, false};
            const auto fixedRejected = std::holds_alternative<std::string>(LimitKeysPerBinding(fixed, 1));
            const auto fixedKept = LimitKeysPerBinding(fixed, 2);
            Require(fixedRejected && std::get<ModeInputLayout>(fixedKept).bindings.front().keys.size() == 2,
                    "A layout without empty slots cannot drop a key.");
            Require(std::holds_alternative<std::string>(LimitKeysPerBinding(fixed, 0)),
                    "A binding must keep at least one key.");
        }
        options.play.random.enabled = true;
        options.play.random.attemptProbability = 0;
        auto unchanged = TaikoMode(options).CreateSession(pattern);
        for (std::size_t i = 0; i < expected.size(); ++i)
            Require(unchanged.session->FindNotePresentation(i + 1)->visualKind == expected[i],
                    "Zero attempt probability preserves mirrored notes.");
        options.play.random.attemptProbability = 1;
        options.play.randomSeed = 123456;
        auto a = TaikoMode(options).CreateSession(pattern), b = TaikoMode(options).CreateSession(pattern);
        bool stayed{}, changed{};
        for (std::size_t i = 0; i < expected.size(); ++i)
        {
            const auto kind = a.session->FindNotePresentation(i + 1)->visualKind;
            Require(kind == b.session->FindNotePresentation(i + 1)->visualKind,
                    "Same Random seed reproduces the whole attempt.");
            if (i < 4)
            {
                stayed |= kind == expected[i];
                changed |= kind != expected[i];
            }
            if (i < 2)
                Require(kind == NoteVisualKind::Don || kind == NoteVisualKind::Kat,
                        "Small Random stays in the small group.");
            else if (i < 4)
                Require(kind == NoteVisualKind::BigDon || kind == NoteVisualKind::BigKat,
                        "Big Random stays in the big group.");
            else if (i == 4)
                Require(kind == NoteVisualKind::Purple, "Random excludes purple.");
            else
                Require(kind == NoteVisualKind::DonBuzz || kind == NoteVisualKind::KatBuzz,
                        "Buzz randomization stays in the buzz group.");
        }
        Require(stayed && changed, "100 percent attempts allow both same-color and changed assignments.");
    }
    // One play's options: the chosen seed, or one drawn for a play with Random; without Random no seed is drawn.
    void TestOptionsForPlay()
    {
        CountedSeeds seeds;
        ChosenPlayOptions chosen;
        chosen.mirror = true;
        chosen.random.attemptProbability = .35;
        Require(OptionsForPlay(chosen, seeds).randomSeed == 0 && seeds.Draws() == 0,
                "Without Random and a seed nothing is drawn; the play keeps 0, as its record always had.");
        chosen.randomSeed = 7;
        Require(OptionsForPlay(chosen, seeds).randomSeed == 7, "Without Random a chosen seed stays with the play.");
        chosen.random.enabled = true;
        for (const std::uint64_t seed : {std::uint64_t{0}, std::uint64_t{7}, std::numeric_limits<std::uint64_t>::max()})
        {
            chosen.randomSeed = seed;
            Require(OptionsForPlay(chosen, seeds).randomSeed == seed && seeds.Draws() == 0, "A chosen seed, 0 too, is used as it is.");
        }
        chosen.randomSeed.reset();
        for (std::uint64_t play = 0; play < 3; ++play)
        {
            const auto played = OptionsForPlay(chosen, seeds);
            Require(played.randomSeed == CountedSeeds::First + play && seeds.Draws() == play + 1, "Each play draws one seed.");
            Require(played.mirror && played.random.enabled && played.random.attemptProbability == .35,
                    "The other options are the chosen ones.");
            Require(!chosen.randomSeed, "The choice stays without a seed.");
        }

        // The game's own source: every draw differs, and every one of the 64 bits is both 0 and 1 in some of them (the
        // chance that a fair source fails either is below 2^-100).
        constexpr int Draws = 256;
        SystemRandomSeeds system;
        std::set<std::uint64_t> drawn;
        std::uint64_t everSet{}, alwaysSet = std::numeric_limits<std::uint64_t>::max();
        for (int draw = 0; draw < Draws; ++draw)
        {
            const auto seed = OptionsForPlay(chosen, system).randomSeed;
            drawn.insert(seed);
            everSet |= seed;
            alwaysSet &= seed;
        }
        Require(drawn.size() == Draws && everSet == std::numeric_limits<std::uint64_t>::max() && alwaysSet == 0,
                "Seeds are drawn from the whole uint64 range.");
    }

    // The seed a play drew is in its session, its result and its record, and each of them gives the same notes again.
    void TestDrawnSeedIsKept()
    {
        constexpr std::size_t NoteCount = 64;
        const TemporaryDirectory directory("youmu-drawn-seed");
        PatternDocument pattern;
        pattern.sourcePath = directory.Path() / "fixture.ymp";
        std::ofstream(pattern.sourcePath) << "fixture";
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        for (std::size_t note = 0; note < NoteCount; ++note)
        {
            PatternNote tap;
            tap.position = {static_cast<int>(note), {}};
            tap.keyType = 1;
            tap.sourceOrder = note;
            pattern.notes.push_back(tap);
        }
        const auto open = [&pattern](const PlayOptions &options) {
            PlaySessionOptions session;
            session.play = options;
            auto loaded = TaikoMode(session).CreateSession(pattern);
            Require(loaded.Succeeded(), "The fixture chart opens.");
            loaded.session->SetChartVersion(record_results::TestChartVersion);
            return std::move(loaded.session);
        };
        const auto kinds = [](const PlaySession &session) {
            std::vector<NoteVisualKind> shown;
            for (std::size_t note = 1; note <= NoteCount; ++note)
                shown.push_back(session.FindNotePresentation(note)->visualKind);
            return shown;
        };
        ChosenPlayOptions chosen;
        chosen.random.enabled = true;
        CountedSeeds seeds;
        const PlayRecordStore store(directory.Path() / "plays.sqlite3");
        std::vector<NoteVisualKind> before;
        for (std::uint64_t play = 0; play < 4; ++play)
        {
            const auto options = OptionsForPlay(chosen, seeds);
            const auto session = open(options);
            const auto shown = kinds(*session);
            Require(shown != before, "The next play has other notes.");
            before = shown;
            Require(kinds(*open(options)) == shown, "Retry, with the options of the play, has the same notes.");
            const auto result = session->TakeResult(PlayEndReason::Completed, RhythmTime{});
            Require(result->Summary().playOptions.randomSeed == CountedSeeds::First + play, "The result has the seed played with.");
            const auto id = record_results::Saved(store, PlayRecord::From(*result));
            const auto records = record_results::Records(store.Query(record_results::Chart(pattern.sourcePath), "Taiko", "", 0, 10));
            const auto saved = std::ranges::find(records, id, &PlayRecord::id);
            Require(saved != records.end() && saved->options.randomSeed == CountedSeeds::First + play,
                    "The record has the seed played with.");
            Require(kinds(*open(saved->options)) == shown, "A play or a replay from the record has the same notes.");
        }
        Require(seeds.Draws() == 4, "Only the plays drew a seed.");
    }

    void TestPersistentRecordConditions()
    {
        TemporaryDirectory directory("youmu-record-options");
        const auto database = directory.Path() / "plays.sqlite3";
        const auto pattern = directory.Path() / "real-pattern.ymp";
        std::ofstream(pattern) << "fixture";
        PlayRecord r;
        r.patternPath = pattern;
        r.mode = "Taiko";
        r.chartVersion = record_results::TestChartVersion;
        r.completed = true;
        r.cleared = true;
        r.judgeLevel = 70;
        r.options.random.enabled = true;
        r.options.randomSeed = std::numeric_limits<std::uint64_t>::max();
        r.options.random.attemptProbability = .35;
        r.options.accelerate = 1.5;
        r.options.preserveHitSoundPitch = false;
        r.options.judgeLevel = JudgeLevel{70};
        r.accuracy = AccuracyScore::FromUnits(99'123'456);
        r.totalNotes = 123;
        r.processedNotes = 123;
        r.options.autoPlay = true; // Never saved from a play; nothing keeps it if it were.
        record_results::Saved(PlayRecordStore(database), r);
        r.options.autoPlay = false;
        r.judgeLevel = 50;
        r.options.random.enabled = false;
        r.options.judgeLevel.reset();
        record_results::Saved(PlayRecordStore(database), r);
        auto all = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10));
        Require(all.size() == 2 && all[0].id > all[1].id, "A new store instance sees persistent records, the later of two equal ones first.");
        Require(std::ranges::none_of(all, [](const PlayRecord &read) { return read.options.autoPlay; }),
                "A record played again is a player's play.");
        const auto filtered =
            record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "JudgeLevel >= 60 AND Random = true", 0, 10));
        Require(filtered.size() == 1 && filtered[0].accuracy.Units() == 99'123'456 &&
                    filtered[0].options.randomSeed == std::numeric_limits<std::uint64_t>::max(),
                "Condition query preserves exact accuracy, full uint64 seed and actual effective level.");
        Require(filtered[0].options.judgeLevel == JudgeLevel{70} && !filtered[0].options.preserveHitSoundPitch &&
                    filtered[0].options.accelerate == 1.5,
                "Records preserve independent pitch and JudgeLevel settings.");
        Require(record_results::Records(PlayRecordStore(database)
                        .Query(record_results::Chart(pattern), "Taiko", "NOT (Random = false) OR JudgeLevel < 60", 0, 10))
                        .size() == 2,
                "Boolean precedence and nested conditions work.");
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "RandomSeed = 18446744073709551615", 0, 10)).size() ==
                    2,
                "Seed equality uses the full integer range without floating-point loss.");
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 1, 1)).size() == 1,
                "History pagination does not hide older records.");
        for (const auto invalid : {"JudgeLevel >= 60; DELETE FROM Plays", "FakeOption = 1", "Random > true",
                                   "Random = 2", "JudgeLevel = nan", "(Random=true", "RandomSeed > 1"})
        {
            Require(PlayRecordStore::ValidateQuery(invalid).has_value(), "Invalid query is rejected before execution.");
        }
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10)).size() == 2,
                "Invalid queries never mutate stored records.");
        // Refusals come back as values, and the next good call works.
        const PlayRecordStore store(database);
        Require(record_results::RecordProblem(store.Query(record_results::Chart(pattern), "Taiko", "FakeOption = 1", 0, 10)) ==
                    PlayRecordStore::ValidateQuery("FakeOption = 1").value_or(std::string{}),
                "Query returns the same reason ValidateQuery gives.");
        Require(record_results::RecordProblem(store.Query(record_results::Chart(pattern), "Taiko", "", 0, 0)) == "Invalid record page." &&
                    record_results::RecordProblem(store.Query(record_results::Chart(pattern), "Taiko", "", 0, 101)) == "Invalid record page.",
                "A page of 0 or more than 100 records is refused.");
        Require(record_results::Records(store.Query(record_results::Chart(pattern), "Taiko", "", 0, 100)).size() == 2, "A page of 100 reads.");
        auto inconsistent = r;
        inconsistent.processedNotes = inconsistent.totalNotes + 1;
        Require(record_results::RecordProblem(store.Save(inconsistent)) == "Inconsistent play record summary.",
                "An inconsistent record is refused.");
        inconsistent.mode.clear();
        const std::string unrecorded = "A record requires a real pattern, its chart version and mode.";
        Require(record_results::RecordProblem(store.Save(inconsistent)) == unrecorded, "A record without a mode is refused.");
        auto unversioned = r;
        unversioned.chartVersion.clear();
        Require(record_results::RecordProblem(store.Save(unversioned)) == unrecorded, "A record without a chart version is refused.");
        const auto good = record_results::Saved(store, r);
        const auto kept = record_results::Records(store.Query(record_results::Chart(pattern), "Taiko", "", 0, 10));
        Require(kept.size() == 3 && good == kept.front().id, "A good record saves after refused ones and says its id.");
    }

    // The English option letters (Client/Texts/Languages/en.ini [PlayOptions]); the views read them from the texts.
    const RecordOptionMarks Marks{L"", L"J", L"MR", L"RD", L"NSV", L"OS", {L"x", L" BPM", L"%"}};

    // The record keeps the options' values (a true/false column, the speed), not their letters, so a record saved
    // before the letters became NSV and OS reads back with them.
    void TestStoredOptionsShowCurrentMarks()
    {
        TemporaryDirectory directory("youmu-record-nsv");
        const auto database = directory.Path() / "plays.sqlite3";
        const auto pattern = directory.Path() / "real-pattern.ymp";
        std::ofstream(pattern) << "fixture";
        PlayRecord r;
        r.patternPath = pattern;
        r.mode = "Taiko";
        r.chartVersion = record_results::TestChartVersion;
        r.completed = true;
        r.options.ignoreScrollEffects = true;
        r.options.scrollSpeed = 1.5;
        r.options.judgeLevel = JudgeLevel{30.0};
        r.judgeLevel = JudgeLevel{30.0}; // The play used the level it set.
        r.accuracy = AccuracyScore::FromUnits(90'000'000);
        r.totalNotes = 10;
        r.processedNotes = 10;
        record_results::Saved(PlayRecordStore(database), r);
        const auto read = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10));
        Require(read.size() == 1 && read[0].options.ignoreScrollEffects &&
                    RecordOptionTokens(read[0].options, Marks, 130.0) ==
                        std::vector<std::wstring>{L"J30.00", L"NSV", L"OS195"},
                "A stored record shows today's letters and the level it kept: J30.00, NSV and OS.");
    }

    void TestOldRecordSchemaDeleted()
    {
        TemporaryDirectory directory("youmu-record-schema");
        const auto database = directory.Path() / "Result" / "plays.sqlite3";
        std::filesystem::create_directories(database.parent_path());
        // An accuracy-only database as schema 1 left it.
        const auto writeSchemaOne = [&]
        {
            sqlite3 *raw{};
            Require(sqlite3_open16(database.c_str(), &raw) == SQLITE_OK, "Schema-1 fixture opens.");
            const int status = sqlite3_exec(raw, "CREATE TABLE Plays (Id INTEGER PRIMARY KEY); PRAGMA user_version=1",
                                            nullptr, nullptr, nullptr);
            sqlite3_close_v2(raw);
            Require(status == SQLITE_OK, "Schema-1 fixture is written.");
        };
        const auto schemaOf = [](const std::filesystem::path &file)
        {
            sqlite3 *raw{};
            sqlite3_stmt *statement{};
            int version = -1;
            const bool opened = sqlite3_open16(file.c_str(), &raw) == SQLITE_OK;
            if (opened && sqlite3_prepare_v2(raw, "PRAGMA user_version", -1, &statement, nullptr) == SQLITE_OK)
            {
                if (sqlite3_step(statement) == SQLITE_ROW)
                    version = sqlite3_column_int(statement, 0);
            }
            sqlite3_finalize(statement);
            sqlite3_close_v2(raw);
            return version;
        };
        writeSchemaOne();
        const auto pattern = directory.Path() / "pattern.ymp";
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10)).empty(),
                "Opening a schema-1 database starts the records over.");
        const auto files = std::ranges::distance(std::filesystem::directory_iterator(database.parent_path()));
        Require(files == 1 && schemaOf(database) == PlayRecordStore::SchemaVersion,
                "The old database is deleted and only the new one is left in its folder.");
        PlayRecord record;
        record.patternPath = pattern;
        record.mode = "Taiko";
        record.chartVersion = record_results::TestChartVersion;
        std::filesystem::remove(database);
        writeSchemaOne();
        record_results::Saved(PlayRecordStore(database), record);
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10)).size() == 1,
                "Saving into a schema-1 database keeps only the new record.");
    }

    void TestRecordOldRulesDeleted()
    {
        TemporaryDirectory directory("youmu-record-rules");
        const auto database = directory.Path() / "plays.sqlite3";
        const auto pattern = directory.Path() / "pattern.ymp";
        std::ofstream(pattern) << "fixture";
        const auto run = RunSql;
        const auto scalar = ScalarOf;
        // The store's pattern key: the canonical path in lower case (ASCII here).
        auto key = std::filesystem::weakly_canonical(pattern).lexically_normal().generic_string();
        for (auto &ch : key)
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        // A database as schema 2 (#103) or 3 (#122) left it, with one record judged by the earlier rules.
        const auto writeOld = [&](int schema)
        {
            run(database,
                "CREATE TABLE Plays (Id INTEGER PRIMARY KEY, PlayedAt INTEGER NOT NULL, Pattern TEXT NOT NULL, Mode TEXT "
                "NOT NULL, Accuracy INTEGER NOT NULL, TotalNotes INTEGER NOT NULL, ProcessedNotes INTEGER NOT NULL, "
                "Completed INTEGER NOT NULL, Cleared INTEGER NOT NULL, PauseMenuUsed INTEGER NOT NULL, JudgeLevel REAL "
                "NOT NULL, ScrollSpeed REAL NOT NULL, ScrollUnit INTEGER NOT NULL, IgnoreScrollEffects INTEGER NOT NULL, "
                "Metronome INTEGER NOT NULL, Mirror INTEGER NOT NULL, Random INTEGER NOT NULL, RandomSeed TEXT NOT NULL, "
                "RandomProbability REAL NOT NULL, Accelerate REAL NOT NULL, PreserveMusicPitch INTEGER NOT NULL, "
                "PreserveHitSoundPitch INTEGER NOT NULL, JudgeOverride INTEGER NOT NULL, GlobalOffset INTEGER NOT NULL, "
                "Score INTEGER NOT NULL, MaximumCombo INTEGER NOT NULL, HpGauge INTEGER NOT NULL, Detail TEXT NOT NULL" +
                std::string(schema == 3 ? ", MaxStrokes INTEGER NOT NULL DEFAULT 2" : "") + ");"
                "INSERT INTO Plays (PlayedAt, Pattern, Mode, Accuracy, TotalNotes, ProcessedNotes, Completed, Cleared, "
                "PauseMenuUsed, JudgeLevel, ScrollSpeed, ScrollUnit, IgnoreScrollEffects, Metronome, Mirror, Random, "
                "RandomSeed, RandomProbability, Accelerate, PreserveMusicPitch, PreserveHitSoundPitch, JudgeOverride, "
                "GlobalOffset, Score, MaximumCombo, HpGauge, Detail) VALUES (1, '" +
                key +
                "', 'Taiko', 98000000, 10, 10, 1, 1, 0, 70, 1, 0, 0, 0, 0, 0, '0', 100, 1, 0, 1, 0, 0, 980000, 10, 0, "
                "'');"
                "PRAGMA user_version=" +
                std::to_string(schema));
        };
        const auto exists = [&](const char *name) { return std::filesystem::exists(directory.Path() / name); };
        // User decision: records made by earlier rules are all dropped and their files deleted.
        for (const int schema : {2, 3})
        {
            std::filesystem::remove(database);
            writeOld(schema);
            Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10)).empty(),
                    "A schema-2 or schema-3 database starts the records over.");
            Require(!exists("plays.v2.sqlite3") && !exists("plays.v3.sqlite3"),
                    "The old file is deleted, not kept beside the new one.");
            Require(scalar(database, "PRAGMA user_version") == PlayRecordStore::SchemaVersion,
                    "The new database starts at the current schema.");
        }
        // Files earlier builds set aside are deleted on open; names of any other form stay.
        constexpr std::array setAside{"plays.v3.sqlite3", "plays.v3 (2).sqlite3", "plays.v1.sqlite3-journal",
                                      "plays.v2 (12).sqlite3-wal", "plays.v3.sqlite3-shm"};
        constexpr std::array unrelated{"plays.backup.sqlite3", "plays.v3.sqlite3.bak", "plays.v.sqlite3",
                                       "plays.v3 (x).sqlite3", "plays.v3 ().sqlite3", "other.v3.sqlite3",
                                       "plays.v3.sqlite3-old", "plays.v3 (2)sqlite3"};
        const auto writeFiles = [&](const auto &names)
        {
            for (const auto *name : names)
                std::ofstream(directory.Path() / name) << "fixture";
        };
        writeFiles(setAside);
        writeFiles(unrelated);
        PlayRecord record;
        record.patternPath = pattern;
        record.mode = "Taiko";
        record.chartVersion = record_results::TestChartVersion;
        record_results::Saved(PlayRecordStore(database), record);
        Require(std::ranges::none_of(setAside, exists), "Every set-aside database file is deleted.");
        Require(std::ranges::all_of(unrelated, exists), "Files of any other name are left alone.");
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10)).size() == 1,
                "The current database keeps its record.");
        // A database of the schema before this one, with a record judged by its rules (a PERFECT under 100%), goes the
        // same way with everything beside the record.
        for (int schema = 4; schema < PlayRecordStore::KeptSchemaVersion; ++schema)
        {
            run(database, "PRAGMA user_version=" + std::to_string(schema));
            std::ofstream(directory.Path() / "plays.sqlite3-journal") << "";
            Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10)).empty() &&
                        scalar(database, "PRAGMA user_version") == PlayRecordStore::SchemaVersion,
                    "A database of any earlier schema starts the records over.");
            for (const auto *table : {"Plays", "PlayModeOptions", "PlayJudgements", "Replays", "PatternVersions"})
                Require(scalar(database, ("SELECT COUNT(*) FROM " + std::string(table)).c_str()) == 0,
                        "Nothing of an earlier database is left.");
            record_results::Saved(PlayRecordStore(database), record);
            Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10)).size() == 1,
                    "The new database takes new records, and opening it again keeps them.");
        }
        // Another program holds an earlier database open: it cannot be deleted, which is reported, and stays.
        run(database, "PRAGMA user_version=" + std::to_string(PlayRecordStore::KeptSchemaVersion - 1));
        {
            sqlite3 *held{};
            Require(sqlite3_open16(database.c_str(), &held) == SQLITE_OK &&
                        sqlite3_exec(held, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK,
                    "Another connection holds the database.");
            const auto refused = PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10);
            Require(!record_results::RecordProblem(refused).empty(), "A database that cannot be deleted is reported.");
            sqlite3_close_v2(held);
        }
        Require(scalar(database, "SELECT COUNT(*) FROM Plays") == 1, "It stays as it was.");
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10)).empty(),
                "The next open deletes it.");
        // A newer schema than this build knows is reported and left alone, with the files beside it.
        std::filesystem::remove(database);
        writeFiles(setAside);
        run(database, "CREATE TABLE Plays (Id INTEGER PRIMARY KEY); PRAGMA user_version=" +
                          std::to_string(PlayRecordStore::SchemaVersion + 1));
        const auto newer = PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10);
        Require(record_results::RecordProblem(newer) ==
                        "Unsupported local record database version. Existing records were preserved." &&
                    scalar(database, "PRAGMA user_version") == PlayRecordStore::SchemaVersion + 1,
                "A newer database reports the error and stays as it was.");
        Require(std::ranges::all_of(setAside, exists), "A newer database leaves the files beside it too.");
    }

    // Mode options live in their own table: they round-trip and can be queried; deleting a record removes its option
    // rows; values outside the mode's range are refused when saved and reported when read.
    void TestRecordModeOptions()
    {
        TemporaryDirectory directory("youmu-record-mode-options");
        const auto pattern = directory.Path() / "pattern.ymp";
        std::ofstream(pattern) << "fixture";
        const auto run = RunSql;
        const auto scalar = ScalarOf;
        const auto strokesOf = [](const PlayRecord &record) { return TaikoMaxStrokes(record.options); };

        // The options round-trip; a missing one is saved at its default.
        const auto database = directory.Path() / "fresh" / "plays.sqlite3";
        PlayRecord record;
        record.patternPath = pattern;
        record.mode = "Taiko";
        record.chartVersion = record_results::TestChartVersion;
        SetTaikoMaxStrokes(record.options, 4);
        record_results::Saved(PlayRecordStore(database), record);
        record.options.modeOptions = {};
        record_results::Saved(PlayRecordStore(database), record);
        auto saved = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10));
        ModeOptionValues four;
        four.Set("maxStrokes", 4);
        Require(scalar(database, "PRAGMA user_version") == PlayRecordStore::SchemaVersion,
                "A new database starts at the current schema.");
        Require(saved.size() == 2 && saved[1].options.modeOptions == four && strokesOf(saved[0]) == 2,
                "Mode options round-trip; a record without one keeps the default it played with.");
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "maxstrokes = 2", 0, 10)).size() == 1,
                "The default is stored, so it can be queried.");
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "MaxStrokes >= 1 AND maxStrokes != 4", 0, 10)).size() ==
                    1,
                "Mode option fields compare like numbers, in any case.");
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "NOT (maxstrokes < 3) OR Mirror = true", 0, 10)).size() ==
                    1,
                "Mode option fields combine with NOT, OR and the fixed fields.");

        // Deleting a record takes its option rows with it, and only its own.
        Require(record_results::Deleted(PlayRecordStore(database).Delete(saved[1].id)), "The four-stroke record is deleted.");
        Require(scalar(database, "SELECT COUNT(*) FROM PlayModeOptions") == 1 &&
                    scalar(database, ("SELECT COUNT(*) FROM PlayModeOptions WHERE PlayId = " +
                                      std::to_string(saved[1].id)).c_str()) == 0,
                "Deleting a record removes its option rows and keeps the others.");
        record_results::Saved(PlayRecordStore(database), record);
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "maxstrokes = 4", 0, 10)).empty(),
                "A later record never inherits a deleted record's options.");

        // Values outside the mode's range are refused on save, and a damaged stored value is reported.
        for (const int outside : {0, 5})
        {
            auto invalid = record;
            SetTaikoMaxStrokes(invalid.options, outside);
            Require(record_results::RecordProblem(PlayRecordStore(database).Save(invalid)) ==
                        "Invalid play options: max strokes 1..4 required.",
                    "A record with max strokes outside 1..4 is not saved.");
        }
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10)).size() == 2,
                "Refused records leave the stored ones as they were.");
        Require(!PlayRecordStore::ValidateQuery("maxstrokes = 2", "Taiko") &&
                    PlayRecordStore::ValidateQuery("maxstrokes = 2").has_value() &&
                    PlayRecordStore::ValidateQuery("maxstrokes = two", "Taiko").has_value(),
                "Mode option fields belong to the queried mode and take numbers.");
        run(database, "UPDATE PlayModeOptions SET Value = 9");
        const auto damaged = PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10);
        Require(record_results::RecordProblem(damaged) == "Invalid stored mode option. Records were preserved." &&
                    scalar(database, "SELECT COUNT(*) FROM Plays") == 2,
                "A stored value outside the range is reported and the records are kept.");
        // A good database reads again after the failure.
        run(database, "UPDATE PlayModeOptions SET Value = 2");
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10)).size() == 2,
                "Records read again once the stored value is in range.");
    }

    namespace
    {
        // A detail of today as a build before the gauges had kinds wrote it (versions 2 and 3): its version, and each
        // gauge with its clear line instead of its kind.
        [[nodiscard]] std::string AsOlderDetail(std::string detail, const int version)
        {
            constexpr std::string_view Header = "taiko-result 4", Gauges = "\ngauges ";
            detail.replace(detail.find(Header), Header.size(), "taiko-result " + std::to_string(version));
            const auto line = detail.find(Gauges) + 1, end = detail.find('\n', line);
            std::istringstream words(detail.substr(line, end - line));
            std::string word, kind, percent, applicable, passed, older;
            std::size_t count = 0;
            words >> word >> count;
            older = word + " " + std::to_string(count);
            for (std::size_t gauge = 0; gauge < count; ++gauge)
            {
                words >> kind >> percent >> applicable >> passed;
                older += " " + percent + " " + applicable + " " + passed + " 60";
            }
            return detail.replace(line, end - line, older);
        }
    } // namespace

    void TestRecordResultDetail()
    {
        TemporaryDirectory directory("youmu-record-detail");
        const auto database = directory.Path() / "plays.sqlite3";
        const auto pattern = directory.Path() / "pattern.ymp";
        std::ofstream(pattern) << "fixture";
        TaikoPlayResult result;
        auto &s = result.summary;
        s.patternPath = pattern;
        s.chartVersion = record_results::TestChartVersion;
        s.patternName = "Oni";
        s.accuracy = AccuracyScore::FromUnits(97'531'400);
        s.score = 97'531'400;
        s.totalNotes = 400;
        s.processedNotes = 398;
        s.unprocessedNotes = 2;
        s.maximumCombo = 175;
        s.endReason = PlayEndReason::Completed;
        s.initialTime = RhythmTime{-2'000'000};
        s.endTime = RhythmTime{112'345'678};
        s.judgementLevel = 70;
        s.playOptions.mirror = true;
        s.playOptions.accelerate = 1.25;
        s.controls = {{PlayControlType::Pause, RhythmTime{5'000}, RhythmTime{5'000}, 3, true},
                      {PlayControlType::Resume, RhythmTime{5'000}, RhythmTime{4'000}, 3, false},
                      {PlayControlType::Skip, RhythmTime{-1'000'000}, RhythmTime{8'000'000}, 3, false}};
        s.hpGauges = {{HpGaugeKind::Normal, 83.25, true, true}};
        s.judgedHpGauge = HpGaugeKind::Normal;
        s.hpHistory = std::vector<HpHistoryPoint>{{RhythmTime{0}, 0.0}, {RhythmTime{1'500'000}, 12.5}};
        result.judgements = {302, 62, 30, 2, 0, 6};
        result.okCount = 12;
        result.poorCount = 1;
        result.acceptedTicks = 64;
        result.missedTicks = 3;
        result.groups[0] = {300, 300, AccuracyScore::FromUnits(97'260'000), 291};
        result.groups[2] = {10, 8, AccuracyScore::FromUnits(100'000'000), 8};
        result.timingErrors = {{7, 0, RhythmTime{1'002'000}, RhythmDuration{-4'321}, JudgementGrade::Perfect,
                                AccuracyScore::FromUnits(99'000'000)},
                               {std::numeric_limits<NoteId>::max(), 2, RhythmTime{2'000'000}, RhythmDuration{58'000},
                                JudgementGrade::Bad, AccuracyScore{}}};
        result.meanErrorMilliseconds = 0.58;
        result.varianceMillisecondsSquared = 149.3;
        result.standardDeviationMilliseconds.reset();

        auto record = PlayRecord::From(result);
        Require(record.score == 97'531'400 && record.maximumCombo == 175 && !record.detail.empty(),
                "A record carries the score, the maximum combo and the mode's detail.");
        record_results::Saved(PlayRecordStore(database), record);
        const auto stored = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10));
        Require(stored.size() == 1, "The record is stored once.");
        Require(stored[0].score == 97'531'400 && stored[0].maximumCombo == 175,
                "Queries return the score and the maximum combo.");
        Require(stored[0].detail.empty(), "Queries leave the detail for the one record that needs it.");
        auto loaded = stored[0];
        loaded.detail = record_results::Detail(PlayRecordStore(database).LoadDetail(loaded.id));
        Require(loaded.detail == record.detail && record_results::Detail(PlayRecordStore(database).LoadDetail(loaded.id + 1)).empty(),
                "The detail reads back byte for byte; a missing record has none.");
        const auto restored = loaded.LoadKeptResult();
        const auto *taiko = dynamic_cast<const TaikoPlayResult *>(restored.result.get());
        Require(taiko != nullptr, "A Taiko record restores a Taiko result.");
        const auto &r = taiko->summary;
        Require(r.accuracy.Units() == 97'531'400 && r.score == 97'531'400, "Accuracy and score survive the record.");
        Require(r.maximumCombo == 175 && r.totalNotes == 400, "Maximum combo and note total survive the record.");
        Require(r.processedNotes == 398 && r.unprocessedNotes == 2, "Processed counts survive the record.");
        Require(r.endReason == PlayEndReason::Completed && r.judgementLevel == JudgeLevel{70},
                "End reason and JudgeLevel survive the record.");
        Require(r.initialTime == s.initialTime && r.endTime == s.endTime, "Start and end times survive the record.");
        Require(r.playOptions.mirror && r.playOptions.accelerate == 1.25, "Play options survive the record.");
        Require(r.controls.size() == 3 && r.controls[1].to == RhythmTime{4'000}, "Control markers survive the record.");
        Require(r.controls[2].type == PlayControlType::Skip && r.controls[2].to == RhythmTime{8'000'000},
                "A Skip marker survives the record.");
        // Details are written as version 4. A version 2 detail (before Skip) still reads; one that names a Skip control
        // is refused, as an older build refuses version 3 by its version.
        Require(record.detail.starts_with("taiko-result 4"), "Result details are written as version 4.");
        // A version 3 detail (before the gauges had kinds) reads as the one gauge of that time.
        const auto version3Load = LoadTaikoResultDetail(s, AsOlderDetail(record.detail, 3));
        const auto *version3 = std::get_if<std::unique_ptr<TaikoPlayResult>>(&version3Load);
        Require(version3 != nullptr && (*version3)->summary.hpGauges.size() == 1, "A version 3 detail still reads.");
        const HpGaugeState &oldGauge = (*version3)->summary.hpGauges.front();
        Require(oldGauge.kind == HpGaugeKind::Legacy && oldGauge.percent == 83.25 && oldGauge.passed,
                "Its gauge is the old one, with the HP and the clear it had.");
        Require((*version3)->summary.hpHistory->size() == 2 && (*version3)->summary.IsCleared() == s.IsCleared(),
                "Its curve and its clear are kept.");
        const auto version2 = AsOlderDetail(record.detail, 2);
        const auto skipInVersion2 = LoadTaikoResultDetail(s, version2);
        Require(std::holds_alternative<std::string>(skipInVersion2) &&
                    std::get<std::string>(skipInVersion2) == "Damaged result detail.",
                "A version 2 detail cannot name a Skip control.");
        auto withoutSkip = result;
        withoutSkip.summary.controls.pop_back();
        const auto version2WithoutSkip = AsOlderDetail(SaveTaikoResultDetail(withoutSkip), 2);
        const auto oldLoad = LoadTaikoResultDetail(withoutSkip.summary, version2WithoutSkip);
        const auto *old = std::get_if<std::unique_ptr<TaikoPlayResult>>(&oldLoad);
        Require(old != nullptr && (*old)->summary.controls.size() == 2, "A version 2 detail still reads.");
        Require(r.controls[0].pauseMenuShown && r.controls[0].inputIndex == 3, "Control marker fields survive the record.");
        Require(r.hpGauges.size() == 1 && r.hpGauges[0].percent == 83.25 && r.hpGauges[0].kind == HpGaugeKind::Normal,
                "HP gauges survive the record with their kind.");
        Require(stored[0].judgedGauge == HpGaugeKind::Normal, "The record keeps the gauge that decided it.");
        Require(r.hpGauges[0].passed && r.hpHistory.has_value(), "The gauge clear and the HP curve survive the record.");
        Require(r.hpHistory->size() == 2 && r.hpHistory->back().percent == 12.5, "HP curve points survive the record.");
        Require(taiko->judgements == result.judgements && taiko->okCount == 12, "Judgement counts survive the record.");
        // The record list's counts: a damaged detail only loses them; the same record with its detail shows them again.
        auto damaged = loaded;
        damaged.detail.resize(damaged.detail.size() / 2);
        Require(!damaged.LoadKeptResult().problem.empty() && RecordJudgementCounts(damaged).empty(),
                "A damaged detail says why when loaded and has no counts to show.");
        const auto counts = RecordJudgementCounts(loaded);
        const auto expected = taiko->JudgementCounts();
        Require(!counts.empty() && counts.size() == expected.size() && counts.front().count == expected.front().count,
                "After a damaged detail, the record with its detail shows its counts.");
        Require(taiko->poorCount == 1, "The POOR count survives the record.");
        Require(taiko->acceptedTicks == 64 && taiko->missedTicks == 3, "Tick counts survive the record.");
        Require(taiko->groups[0].accuracy.Units() == 97'260'000 && taiko->groups[2].processed == 8,
                "Group accuracies survive the record.");
        Require(taiko->groups[1].total == 0, "An empty group stays empty.");
        Require(taiko->groups[0].succeeded == 291u && taiko->groups[2].succeeded == 8u,
                "Combo-counted notes per group survive the record.");
        Require(taiko->timingErrors.size() == 2 && taiko->timingErrors[0].error == RhythmDuration{-4'321},
                "Timing samples survive the record.");
        Require(taiko->timingErrors[1].noteId == std::numeric_limits<NoteId>::max() &&
                    taiko->timingErrors[1].grade == JudgementGrade::Bad,
                "Timing sample ids and grades survive the record.");
        Require(taiko->meanErrorMilliseconds == 0.58 && taiko->varianceMillisecondsSquared == 149.3,
                "Timing statistics survive exactly.");
        Require(!taiko->standardDeviationMilliseconds, "An absent timing statistic stays absent.");
        Require(r.IsCleared() == s.IsCleared(), "The clear follows from the restored HP and controls.");

        const auto rejects = [&](std::string detail)
        {
            auto damaged = loaded;
            damaged.detail = std::move(detail);
            // No detail restores nothing; a damaged one gives its problem.
            const auto refused = damaged.LoadKeptResult();
            return !refused.Succeeded() && (damaged.detail.empty() || !refused.problem.empty());
        };
        auto badGrade = record.detail;
        badGrade.replace(badGrade.find(" 4 0\n"), 5, " 9 0\n");
        Require(rejects("") && rejects(record.detail.substr(0, record.detail.size() / 2)),
                "A missing or cut detail is rejected.");
        Require(rejects(record.detail + "1") && rejects("taiko-result 5\n"), "A padded or newer detail is rejected.");
        // Version 1 details lived only in record databases before schema 4, which are set aside unread.
        auto first = record.detail;
        first.replace(first.find("taiko-result 4"), 14, "taiko-result 1");
        Require(rejects(first), "A version 1 detail is no longer read.");
        Require(rejects(badGrade), "An out-of-range value is rejected.");
    }

    namespace
    {
        // The tables of schema 9 as that build made them: Plays without the gauge that decided a play.
        constexpr const char *SchemaNine =
            "CREATE TABLE Plays (Id INTEGER PRIMARY KEY, PlayedAt INTEGER NOT NULL, Pattern TEXT NOT NULL, "
            "Mode TEXT NOT NULL, Accuracy INTEGER NOT NULL, TotalNotes INTEGER NOT NULL, ProcessedNotes INTEGER NOT NULL, "
            "Completed INTEGER NOT NULL, Cleared INTEGER NOT NULL, PauseMenuUsed INTEGER NOT NULL, JudgeLevel REAL NOT "
            "NULL, ScrollSpeed REAL NOT NULL, ScrollUnit INTEGER NOT NULL, IgnoreScrollEffects INTEGER NOT NULL, Metronome "
            "INTEGER NOT NULL, Mirror INTEGER NOT NULL, Random INTEGER NOT NULL, RandomSeed TEXT NOT NULL, "
            "RandomProbability REAL NOT NULL, Accelerate REAL NOT NULL, PreserveMusicPitch INTEGER NOT NULL, "
            "PreserveHitSoundPitch INTEGER NOT NULL, JudgeOverride INTEGER NOT NULL, GlobalOffset INTEGER NOT NULL, "
            "Score INTEGER NOT NULL, MaximumCombo INTEGER NOT NULL, HpGauge INTEGER NOT NULL, Detail TEXT NOT NULL, "
            "ChartVersion TEXT NOT NULL);"
            "CREATE TABLE PlayModeOptions (PlayId INTEGER NOT NULL REFERENCES Plays(Id) ON DELETE CASCADE, "
            "Key TEXT NOT NULL, Value INTEGER NOT NULL, PRIMARY KEY(PlayId, Key));"
            "CREATE TABLE Replays (PlayId INTEGER PRIMARY KEY REFERENCES Plays(Id) ON DELETE CASCADE, "
            "ChartHash TEXT NOT NULL, Data BLOB NOT NULL);"
            "CREATE TABLE PlayJudgements (PlayId INTEGER NOT NULL REFERENCES Plays(Id) ON DELETE CASCADE, "
            "Position INTEGER NOT NULL, Key TEXT NOT NULL, Count INTEGER NOT NULL, PRIMARY KEY(PlayId, Position));"
            "CREATE TABLE PatternVersions (Pattern TEXT PRIMARY KEY, CurrentVersion TEXT NOT NULL, PreviousVersion TEXT);"
            "CREATE INDEX PlayVersions ON Plays(Pattern, ChartVersion);"
            "CREATE VIEW VisiblePlays AS SELECT Plays.* FROM Plays JOIN PatternVersions ON "
            "PatternVersions.Pattern = Plays.Pattern AND PatternVersions.CurrentVersion = Plays.ChartVersion;";
        constexpr const char *PlayColumnsOfNine =
            "Id, PlayedAt, Pattern, Mode, Accuracy, TotalNotes, ProcessedNotes, Completed, Cleared, PauseMenuUsed, "
            "JudgeLevel, ScrollSpeed, ScrollUnit, IgnoreScrollEffects, Metronome, Mirror, Random, RandomSeed, "
            "RandomProbability, Accelerate, PreserveMusicPitch, PreserveHitSoundPitch, JudgeOverride, GlobalOffset, Score, "
            "MaximumCombo, HpGauge, Detail, ChartVersion";
        constexpr std::array<const char *, 4> TablesBesidePlays{"PlayModeOptions", "PlayJudgements", "Replays",
                                                                "PatternVersions"};

        // Every row of a table in rowid order, each value as its bytes in hexadecimal.
        [[nodiscard]] std::string RowsOf(const std::filesystem::path &file, const std::string &table, const std::string &columns)
        {
            sqlite3 *raw{};
            sqlite3_stmt *statement{};
            std::string rows;
            Require(sqlite3_open16(file.c_str(), &raw) == SQLITE_OK, "The record database opens.");
            const std::string sql = "SELECT " + columns + " FROM " + table + " ORDER BY rowid";
            const bool prepared = sqlite3_prepare_v2(raw, sql.c_str(), -1, &statement, nullptr) == SQLITE_OK;
            while (prepared && sqlite3_step(statement) == SQLITE_ROW)
            {
                for (int column = 0; column < sqlite3_column_count(statement); ++column)
                {
                    const auto *bytes = static_cast<const unsigned char *>(sqlite3_column_blob(statement, column));
                    const int size = sqlite3_column_bytes(statement, column);
                    rows += std::to_string(sqlite3_column_type(statement, column)) + ":";
                    for (int at = 0; at < size; ++at)
                        rows += std::format("{:02x}", bytes[at]);
                    rows += '|';
                }
                rows += '\n';
            }
            sqlite3_finalize(statement);
            sqlite3_close_v2(raw);
            Require(prepared, "The table reads: " + table);
            return rows;
        }
        // Everything a schema 9 database holds.
        [[nodiscard]] std::vector<std::string> ContentOfNine(const std::filesystem::path &file)
        {
            std::vector<std::string> content{RowsOf(file, "Plays", PlayColumnsOfNine)};
            for (const char *table : TablesBesidePlays)
                content.push_back(RowsOf(file, table, "*"));
            return content;
        }
        // Opens a schema 9 database with the store, twice, and requires every row and every result detail as it was.
        void RequireUpgradeKeepsEverything(const std::filesystem::path &database, const std::string &name)
        {
            Require(ScalarOf(database, "PRAGMA user_version") == PlayRecordStore::KeptSchemaVersion,
                    name + ": the fixture is a schema 9 database.");
            const auto before = ContentOfNine(database);
            const auto plays = ScalarOf(database, "SELECT COUNT(*) FROM Plays");
            for (int open = 0; open < 2; ++open)
            {
                const auto read = PlayRecordStore(database).Query(record_results::Chart(database.parent_path() / "no such pattern.ymp"), "Taiko", "", 0, 10);
                Require(record_results::RecordProblem(read).empty(), name + ": the database opens: " + record_results::RecordProblem(read));
                Require(ScalarOf(database, "PRAGMA user_version") == PlayRecordStore::SchemaVersion,
                        name + ": it is brought to today's schema.");
                Require(ContentOfNine(database) == before && ScalarOf(database, "SELECT COUNT(*) FROM Plays") == plays,
                        name + ": every row and every result detail is as it was.");
                Require(ScalarOf(database, "SELECT COUNT(*) FROM Plays WHERE JudgedHpGauge<>0") == 0 &&
                            ScalarOf(database, "SELECT COUNT(*) FROM VisiblePlays WHERE JudgedHpGauge=0") ==
                                ScalarOf(database, "SELECT COUNT(*) FROM VisiblePlays"),
                        name + ": the old plays have the old gauge, also through the view.");
            }
        }
    } // namespace

    namespace
    {
        // The first column of every row of a query, as text.
        [[nodiscard]] std::vector<std::string> TextsOf(const std::filesystem::path &file, const char *sql)
        {
            sqlite3 *raw{};
            sqlite3_stmt *statement{};
            std::vector<std::string> texts;
            const bool opened = sqlite3_open16(file.c_str(), &raw) == SQLITE_OK;
            if (opened && sqlite3_prepare_v2(raw, sql, -1, &statement, nullptr) == SQLITE_OK)
                while (sqlite3_step(statement) == SQLITE_ROW)
                    texts.emplace_back(reinterpret_cast<const char *>(sqlite3_column_text(statement, 0)));
            sqlite3_finalize(statement);
            sqlite3_close_v2(raw);
            return texts;
        }
        // For the plays of a real database whose charts are still on this computer: the old replay must pass its check
        // with the HP its record kept, and judged again with Floating it tells what each of today's gauges gives.
        void ReportOldPlaysOnTodaysGauges(const std::filesystem::path &database)
        {
            const PlayRecordStore store(database);
            // The version (64 digits), then the path.
            for (const std::string &chart : TextsOf(database, "SELECT DISTINCT ChartVersion || Pattern FROM VisiblePlays ORDER BY Pattern"))
            {
                const auto pattern = std::u8string(chart.begin() + 64, chart.end());
                for (PlayRecord record : record_results::Records(store.Query(record_results::Chart(pattern, chart.substr(0, 64)), "Taiko", "", 0, 100)))
                {
                    const auto replay = record_results::Replay(store.LoadReplay(record.id));
                    record.detail = record_results::Detail(store.LoadDetail(record.id));
                    const std::string name = record.patternPath.filename().string() + " #" + std::to_string(record.id);
                    if (!replay || record.pauseMenuUsed || !record.completed)
                        continue;
                    const auto problem = CheckRecordReplay(record, *replay);
                    if (problem == ReplayProblem::ChartChanged || problem == ReplayProblem::ChartNotOpened)
                    {
                        std::cout << name << ": its chart is not here as it was played.\n";
                        continue;
                    }
                    Require(!problem, name + ": an old play's replay must still pass its check.");
                    auto options = record.options;
                    options.hpGauge = HpGaugeKind::Floating;
                    const auto mode = TryCreatePlayGameMode(record.mode, {record.globalOffset, {}, options});
                    const auto loaded = mode->LoadSession(record.patternPath);
                    const auto decoded = DecodeReplay(replay->data);
                    const auto recorded = record.LoadKeptResult();
                    Require(loaded.Succeeded() && std::holds_alternative<AttemptReplay>(decoded) && recorded.Succeeded(),
                            name + ": the play is judged again.");
                    const auto run = RunReplay(*loaded.session, std::get<AttemptReplay>(decoded), recorded.result->Summary());
                    const auto &summary = std::get<ReplayRun>(run).result->Summary();
                    std::string line = std::format("{}: accuracy {:.2f}%, old gauge {:.1f}% {}", name,
                                                   record.accuracy.Units() / 1'000'000.0,
                                                   recorded.result->Summary().JudgedHp()->percent, record.cleared ? "cleared" : "failed");
                    for (const HpGaugeState &gauge : summary.hpGauges)
                        line += std::format(" | {} {:.1f}% {}", FindHpGauge(gauge.kind)->name, gauge.percent, gauge.passed ? "O" : "X");
                    line += std::format(" | result: {}{}", FindHpGauge(summary.JudgedHp()->kind)->name, summary.IsCleared() ? "" : " failed");
                    std::cout << line << '\n';
                }
            }
        }
    } // namespace

    // A schema 9 database is brought to schema 10 with every record kept (the gauge that decided a play is new).
    void TestRecordSchemaUpgrade()
    {
        TemporaryDirectory directory("youmu-record-upgrade");
        const auto made = directory.Path() / "made.sqlite3", database = directory.Path() / "plays.sqlite3";
        const auto kept = directory.Path() / "nine.sqlite3";
        const auto pattern = directory.Path() / "pattern.ymp";
        std::ofstream(pattern) << "fixture";
        // Three plays of today, then the same rows as a schema 9 database held them: the old gauge, version 3 details.
        TaikoPlayResult result;
        auto &s = result.summary;
        s.patternPath = pattern;
        s.chartVersion = record_results::TestChartVersion;
        s.totalNotes = s.processedNotes = 400;
        s.maximumCombo = 175;
        s.judgementLevel = 70;
        s.endReason = PlayEndReason::Completed;
        s.hpHistory = std::vector<HpHistoryPoint>{{RhythmTime{0}, 30.0}, {RhythmTime{1'500'000}, 61.5}};
        result.judgements = {302, 62, 30, 2, 0, 4};
        const std::array<std::pair<double, bool>, 3> plays{{{83.25, true}, {41.0, false}, {12.5, false}}};
        for (const auto [percent, passed] : plays)
        {
            s.accuracy = AccuracyScore::FromUnits(static_cast<std::uint32_t>(percent * 1'000'000));
            s.score = s.accuracy.Units();
            s.hpGauges = {{HpGaugeKind::Normal, percent, true, passed}};
            s.judgedHpGauge = HpGaugeKind::Normal;
            record_results::Saved(PlayRecordStore(made), PlayRecord::From(result));
        }
        RunSql(database, SchemaNine);
        RunSql(database, "ATTACH '" + made.string() + "' AS made; INSERT INTO Plays SELECT " + std::string(PlayColumnsOfNine) +
                             " FROM made.Plays; INSERT INTO PlayModeOptions SELECT * FROM made.PlayModeOptions;"
                             "INSERT INTO PlayJudgements SELECT * FROM made.PlayJudgements;"
                             "INSERT INTO Replays SELECT * FROM made.Replays;"
                             "INSERT INTO PatternVersions SELECT * FROM made.PatternVersions; DETACH made;"
                             "UPDATE Plays SET HpGauge=0; PRAGMA user_version=9");
        for (std::int64_t id = 1; id <= 3; ++id)
        {
            const std::string detail = record_results::Detail(PlayRecordStore(made).LoadDetail(id));
            RunSql(database, "UPDATE Plays SET Detail='" + AsOlderDetail(detail, 3) + "' WHERE Id=" + std::to_string(id));
        }
        std::filesystem::copy_file(database, kept);

        RequireUpgradeKeepsEverything(database, "fixture");
        const auto records = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10));
        Require(records.size() == 3, "The three old plays are read.");
        for (const PlayRecord &record : records)
            Require(record.judgedGauge == HpGaugeKind::Legacy && record.options.hpGauge == HpGaugeKind::Legacy,
                    "An old play has the old gauge as its option and as the one that decided it.");
        Require(records[0].cleared && !records[1].cleared && !records[2].cleared, "Each keeps the clear it was saved with.");
        auto old = records[0];
        old.detail = record_results::Detail(PlayRecordStore(database).LoadDetail(old.id));
        const auto restored = old.LoadKeptResult();
        Require(restored.Succeeded() && restored.result->Summary().IsCleared(), "Its result screen is made again from the old detail.");
        const HpGaugeState &oldGauge = *restored.result->Summary().JudgedHp();
        Require(oldGauge.kind == HpGaugeKind::Legacy && oldGauge.percent == 83.25, "With the old gauge and the HP it had.");
        // A play of today beside them keeps its own gauge; the old rows stay as they were.
        const auto before = RowsOf(database, "Plays", PlayColumnsOfNine);
        s.hpGauges = {{HpGaugeKind::Lunatic, 0.0, true, false}, {HpGaugeKind::Hard, 37.0, true, true},
                      {HpGaugeKind::Normal, 80.0, true, true}, {HpGaugeKind::Easy, 100.0, true, true}};
        s.judgedHpGauge = HpGaugeKind::Hard;
        s.playOptions.hpGauge = HpGaugeKind::Floating;
        const auto added = record_results::Saved(PlayRecordStore(database), PlayRecord::From(result));
        Require(ScalarOf(database, ("SELECT JudgedHpGauge FROM Plays WHERE Id=" + std::to_string(added)).c_str()) ==
                        static_cast<int>(HpGaugeKind::Hard) &&
                    ScalarOf(database, ("SELECT HpGauge FROM Plays WHERE Id=" + std::to_string(added)).c_str()) ==
                        static_cast<int>(HpGaugeKind::Floating),
                "A Floating play is saved with the highest gauge that passed.");
        Require(RowsOf(database, "Plays", PlayColumnsOfNine).starts_with(before), "The old rows are not touched by a new one.");
        const auto withNew = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10));
        Require(std::ranges::count(withNew, HpGaugeKind::Hard, &PlayRecord::judgedGauge) == 1 &&
                    std::ranges::count(withNew, HpGaugeKind::Legacy, &PlayRecord::judgedGauge) == 3,
                "Old and new plays are read together.");

        // Another program holds the database while it should be upgraded: nothing changes, and it is reported.
        const auto fresh = [&](const char *name) {
            const auto copy = directory.Path() / name;
            std::filesystem::copy_file(kept, copy);
            return copy;
        };
        const auto nine = ContentOfNine(kept);
        {
            const auto held = fresh("held.sqlite3");
            sqlite3 *other{};
            Require(sqlite3_open16(held.c_str(), &other) == SQLITE_OK &&
                        sqlite3_exec(other, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK,
                    "Another connection holds the database.");
            const auto refused = PlayRecordStore(held).Query(record_results::Chart(pattern), "Taiko", "", 0, 10);
            Require(!record_results::RecordProblem(refused).empty(), "An upgrade that cannot start is reported.");
            sqlite3_close_v2(other);
            Require(ScalarOf(held, "PRAGMA user_version") == PlayRecordStore::KeptSchemaVersion && ContentOfNine(held) == nine,
                    "The database is still schema 9 with every record.");
            RequireUpgradeKeepsEverything(held, "after another program let go");
        }
        {
            // An upgrade that stopped before its commit (the program ended there) left nothing behind.
            const auto stopped = fresh("stopped.sqlite3");
            sqlite3 *other{};
            Require(sqlite3_open16(stopped.c_str(), &other) == SQLITE_OK &&
                        sqlite3_exec(other,
                                     "BEGIN IMMEDIATE; ALTER TABLE Plays ADD COLUMN JudgedHpGauge INTEGER NOT NULL DEFAULT 0;"
                                     "PRAGMA user_version=10",
                                     nullptr, nullptr, nullptr) == SQLITE_OK,
                    "The upgrade's steps run without a commit.");
            sqlite3_close_v2(other);
            RequireUpgradeKeepsEverything(stopped, "after an upgrade that stopped half way");
        }
        {
            // A step that fails (here the column is there already) changes nothing and deletes nothing.
            const auto failing = fresh("failing.sqlite3");
            RunSql(failing, "ALTER TABLE Plays ADD COLUMN JudgedHpGauge INTEGER NOT NULL DEFAULT 0");
            const auto refused = PlayRecordStore(failing).Query(record_results::Chart(pattern), "Taiko", "", 0, 10);
            Require(!record_results::RecordProblem(refused).empty(), "An upgrade whose step fails is reported.");
            Require(ScalarOf(failing, "PRAGMA user_version") == PlayRecordStore::KeptSchemaVersion && ContentOfNine(failing) == nine,
                    "The database is still schema 9 with every record.");
        }
        // A copy of a real schema 9 database, when one is named: YOUMU_TEST_RECORDS_COPY. The copy is copied again, so
        // the named file is only read.
        char *named = nullptr;
        std::size_t length = 0;
        if (_dupenv_s(&named, &length, "YOUMU_TEST_RECORDS_COPY") == 0 && named != nullptr)
        {
            const auto real = directory.Path() / "real.sqlite3";
            std::filesystem::copy_file(named, real);
            std::free(named);
            const auto count = ScalarOf(real, "SELECT COUNT(*) FROM Plays");
            RequireUpgradeKeepsEverything(real, "the named copy");
            std::cout << "Record schema upgrade: " << count << " plays of the named copy kept.\n";
            ReportOldPlaysOnTodaysGauges(real);
        }
    }

    namespace
    {
        // A finished Taiko play of `notes` notes, each with a timing sample: its detail is as long as a real play's.
        TaikoPlayResult LongPlay(const std::filesystem::path &pattern, const std::size_t notes)
        {
            TaikoPlayResult result;
            auto &s = result.summary;
            s.patternPath = pattern;
            s.chartVersion = record_results::TestChartVersion;
            s.patternName = "Oni";
            s.accuracy = AccuracyScore::FromUnits(97'000'000);
            s.score = 97'000'000;
            s.totalNotes = notes;
            s.processedNotes = notes;
            s.maximumCombo = notes;
            s.endReason = PlayEndReason::Completed;
            s.endTime = RhythmTime{600'000'000};
            s.judgementLevel = 70;
            result.judgements = {notes - 100, 60, 20, 10, 4, 6};
            result.okCount = 3;
            result.poorCount = 2;
            for (std::size_t note = 0; note < notes; ++note)
                result.timingErrors.push_back({static_cast<NoteId>(note), 0, RhythmTime{static_cast<std::int64_t>(note) * 20'000},
                                               RhythmDuration{static_cast<std::int64_t>(note % 41) * 1'000 - 20'000},
                                               JudgementGrade::Perfect, AccuracyScore::FromUnits(100'000'000)});
            return result;
        }
        // The counts a record's detail gives (what the list read before they were kept apart), as the store keeps them.
        std::vector<RecordJudgement> CountsFromDetail(const PlayRecord &record)
        {
            std::vector<RecordJudgement> judgements;
            for (const auto &count : RecordJudgementCounts(record))
                judgements.push_back({std::string(count.key), count.count});
            return judgements;
        }
    } // namespace

    // Song select reads a page of a chart's records (one row more tells whether a next page exists) with each row's
    // judgement counts for its tooltip, without the details. Timed and printed against reading every shown row's
    // detail for its counts, on details as long as a 28,000-note play's.
    void TestRecordPageReads()
    {
        TemporaryDirectory directory("youmu-record-page");
        const auto database = directory.Path() / "plays.sqlite3";
        const auto pattern = directory.Path() / "pattern.ymp";
        std::ofstream(pattern) << "fixture";
        constexpr std::size_t Notes = 28'000, Shown = 6;
        const PlayRecordStore store(database);
        auto record = PlayRecord::From(LongPlay(pattern, Notes));
        for (std::size_t play = 0; play <= Shown; ++play)
            record_results::Saved(store, record);
        const auto expected = CountsFromDetail(record);
        Require(!expected.empty() && record.judgements == expected, "A saved play keeps the counts its detail gives.");
        constexpr int Pages = 20;
        const auto detailBegin = std::chrono::steady_clock::now();
        for (int page = 0; page < Pages; ++page)
        {
            auto rows = record_results::Records(store.Query(record_results::Chart(pattern), "Taiko", "", 0, Shown + 1));
            for (std::size_t row = 0; row < Shown; ++row)
            {
                rows[row].detail = record_results::Detail(store.LoadDetail(rows[row].id));
                Require(CountsFromDetail(rows[row]) == expected, "Every row's detail gives its counts.");
            }
        }
        const std::chrono::duration<double, std::milli> fromDetails = std::chrono::steady_clock::now() - detailBegin;
        const auto pageBegin = std::chrono::steady_clock::now();
        for (int page = 0; page < Pages; ++page)
        {
            const auto rows = record_results::Records(store.Query(record_results::Chart(pattern), "Taiko", "", 0, Shown + 1));
            Require(rows.size() == Shown + 1, "The page reads its rows and one more.");
            Require(std::ranges::all_of(rows, [&](const PlayRecord &row) {
                        return row.judgements == expected && row.detail.empty();
                    }),
                    "Every row carries the counts its detail gives, and no detail.");
        }
        const std::chrono::duration<double, std::milli> paged = std::chrono::steady_clock::now() - pageBegin;
        std::cout << "perf: record page of " << Shown << " rows, counts from each detail (before): "
                  << fromDetails.count() / Pages << " ms; kept counts (now): " << paged.count() / Pages
                  << " ms; detail " << record.detail.size() << " bytes\n";
    }

    // The judgement counts a record keeps beside its detail: saved with the play in the result's order and names, read
    // with a page, deleted with the record.
    void TestRecordJudgementsKept()
    {
        TemporaryDirectory directory("youmu-record-judgements");
        const auto pattern = directory.Path() / "pattern.ymp";
        std::ofstream(pattern) << "fixture";
        const auto database = directory.Path() / "kept" / "plays.sqlite3";
        const auto result = LongPlay(pattern, 400);
        const auto record = PlayRecord::From(result);
        std::vector<RecordJudgement> named;
        for (const auto &count : result.JudgementCounts())
            named.push_back({std::string(count.key), count.count});
        Require(record.judgements == named && named.size() == 8 && named[5].key == "Judgements.OK",
                "A record takes the counts with the names and order its result gives.");
        for (int play = 0; play < 4; ++play)
            record_results::Saved(PlayRecordStore(database), record);
        auto saved = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 10));
        const auto keepsNamed = [&](const PlayRecord &r) { return r.judgements == named; };
        Require(saved.size() == 4 && std::ranges::all_of(saved, keepsNamed),
                "The counts round-trip in order.");
        Require(record_results::Deleted(PlayRecordStore(database).Delete(saved[0].id)) &&
                    ScalarOf(database, "SELECT COUNT(*) FROM PlayJudgements") == 24,
                "Deleting a record takes its counts, and only its own.");
    }

    namespace
    {
        // A finished play with this score and these MAX and PERFECT counts.
        PlayRecord ScoredRecord(const std::filesystem::path &pattern, const std::uint32_t score, const std::size_t max,
                                const std::size_t perfect)
        {
            PlayRecord record;
            record.patternPath = pattern;
            record.mode = "Taiko";
            record.chartVersion = record_results::TestChartVersion;
            record.completed = record.cleared = true;
            record.totalNotes = record.processedNotes = 1;
            record.score = score;
            record.judgements = {{std::string(TaikoPlayResult::MaxJudgement), max}, {"Judgements.PERFECT", perfect}};
            return record;
        }
        std::vector<std::int64_t> IdsOf(const std::vector<PlayRecord> &records)
        {
            std::vector<std::int64_t> ids;
            for (const auto &record : records)
                ids.push_back(record.id);
            return ids;
        }
        std::optional<std::size_t> PositionIn(const PlayRecordStore &store, const std::filesystem::path &pattern,
                                              const std::string &condition, const std::int64_t id,
                                              const std::string &version = record_results::TestChartVersion)
        {
            return record_results::Expect(store.PositionOf({pattern, version}, "Taiko", condition, id));
        }
        // Every record the condition lets through, read `size` at a time as the record list turns its pages.
        std::vector<PlayRecord> AllPages(const PlayRecordStore &store, const std::filesystem::path &pattern,
                                         const std::string &condition, const std::size_t size)
        {
            std::vector<PlayRecord> all;
            for (;;)
            {
                const auto page = record_results::Records(store.Query(record_results::Chart(pattern), "Taiko", condition, all.size(), size));
                all.insert(all.end(), page.begin(), page.end());
                if (page.size() < size)
                    return all;
            }
        }
    } // namespace

    // GAME-02.15: the higher score first; of equal scores the one with more MAX; of equal counts the later play.
    void TestRecordOrder()
    {
        TemporaryDirectory directory("youmu-record-order");
        const auto pattern = directory.Path() / "pattern.ymp";
        std::ofstream(pattern) << "fixture";
        const PlayRecordStore store(directory.Path() / "plays.sqlite3");
        const auto order = [&](const std::string &condition = {})
        { return IdsOf(record_results::Records(store.Query(record_results::Chart(pattern), "Taiko", condition, 0, 100))); };
        // Ids go 1, 2, 3... in the order of the plays.
        record_results::Saved(store, ScoredRecord(pattern, 90'000'000, 50, 0));
        record_results::Saved(store, ScoredRecord(pattern, 95'000'000, 10, 90));
        record_results::Saved(store, ScoredRecord(pattern, 95'000'000, 9, 500));
        Require(order() == std::vector<std::int64_t>{2, 3, 1},
                "The score decides before the MAX count, and of equal scores more MAX wins whatever PERFECT counts.");
        record_results::Saved(store, ScoredRecord(pattern, 95'000'000, 10, 0));
        Require(order() == std::vector<std::int64_t>{4, 2, 3, 1}, "Of equal scores and MAX counts the later play is first.");
        auto uncounted = ScoredRecord(pattern, 95'000'000, 0, 0);
        uncounted.judgements.clear();
        record_results::Saved(store, uncounted);
        record_results::Saved(store, ScoredRecord(pattern, 95'000'000, 0, 0));
        Require(order() == std::vector<std::int64_t>{4, 2, 3, 6, 5, 1},
                "A record without counts comes after the equal scores that have them, and before a lower score.");

        // A new best goes to the top, a new worst to the bottom, and a delete only closes its gap.
        record_results::Saved(store, ScoredRecord(pattern, 95'000'001, 0, 0));
        record_results::Saved(store, ScoredRecord(pattern, 1, 100, 0));
        Require(order() == std::vector<std::int64_t>{7, 4, 2, 3, 6, 5, 1, 8}, "Later plays go to their place by score.");
        Require(record_results::Deleted(store.Delete(4)) && record_results::Deleted(store.Delete(7)),
                "The best and a tied record can be deleted.");
        Require(order() == std::vector<std::int64_t>{2, 3, 6, 5, 1, 8}, "Deleting records keeps the others in order.");

        // A mode this build lacks names no judgement: of equal scores only the time counts.
        auto other = ScoredRecord(pattern, 95'000'000, 10, 0);
        other.mode = "Other";
        record_results::Saved(store, other);
        other.judgements.front().count = 1;
        record_results::Saved(store, other);
        const auto others = record_results::Records(store.Query(record_results::Chart(pattern), "Other", "", 0, 10));
        Require(others.size() == 2 && others[0].judgements.front().count == 1,
                "Without a tie-break judgement the later of two equal scores is first.");
    }

    // Ties across page borders: turning the pages gives every record once, in one order, with and without a filter.
    void TestRecordOrderPages()
    {
        TemporaryDirectory directory("youmu-record-order-pages");
        const auto pattern = directory.Path() / "pattern.ymp";
        std::ofstream(pattern) << "fixture";
        const PlayRecordStore store(directory.Path() / "plays.sqlite3");
        constexpr std::uint32_t Records = 60;
        for (std::uint32_t play = 0; play < Records; ++play)
        {
            // Three scores and two MAX counts, mixed: runs of about ten equal records.
            auto record = ScoredRecord(pattern, 90'000'000 + play * 7 % 3, play * 5 % 2, play);
            record.options.random.enabled = play % 4 != 0;
            record_results::Saved(store, record);
        }
        const auto rankOf = [](const PlayRecord &record)
        { return std::tuple(record.score, record.judgements.front().count, record.id); };
        for (const std::string condition : {"", "Random = true"})
        {
            const auto whole = record_results::Records(store.Query(record_results::Chart(pattern), "Taiko", condition, 0, 100));
            Require(whole.size() == (condition.empty() ? Records : Records * 3 / 4), "The filter lets its records through.");
            Require(std::ranges::is_sorted(whole, std::ranges::greater{}, rankOf), "Every record is in the one order.");
            for (const std::size_t size : {1, 6, 7})
                Require(IdsOf(AllPages(store, pattern, condition, size)) == IdsOf(whole),
                        "Pages neither skip nor repeat a record among equal scores.");
            for (std::size_t place = 0; place < whole.size(); ++place)
                Require(PositionIn(store, pattern, condition, whole[place].id) == place,
                        "A record's position is its place in the same list, among equal scores too.");
        }
        Require(PositionIn(store, pattern, "", 1).has_value() && !PositionIn(store, pattern, "Random = true", 1),
                "A record the condition leaves out has no position.");
        const std::string changed(64, 'd');
        Require(!PositionIn(store, pattern, "", 999) && !PositionIn(store, directory.Path() / "other.ymp", "", 1, changed),
                "A record that is gone, or another chart's, has no position.");
        Require(!PositionIn(PlayRecordStore(directory.Path() / "missing.sqlite3"), pattern, "", 1),
                "A database that was never written has no positions.");
        Require(!record_results::RecordProblem(store.PositionOf(record_results::Chart(pattern), "Taiko", "FakeOption = 1", 1)).empty(),
                "A condition Query refuses is refused here too.");
        // The chart changed: its earlier records are hidden and have no position.
        Require(!store.UpdateChartVersions(std::array{ChartSighting{pattern, changed}}) &&
                    !PositionIn(store, pattern, "", 1, changed),
                "A hidden record has no position.");
    }

    // A chart played 10,000 times: the first, a middle and the last page, plain and filtered. Timed and printed.
    void TestRecordOrderManyRecords()
    {
        TemporaryDirectory directory("youmu-record-order-many");
        const auto pattern = directory.Path() / "pattern.ymp";
        std::ofstream(pattern) << "fixture";
        const auto database = directory.Path() / "plays.sqlite3";
        const PlayRecordStore store(database);
        record_results::Saved(store, PlayRecord::From(LongPlay(pattern, 400)));
        constexpr std::size_t Records = 10'000, Page = 7;
        // Copies of the saved play; every fourth has the same score, so its MAX count decides.
        RunSql(database,
               "CREATE TEMP TABLE Copies AS WITH RECURSIVE n(Copy) AS (SELECT 2 UNION ALL SELECT Copy + 1 FROM n WHERE "
               "Copy < " + std::to_string(Records) + ") SELECT Plays.*, Copy FROM Plays, n;"
               "UPDATE Copies SET Id = Copy, Random = Copy % 2, Score = CASE Copy % 4 WHEN 0 THEN 90000000 ELSE "
               "(Copy * 7919) % 100000000 END;"
               "ALTER TABLE Copies DROP COLUMN Copy;"
               "INSERT INTO PlayJudgements SELECT Copies.Id, Position, Key, (Count + Copies.Id * 31) % 500 FROM "
               "PlayJudgements, Copies WHERE PlayId = 1;"
               "INSERT INTO PlayModeOptions SELECT Copies.Id, Key, Value FROM PlayModeOptions, Copies WHERE PlayId = 1;"
               "INSERT INTO Plays SELECT * FROM Copies");
        Require(ScalarOf(database, "SELECT COUNT(*) FROM Plays") == Records, "The fixture has its records.");
        // The Current options filter with the default options, which half of the records (Random off) were played with.
        RecordFilter current;
        current.currentOptions = true;
        const std::array conditions{std::pair{std::string{}, ""}, std::pair{std::string("Random = true"), ", filtered"},
                                    std::pair{current.Condition({}, 120, TaikoOptionDefinitions()), ", current options"}};
        for (const auto &[condition, label] : conditions)
            for (const std::size_t offset : {std::size_t{0}, Records / 4, Records / 2 - 2 * Page})
            {
                constexpr int Rounds = 10;
                const auto begin = std::chrono::steady_clock::now();
                for (int round = 0; round < Rounds; ++round)
                    Require(record_results::Records(store.Query(record_results::Chart(pattern), "Taiko", condition, offset, Page)).size() == Page,
                            "A page of many records is full.");
                const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - begin;
                std::cout << "perf: page at " << offset << " of " << Records << " records"
                          << label << ": " << elapsed.count() / Rounds << " ms\n";
                // The worker reads it while the list says it is loading; far below what a player would notice.
                Require(elapsed.count() / Rounds < 500, "A page of many records reads quickly.");
            }
        for (const auto &[condition, label] : conditions)
        {
            constexpr int Rounds = 10;
            const auto last = record_results::Records(store.Query(record_results::Chart(pattern), "Taiko", condition, Records / 2 - 2 * Page, 1));
            const auto begin = std::chrono::steady_clock::now();
            for (int round = 0; round < Rounds; ++round)
                Require(PositionIn(store, pattern, condition, last.front().id) == Records / 2 - 2 * Page,
                        "The position among many records is the record's place.");
            const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - begin;
            std::cout << "perf: position among " << Records << " records" << label << ": "
                      << elapsed.count() / Rounds << " ms\n";
            Require(elapsed.count() / Rounds < 500, "The position among many records is found quickly.");
        }
    }

    namespace
    {
        // The offsets as a build before the version lines reads and rewrites them: `<ms>\t<key>` and nothing else.
        std::map<std::string, int> OffsetsOfEarlierBuild(const std::filesystem::path &file)
        {
            std::map<std::string, int> values;
            std::ifstream stream(file, std::ios::binary);
            for (std::string line; std::getline(stream, line);)
            {
                if (line.ends_with('\r'))
                    line.pop_back();
                const auto tab = line.find('\t');
                Require(tab != std::string::npos, "Every line has the form an earlier build reads.");
                values[line.substr(tab + 1)] = std::stoi(line.substr(0, tab));
            }
            return values;
        }
        void WriteAsEarlierBuild(const std::filesystem::path &file, const std::map<std::string, int> &values)
        {
            std::ofstream stream(file, std::ios::binary | std::ios::trunc);
            for (const auto &[key, value] : values)
                stream << value << '\t' << key << "\r\n";
        }
        std::string OffsetKey(const std::filesystem::path &path)
        {
            auto key = std::filesystem::weakly_canonical(path).generic_string();
            for (auto &ch : key)
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return key;
        }
    } // namespace

    void TestLocalOffsetStore()
    {
        TemporaryDirectory directory("youmu-local-offsets");
        const auto file = directory.Path() / "Data" / "LocalOffsets.txt";
        const std::string a(64, 'a'), b(64, 'b'), c(64, 'c');
        const ChartSighting first{directory.Path() / "Songs" / "A" / "Hard.ymp", a};
        const ChartSighting second{directory.Path() / "Songs" / "B" / "Easy.ymp", b};
        LocalOffsetStore store(file);
        Require(store.Get(first) == 0 && !std::filesystem::exists(file), "Without a file every offset is zero.");
        Require(!store.See({&first, 1}) && !std::filesystem::exists(file), "A scan without offsets writes nothing.");
        Require(LocalOffsetStore({}).Set(first, 15).has_value(), "A store without a file returns why it did not save.");
        Require(!store.Set(first, 15) && !store.Set(second, -40), "Offsets save.");
        Require(LocalOffsetStore(file).Get(first) == 15 && LocalOffsetStore(file).Get(second) == -40,
                "A new store instance reads each chart's offset.");
        Require(store.Get({directory.Path() / "songs" / "a" / "." / "HARD.YMP", {}}) == 15,
                "Paths are matched normalized and case-insensitively, without a version too.");
        Require(!store.Set(first, 5000) && store.Get(first) == LocalOffsetStore::Limit,
                "Offsets are clamped to the limit.");
        Require(!store.Set(first, 0) && store.Get(first) == 0 && store.Get(second) == -40,
                "A zero offset is removed without touching other charts.");
        Require(OffsetsOfEarlierBuild(file).size() == 2, "It leaves no line behind.");
        {
            std::ofstream damaged(file, std::ios::app | std::ios::binary);
            damaged << "not-a-number\tsomething\r\n0\tchart:short|x\r\n";
        }
        Require(store.Get(second) == -40, "A damaged line is skipped.");
        Require(!std::filesystem::exists(file.string() + ".tmp"), "No temporary file is left.");
    }

    // An offset follows its chart: to another folder by its version, through an edit by its path, and a copy shares it.
    void TestLocalOffsetFollowsChart()
    {
        TemporaryDirectory directory("youmu-local-offsets-follow");
        const auto file = directory.Path() / "LocalOffsets.txt";
        const std::string a(64, 'a'), b(64, 'b'), c(64, 'c');
        const auto home = directory.Path() / "Songs" / "Song.ymp", other = directory.Path() / "Other" / "Song.ymp";
        const auto away = directory.Path() / "Unplugged" / "Gone.ymp";
        const LocalOffsetStore store(file);
        const auto see = [&store](const std::vector<ChartSighting> &charts)
        { Require(!store.See(charts), "The scan's charts are applied."); };
        // A file of an earlier build: offsets by path only, one of a chart that is not here now.
        WriteAsEarlierBuild(file, {{OffsetKey(home), 15}, {OffsetKey(away), -30}});
        Require(store.Get({home, a}) == 15 && store.Get({away, b}) == -30, "An earlier build's offsets are read as they are.");
        Require(store.Get({other, a}) == 0, "Before a scan nothing tells that a moved chart is the same one.");
        see({{home, a}});
        Require(store.Get({other, a}) == 15, "Seen once, the chart has its offset in any folder.");
        Require(store.Get({away, {}}) == -30 && OffsetsOfEarlierBuild(file).at(OffsetKey(away)) == -30,
                "The offset of a chart that is not here stays.");
        const auto written = std::filesystem::last_write_time(file);
        see({{home, a}});
        Require(std::filesystem::last_write_time(file) == written, "A scan of unchanged charts writes nothing.");

        // Moved, then edited there.
        see({{other, a}});
        see({{other, b}});
        Require(store.Get({other, b}) == 15 && store.Get({home, a}) == 15, "A moved chart keeps its offset through an edit.");
        // Edited back and forth: the offset is the chart's of now, not the one it had with those bytes before.
        Require(!store.Set({other, b}, 25), "It is changed after the edit.");
        Require(store.Get({home, a}) == 15, "The chart at the old path has other bytes and keeps its own.");
        see({{other, a}});
        Require(store.Get({other, a}) == 25, "The first bytes again keep the offset of now.");

        // Two copies with an offset each, then one change: from there on they are one chart.
        Require(store.Get({home, a}) == 15, "Two copies that had different offsets keep them.");
        Require(!store.Set({home, a}, 5) && store.Get({other, a}) == 5, "An offset set at one copy is the other's too.");
        Require(!store.Set({other, a}, 0) && store.Get({home, a}) == 0 && store.Get({other, a}) == 0,
                "Zero is shared as well, and the scan does not bring the old one back.");
        see({{home, a}, {other, a}});
        Require(store.Get({home, a}) == 0 && store.Get({other, a}) == 0, "After a scan it is still zero.");

        // An earlier build used in between: it reads every offset, and what it writes counts here.
        Require(!store.Set({home, a}, 10), "The chart has an offset again.");
        see({{home, a}});
        auto earlier = OffsetsOfEarlierBuild(file);
        Require(earlier.at(OffsetKey(home)) == 10 && earlier.at(OffsetKey(away)) == -30,
                "An earlier build finds each path's offset.");
        earlier[OffsetKey(home)] = 20;
        WriteAsEarlierBuild(file, earlier);
        Require(store.Get({home, a}) == 20 && store.Get({other, a}) == 20, "Its change is the chart's offset.");
        earlier.erase(OffsetKey(home));
        WriteAsEarlierBuild(file, earlier);
        Require(store.Get({home, a}) == 0 && store.Get({other, a}) == 0, "An offset it set to zero is gone.");
        Require(store.Get({away, c}) == -30, "The chart that is not here kept its offset through all of it.");

        // The scan's worker and the play Scene change the file at once: no change is lost.
        constexpr int Charts = 40;
        const auto chart = [&](const int index)
        {
            const auto digits = std::format("{:064x}", index + 1);
            return ChartSighting{directory.Path() / ("chart" + std::to_string(index) + ".ymp"), digits};
        };
        std::vector<ChartSighting> all;
        for (int i = 0; i < Charts; ++i)
            all.push_back(chart(i));
        {
            const std::jthread scans([&] { for (int i = 0; i < Charts; ++i) static_cast<void>(store.See(all)); });
            const std::jthread odd([&] { for (int i = 1; i < Charts; i += 2) static_cast<void>(store.Set(all[i], i)); });
            for (int i = 2; i < Charts; i += 2)
                static_cast<void>(store.Set(all[i], i));
        }
        for (int i = 1; i < Charts; ++i)
            Require(store.Get(all[i]) == i, "Every change made at once is kept.");
    }

    void TestTimerTimelineShift()
    {
        RhythmTimer timer;
        timer.Start(1'000, 1'000, RhythmTime{250'000});
        timer.AnchorDspClock(RhythmTime{250'000}, 48'000, 48'000);
        const auto before = timer.Now(2'000);
        const auto dspBefore = timer.ToDspClock(RhythmTime{1'000'000});
        timer.ShiftTimeline(RhythmDuration{-5'000});
        Require(timer.Now(2'000) == before - RhythmDuration{5'000},
                "Shifting the timeline moves every instant's rhythm time by the shift.");
        Require(timer.ToDspClock(RhythmTime{1'000'000} - RhythmDuration{5'000}) == dspBefore,
                "The DSP mapping moves with it, so scheduled audio keeps its physical time.");
    }

    // A record row lists only what changes the play, in two capitals, and marks options it had to leave out.
    void TestRecordOptionText()
    {
        // Values read in the texts' units: one unit changes every multiplier.
        Require(FormatMultiplier(1.5, Marks.units) == L"1.5x" && FormatMultiplier(1.25, Marks.units) == L"1.25x" &&
                    FormatMultiplier(2.0, Marks.units) == L"2x",
                "A multiplier keeps at most two places and no trailing zeros.");
        Require(FormatBpm(162.5, Marks.units) == L"163 BPM" && FormatPercent(35, Marks.units) == L"35%",
                "A BPM is whole with its unit after a space; a percentage keeps its places.");
        PlayOptions chosen;
        chosen.scrollSpeed = 195;
        chosen.scrollUnit = PlayOptions::ScrollUnit::Bpm;
        Require(FormatOverallSpeed(chosen, Marks.units) == L"195 BPM", "A chosen BPM reads as a BPM.");
        Require(FormatJudgeLevel(30) == L"30.00" && FormatJudgeLevel(72.5) == L"72.50",
                "A JudgeLevel keeps two places, as the song details show it.");
        Require(FormatJudgeLevel(1) == L"1.00" && FormatJudgeLevel(100) == L"100.00", "Both ends keep two places too.");
        const PlayOptionUnits times{L"×", L" BPM", L"%"};
        Require(FormatMultiplier(1.5, times) == L"1.5×", "Another multiplier unit reaches every multiplier.");
        Require(RecordOptionTokens(PlayOptions{}, Marks, 130.0).empty(), "A plain play lists no options.");
        PlayOptions every;
        every.accelerate = 1.5;
        every.judgeLevel = JudgeLevel{70.0};
        every.mirror = every.random.enabled = every.ignoreScrollEffects = true;
        every.scrollSpeed = 2.0;
        every.metronome = every.preserveMusicPitch = true;
        SetTaikoMaxStrokes(every, 3);
        Require(RecordOptionTokens(every, Marks, 130.0) ==
                    std::vector<std::wstring>{L"1.5x", L"J70.00", L"MR", L"RD", L"NSV", L"OS260"},
                "Accelerate, judge level, Mirror, Random, NSV and scroll speed; metronome, pitch and strokes stay out.");
        PlayOptions bpm;
        bpm.scrollUnit = PlayOptions::ScrollUnit::Bpm;
        bpm.scrollSpeed = 180;
        bpm.accelerate = 0.75;
        // The Overall Speed is the BPM it played at: x2 on a base BPM of 130 is OS260 above, a BPM stays itself, a
        // multiplier rounds to a whole BPM (x1.25 at 130 is 162.5, OS163), and without a usable base BPM it stays x.
        PlayOptions quarter;
        quarter.scrollSpeed = 1.25;
        Require(RecordOptionTokens(quarter, Marks, 130.0) == std::vector<std::wstring>{L"OS163"} &&
                    RecordOptionTokens(quarter, Marks, std::nullopt) == std::vector<std::wstring>{L"OS1.25x"} &&
                    RecordOptionTokens(quarter, Marks, 0.0) == std::vector<std::wstring>{L"OS1.25x"},
                "A multiplier shows the BPM it played at, or stays a multiplier without a base BPM.");
        PlayOptions judged;
        judged.judgeLevel = JudgeLevel{72.5};
        Require(RecordOptionTokens(judged, Marks, 130.0) == std::vector<std::wstring>{L"J72.50"},
                "The judge level mark carries the level the player set.");
        Require(RecordOptionTokens(bpm, Marks, 130.0) == std::vector<std::wstring>{L"0.75x", L"OS180"},
                "A BPM scroll speed is a bare number; the Accelerate multiplier keeps its x.");
        const std::vector<std::wstring> tokens{L"1.5x", L"MR", L"RD"};
        Require(JoinRecordOptions(tokens, 3) == L"1.5x,MR,RD", "Options are joined with commas.");
        Require(JoinRecordOptions(tokens, 1) == L"1.5x,…" && JoinRecordOptions(tokens, 0) == L"…",
                "Options left out for room end in an ellipsis.");
        Require(JoinRecordOptions({}, 0).empty(), "No options, no text.");
    }
} // namespace tests
