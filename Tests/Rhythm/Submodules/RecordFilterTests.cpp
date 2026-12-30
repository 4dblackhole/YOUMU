#include "Records/RecordFilter.h"
#include "Records/PlayRecordStore.h"
#include "Taiko/TaikoMode.h"
#include "Taiko/TaikoModeOptions.h"
#include "TestSupport.h"
#include "../../CountedSeeds.h"
#include "../../RecordStoreResults.h"
#include <algorithm>
#include <array>
#include <limits>

namespace tests
{
    void TestRecordFilters()
    {
        // A draft that is not a filter yields why instead of the filter.
        const auto parsed = [](const RecordFilterDraft &source) { return std::get<RecordFilter>(ParseRecordFilter(source)); };
        const auto refused = [](const RecordFilterDraft &source)
        { return std::holds_alternative<std::string>(ParseRecordFilter(source)); };
        Require(parsed({}).Query().empty(), "Unspecified record conditions impose no limits.");
        RecordFilterDraft draft;
        draft.choices[0] = 2;
        draft.choices[1] = 1;
        draft.choices[8] = 1; // Cleared.
        draft.choices[RecordFilterFlagCount] = 2;
        draft.values = {L"60", L"70", L"1.5", L"1.5", L"240", L"240", L"35", L"35", L"18446744073709551615"};
        auto filter = parsed(draft);
        Require(filter.flags[0] == false && filter.flags[1] == true && !filter.flags[2],
                "False, true and unlimited are distinct choices; BPM uses the stored unit.");
        Require(filter.scrollUnit == PlayOptions::ScrollUnit::Bpm, "False, true and unlimited are distinct choices; BPM uses the stored unit.");
        const auto restored = FormatRecordFilter(filter);
        Require(restored.choices == draft.choices && restored.values == draft.values,
                "Reopening preserves numeric values and the full uint64 seed.");
        TemporaryDirectory directory("youmu-record-filter");
        const auto database = directory.Path() / "plays.sqlite3", pattern = directory.Path() / "fixture.ymp";
        std::ofstream(pattern) << "fixture";
        PlayRecord record;
        record.patternPath = pattern; record.mode = "Taiko"; record.chartVersion = record_results::TestChartVersion;
        record.completed = record.cleared = true;
        record.options.random.enabled = true; record.options.accelerate = 1.5;
        record.options.scrollUnit = PlayOptions::ScrollUnit::Bpm; record.options.scrollSpeed = 240;
        record.options.random.attemptProbability = .35; record.options.randomSeed = UINT64_MAX;
        record.totalNotes = record.processedNotes = 1;
        for (const double level : {59., 60., 70., 71.})
        { record.judgeLevel = *JudgeLevel::From(level); record_results::Saved(PlayRecordStore(database), record); }
        record.judgeLevel = 65;
        record.options.mirror = true; record_results::Saved(PlayRecordStore(database), record);
        record.options.mirror = false; record.options.random.enabled = false; record_results::Saved(PlayRecordStore(database), record);
        record.options.random.enabled = true; record.cleared = false; record_results::Saved(PlayRecordStore(database), record);
        record.completed = false; record.options.accelerate = 2; record_results::Saved(PlayRecordStore(database), record);
        const auto rows = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", filter.Query(), 0, 20));
        Require(rows.size() == 2 && rows[0].judgeLevel == JudgeLevel{70} && rows[1].judgeLevel == JudgeLevel{60},
                "Real history uses inclusive bounds and ANDs the structured fields.");
        // Play results are Any/On/Off rows too: Random on with Cleared off finds the two plays that were not cleared.
        auto results = draft;
        results.values = {};
        results.choices = {};
        results.choices[1] = 1;
        results.choices[8] = 2;
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", parsed(results).Query(), 0, 20)).size() == 2,
                "Cleared and Completed choices filter real history.");
        results.choices[7] = 1;
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", parsed(results).Query(), 0, 20)).size() == 1,
                "Completed narrows the not-cleared random plays to the finished one.");
        results.choices = {};
        results.choices[9] = 1;
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", parsed(results).Query(), 0, 20)).empty(),
                "No stored play used the pause menu.");
        // A switched-off value row keeps its value but stops limiting the records.
        auto switched = draft;
        Require(switched.ToggleRow(0) && !switched.IsRowOn(0), "A row with values can be switched off.");
        switched.SetValue(1, L"71");
        Require(!switched.IsRowOn(0), "Editing a switched-off row keeps it off.");
        filter = parsed(switched);
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", filter.Query(), 0, 20)).size() == 4 &&
                    !FormatRecordFilter(filter).IsRowOn(0) && FormatRecordFilter(filter).values[1] == L"71",
                "Switched-off JudgeLevel bounds no longer limit records and survive reopening.");
        auto fresh = RecordFilterDraft{};
        fresh.SetValue(8, L"7");
        Require(fresh.IsRowOn(4), "The seed row turns on with its first value.");
        for (const auto &[index, value] : std::array<std::pair<std::size_t, const wchar_t *>, 15>{{
            {0,L"71"}, {0,L"0"}, {1,L"101"}, {2,L"0.49"}, {3,L"2.01"}, {4,L"0"}, {5,L"-1"},
            {6,L"-1"}, {7,L"101"}, {0,L"nan"}, {2,L"inf"}, {8,L"18446744073709551616"},
            {8,L"1.5"}, {0,L"６０"}, {1,L"60x"}}})
        {
            auto invalid = draft; invalid.values[index] = value;
            Require(refused(invalid), "Invalid numeric drafts cannot become committed record conditions.");
        }
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 20)).size() == 8,
                "Filter queries preserve stored records.");
        // Max strokes, a Taiko mode option: Any keeps every count; a count shows only the records played with it.
        const auto taiko = TaikoOptionDefinitions();
        const auto parsedFor = [&](const RecordFilterDraft &source)
        { return std::get<RecordFilter>(ParseRecordFilter(source, taiko)); };
        SetTaikoMaxStrokes(record.options, 3);
        record_results::Saved(PlayRecordStore(database), record);
        RecordFilterDraft strokes;
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", parsedFor(strokes).Query(taiko), 0, 20)).size() == 9,
                "Any stroke count keeps every record.");
        strokes.modeOptions["maxStrokes"] = 3;
        const auto byStrokes = parsedFor(strokes);
        const auto three = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", byStrokes.Query(taiko), 0, 20));
        Require(byStrokes.modeOptions.Find("maxStrokes") == 3 && byStrokes.Query(taiko) == "(maxStrokes = 3)",
                "A stroke count filters on the maxStrokes mode option.");
        Require(three.size() == 1 && TaikoMaxStrokes(three[0].options) == 3,
                "A stroke count shows only the records played with it.");
        strokes.modeOptions["maxStrokes"] = 2;
        Require(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", parsedFor(strokes).Query(taiko), 0, 20)).size() == 8,
                "Two strokes finds the default-count records.");
        Require(FormatRecordFilter(byStrokes, taiko).modeOptions.at("maxStrokes") == 3,
                "Reopening keeps the chosen stroke count.");
        strokes.modeOptions["maxStrokes"] = 5;
        Require(std::get<std::string>(ParseRecordFilter(strokes, taiko)) == "Max strokes must be within 1-4.",
                "A stroke count outside 1-4 is rejected.");
        Require(refused(strokes) && byStrokes.Problem().has_value(),
                "A mode option filter needs the mode that declares it.");

        // Deleting one record removes that row only; a second delete finds nothing, and a missing database
        // is left missing.
        const auto before = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 20));
        Require(before.size() == 9 && record_results::Deleted(PlayRecordStore(database).Delete(before[3].id)),
                "A stored record can be deleted.");
        const auto after = record_results::Records(PlayRecordStore(database).Query(record_results::Chart(pattern), "Taiko", "", 0, 20));
        const bool gone = std::ranges::none_of(after, [&](const PlayRecord &r) { return r.id == before[3].id; });
        Require(after.size() == 8 && gone && after[3].id == before[4].id, "Only the deleted record is gone.");
        Require(!record_results::Deleted(PlayRecordStore(database).Delete(before[3].id)), "Deleting a record that is gone finds nothing.");
        const auto missing = directory.Path() / "missing.sqlite3";
        Require(!record_results::Deleted(PlayRecordStore(missing).Delete(1)) && !std::filesystem::exists(missing),
                "Deleting from a missing database creates nothing.");
    }

    namespace
    {
        // The record a real play of `options` on a chart of `baseBpm` leaves.
        PlayRecord PlayedRecord(const std::filesystem::path &path, const PlayOptions &options, const double baseBpm)
        {
            PatternDocument pattern;
            pattern.sourcePath = path;
            pattern.mode = "Taiko";
            pattern.baseBpm = baseBpm;
            PlaySessionOptions session;
            session.play = options;
            auto loaded = TaikoMode(session).CreateSession(pattern);
            Require(loaded.Succeeded(), "The fixture chart loads with its options.");
            loaded.session->SetChartVersion(record_results::TestChartVersion);
            return PlayRecord::From(*loaded.session->TakeResult(PlayEndReason::Completed, RhythmTime{}));
        }
        // A chart's records and which of them the Current options filter shows.
        struct CurrentOptionsList
        {
            explicit CurrentOptionsList(const std::string_view name) : folder(name)
            {
                std::ofstream(pattern) << "fixture";
            }
            std::int64_t Play(const PlayOptions &options, const double baseBpm) const
            {
                return record_results::Saved(store, PlayedRecord(pattern, options, baseBpm));
            }
            // With the options of a play chosen, its seed included.
            [[nodiscard]] std::vector<std::int64_t> Shown(const PlayOptions &options, const double baseBpm) const
            {
                return Shown(ChosenPlayOptions{options, options.randomSeed}, baseBpm);
            }
            [[nodiscard]] std::vector<std::int64_t> Shown(const ChosenPlayOptions &options, const double baseBpm) const
            {
                RecordFilter filter;
                filter.currentOptions = true;
                std::vector<std::int64_t> ids;
                for (const auto &record : record_results::Records(store.Query(record_results::Chart(pattern), "Taiko", filter.Condition(options, baseBpm, definitions), 0, 100)))
                    ids.push_back(record.id);
                return ids;
            }

            TemporaryDirectory folder;
            std::filesystem::path pattern = folder.Path() / "fixture.ymp";
            PlayRecordStore store{folder.Path() / "plays.sqlite3"};
            std::vector<ModeOptionDefinition> definitions = TaikoOptionDefinitions();
        };
        struct OptionChange
        {
            const char *name;
            void (*apply)(PlayOptions &);
        };
        using Ids = std::vector<std::int64_t>;
    } // namespace

    // Current options (DATA-01.18): only the records played with the scoring options chosen now.
    void TestCurrentOptionsCompared()
    {
        constexpr double BaseBpm = 130;
        PlayOptions chosen;
        chosen.accelerate = 1.25;
        chosen.judgeLevel = JudgeLevel{62.35};
        chosen.mirror = true;
        chosen.random = {true, .07};
        chosen.randomSeed = 18446744073709551615ULL;
        SetTaikoMaxStrokes(chosen, 3);
        // One of these different, and the record does not show; the other way round too.
        const std::array compared{
            OptionChange{"Accelerate", [](PlayOptions &o) { o.accelerate = 1.26; }},
            OptionChange{"JudgeLevel", [](PlayOptions &o) { o.judgeLevel = JudgeLevel{62.36}; }},
            OptionChange{"JudgeLevel off", [](PlayOptions &o) { o.judgeLevel.reset(); }},
            OptionChange{"Mirror", [](PlayOptions &o) { o.mirror = false; }},
            OptionChange{"NSV", [](PlayOptions &o) { o.ignoreScrollEffects = true; }},
            OptionChange{"Random off", [](PlayOptions &o) { o.random.enabled = false; }},
            OptionChange{"Random probability", [](PlayOptions &o) { o.random.attemptProbability = .08; }},
            OptionChange{"Random seed", [](PlayOptions &o) { --o.randomSeed; }},
            OptionChange{"Max strokes", [](PlayOptions &o) { SetTaikoMaxStrokes(o, 2); }},
            OptionChange{"HP gauge", [](PlayOptions &o) { o.hpGauge = HpGaugeKind::Hard; }}};
        // Different in these alone, it still shows.
        const std::array ignored{
            OptionChange{"Overall Speed", [](PlayOptions &o) { o.scrollSpeed = 2.5; }},
            OptionChange{"Overall Speed unit", [](PlayOptions &o) { o.scrollUnit = PlayOptions::ScrollUnit::Bpm; o.scrollSpeed = 400; }},
            OptionChange{"Metronome", [](PlayOptions &o) { o.metronome = true; }},
            OptionChange{"BGM pitch", [](PlayOptions &o) { o.preserveMusicPitch = true; }},
            OptionChange{"Hitsound pitch", [](PlayOptions &o) { o.preserveHitSoundPitch = false; }},
            OptionChange{"Auto", [](PlayOptions &o) { o.autoPlay = true; }}};
        const CurrentOptionsList list("youmu-current-options");
        const auto same = list.Play(chosen, BaseBpm);
        Require(list.Shown(chosen, BaseBpm) == Ids{same}, "A record of the chosen options shows.");
        for (const auto &change : compared)
        {
            auto other = chosen;
            change.apply(other);
            Require(list.Shown(other, BaseBpm).empty(), std::string("Another option hides the record: ") + change.name);
            const auto id = list.Play(other, BaseBpm);
            Require(list.Shown(other, BaseBpm) == Ids{id}, std::string("Its own record shows alone: ") + change.name);
            Require(list.Shown(chosen, BaseBpm) == Ids{same}, std::string("The first shows alone: ") + change.name);
        }
        for (const auto &change : ignored)
        {
            auto other = chosen;
            change.apply(other);
            Require(list.Shown(other, BaseBpm) == Ids{same}, std::string("Not compared: ") + change.name);
        }
        // Random off: the seed and the probability it keeps do not count.
        auto plain = chosen;
        plain.random = {false, .5};
        plain.randomSeed = 1;
        const auto off = list.Shown(plain, BaseBpm);
        plain.random = {false, .9};
        plain.randomSeed = 2;
        Require(off.size() == 1 && list.Shown(plain, BaseBpm) == off, "Without Random its seed and probability do not count.");
        // The gauge is a number in a condition: 1 is Floating, the default; 4 is Hard; 0 is a record before the gauges.
        const auto gauge = [&](const char *condition)
        { return record_results::Records(list.store.Query(record_results::Chart(list.pattern), "Taiko", condition, 0, 100)).size(); };
        Require(gauge("HpGauge = 1") == compared.size() && gauge("HpGauge = 4") == 1 && gauge("HpGauge = 0") == 0,
                "The HP gauge is compared.");
        RecordFilter filter;
        filter.currentOptions = true;
        Require(filter.Condition({chosen, chosen.randomSeed}, BaseBpm, list.definitions).find("(HpGauge = 1)") != std::string::npos, "The HP gauge is compared.");
        Require(filter.Limits() && !RecordFilter{}.Limits(), "The switch alone limits the records.");
    }

    // Without a chosen seed every play drew its own: the records show whatever theirs is. A chosen one, 0 too, is compared.
    void TestCurrentOptionsWithoutSeed()
    {
        constexpr double BaseBpm = 130;
        const CurrentOptionsList list("youmu-current-options-seed");
        ChosenPlayOptions chosen;
        chosen.random = {true, .35};
        CountedSeeds seeds;
        Ids drawn;
        for (int play = 0; play < 3; ++play)
            drawn.push_back(list.Play(OptionsForPlay(chosen, seeds), BaseBpm));
        PlayOptions typed{chosen};
        const auto zero = list.Play(typed, BaseBpm);
        typed.randomSeed = std::numeric_limits<std::uint64_t>::max();
        const auto most = list.Play(typed, BaseBpm);
        // Not these: another probability, and Random off.
        auto other = typed;
        other.random.attemptProbability = .36;
        const auto another = list.Play(other, BaseBpm);
        other.random = {false, .35};
        const auto off = list.Play(other, BaseBpm);

        auto any = list.Shown(chosen, BaseBpm);
        std::ranges::sort(any);
        Require(any == Ids{drawn[0], drawn[1], drawn[2], zero, most}, "Without a seed, plays of every seed show.");
        chosen.randomSeed = 0;
        Require(list.Shown(chosen, BaseBpm) == Ids{zero}, "The seed 0 is a chosen seed.");
        chosen.randomSeed = std::numeric_limits<std::uint64_t>::max();
        Require(list.Shown(chosen, BaseBpm) == Ids{most}, "The greatest seed shows its record alone.");
        chosen.randomSeed = CountedSeeds::First + 1;
        Require(list.Shown(chosen, BaseBpm) == Ids{drawn[1]}, "A drawn seed typed in shows the play that drew it.");
        chosen.randomSeed = 5;
        Require(list.Shown(chosen, BaseBpm).empty(), "A seed no play had shows nothing.");
        chosen.random.attemptProbability = .36;
        chosen.randomSeed.reset();
        Require(list.Shown(chosen, BaseBpm) == Ids{another}, "The probability is compared without a seed too.");
        chosen.random.enabled = false;
        Require(list.Shown(chosen, BaseBpm) == Ids{off}, "With Random off only plays without it show.");
    }

    // Accelerate as a target BPM is compared as the multiplier the chart gives it, the one the record keeps.
    void TestCurrentOptionsAccelerateBpm()
    {
        PlayOptions bpm;
        bpm.accelerateUnit = PlayOptions::ScrollUnit::Bpm;
        bpm.accelerate = 200;
        for (const double baseBpm : {173.3, 130.0, 97.123})
        {
            const CurrentOptionsList list("youmu-current-options-bpm");
            const auto id = list.Play(bpm, baseBpm);
            Require(list.Shown(bpm, baseBpm) == Ids{id}, "The same target BPM on the chart shows its record.");
            PlayOptions multiplier;
            multiplier.accelerate = bpm.AccelerateMultiplier(baseBpm);
            Require(list.Shown(multiplier, baseBpm) == Ids{id}, "The same speed given as a multiplier shows it too.");
            Require(list.Shown(bpm, baseBpm + 20).empty(), "On a chart of another base BPM the target is another speed.");
        }
        const CurrentOptionsList list("youmu-current-options-bpm");
        static_cast<void>(list.Play(bpm, 130));
        for (const double unplayable : {0.0, 1e-320})
            Require(list.Shown(bpm, unplayable).empty(), "A base BPM that gives no speed lists nothing.");
    }

    // Fractions survive the condition text: every record is found by exactly its own options.
    void TestCurrentOptionsExactNumbers()
    {
        const CurrentOptionsList list("youmu-current-options-exact");
        constexpr int Steps = 150;
        std::vector<std::pair<std::int64_t, PlayOptions>> plays;
        for (int step = 0; step <= Steps; ++step)
        {
            PlayOptions options;
            options.accelerate = std::min(.5 + step * .01, PlayOptions::MaximumAccelerate);
            options.random = {true, step / static_cast<double>(Steps)};
            options.randomSeed = static_cast<std::uint64_t>(step);
            options.judgeLevel = JudgeLevel::From((100 + step * 61) / 100.0);
            plays.emplace_back(list.Play(options, 120), options);
        }
        for (const auto &[id, options] : plays)
            Require(list.Shown(options, 120) == Ids{id}, "Options find exactly the record they made.");
    }

    // The switch and the rows are one filter: the rows keep their values while it is on and limit again when it is off.
    void TestCurrentOptionsDraft()
    {
        const auto definitions = TaikoOptionDefinitions();
        RecordFilterDraft draft;
        draft.choices[0] = 1;
        draft.modeOptions["maxStrokes"] = 3;
        draft.values[0] = L"60.25";
        const auto rows = std::get<RecordFilter>(ParseRecordFilter(draft, definitions)).Query(definitions);
        const ChosenPlayOptions options;
        for (int round = 0; round < 3; ++round)
        {
            draft.currentOptions = true;
            const auto on = std::get<RecordFilter>(ParseRecordFilter(draft, definitions));
            Require(on.currentOptions && on.Condition(options, 120, definitions).find("60.25") == std::string::npos, "On, the rows limit nothing.");
            draft = FormatRecordFilter(on, definitions);
            Require(draft.currentOptions && draft.values[0] == L"60.25" && draft.modeOptions.at("maxStrokes") == 3,
                    "Reopened, the switch is on and the rows keep their values.");
            draft.currentOptions = false;
            const auto off = std::get<RecordFilter>(ParseRecordFilter(draft, definitions));
            Require(off.Condition(options, 120, definitions) == rows, "Off, the rows limit as before.");
            draft = FormatRecordFilter(off, definitions);
        }
    }
}
