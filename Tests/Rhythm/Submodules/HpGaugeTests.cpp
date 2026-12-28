#include "Gauge/HpGaugeSet.h"
#include "Gauge/RuledHpGauges.h"
#include "Mode/Replay/ReplayCheck.h"
#include "Mode/Replay/ReplayPlayback.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "TestSupport.h"
#include "ChartBuilder.h"
#include "Judgement/JudgeLevel.h"
#include <format>
#include <limits>
#include "../../ChartFixtures.h"

namespace tests
{
    namespace
    {
        bool Near(double actual, double expected)
        {
            return std::abs(actual - expected) < 1e-8;
        }
        NoteEvent Event(NoteId id, NoteEventType type, JudgementGrade grade = JudgementGrade::Max,
                        std::int64_t error = 0, std::size_t hit = 0, std::size_t tick = 0)
        {
            return {.noteId = id,
                    .type = type,
                    .judgement = {grade, RhythmDuration{error}, .123},
                    .hitIndex = hit,
                    .tickIndex = tick};
        }
        std::vector<HpNoteDefinition> Definitions(NoteAccuracyTarget target, std::size_t count = 2)
        {
            std::vector<HpNoteDefinition> result;
            for (std::size_t i = 0; i < count; ++i)
                result.push_back({static_cast<NoteId>(i + 1), target, RhythmDuration{23'500}, RhythmDuration{54'500}});
            return result;
        }
        std::vector<HpNoteDefinition> TimingNotes(const std::size_t count)
        {
            return Definitions({NoteAccuracyKind::TimingHits, 1, 0}, count);
        }
        // What the events settle of their notes, added up.
        double Share(HpNoteShares &shares, std::initializer_list<NoteEvent> events, bool pressed = true)
        {
            NoteProcessResult result;
            result.events = events;
            std::vector<HpShare> settled;
            shares.Consume(result, pressed, settled);
            double sum = 0;
            for (const HpShare &share : settled)
                sum += share.share;
            return sum;
        }
        // A whole note taken (MAX) or missed at `time`.
        void Settle(HpGaugeSet &hp, const NoteId id, const bool hit, const std::int64_t time = 0)
        {
            NoteProcessResult result;
            auto first = Event(id, hit ? NoteEventType::HitAccepted : NoteEventType::Missed,
                               hit ? JudgementGrade::Max : JudgementGrade::Miss);
            first.eventTime = RhythmTime{time};
            result.events.push_back(first);
            if (hit)
            {
                auto completed = Event(id, NoteEventType::Completed);
                completed.eventTime = RhythmTime{time};
                result.events.push_back(completed);
            }
            hp.Consume(result, true);
        }
        // Whether note `index` of `count` is one of `misses` spread evenly over the chart.
        bool MissedEvenly(const std::size_t index, const std::size_t count, const std::size_t misses)
        {
            return (index + 1) * misses / count != index * misses / count;
        }
        // A gauge of `kind` after a chart of `count` notes with `misses` of them missed evenly.
        HpGaugeState PlayedEvenly(const HpGaugeKind kind, const std::size_t count, const std::size_t misses)
        {
            const auto gauge = MakeHpGauge(kind, count);
            for (std::size_t index = 0; index < count; ++index)
                gauge->Apply(RhythmTime{static_cast<std::int64_t>(index)}, MissedEvenly(index, count, misses) ? -1.0 : 1.0);
            return gauge->State();
        }
        const HpGaugeState &StateOf(const std::vector<HpGaugeState> &states, const HpGaugeKind kind)
        {
            const auto found = std::ranges::find(states, kind, &HpGaugeState::kind);
            Require(found != states.end(), "The play counts this gauge.");
            return *found;
        }
        // A Taiko chart of `count` notes half a second apart, and its session with this gauge.
        PatternDocument NotesHalfASecondApart(const std::int64_t count)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            for (std::int64_t i = 0; i < count; ++i)
                pattern.notes.push_back({.position = {i / 4, {i % 4, 4}}, .keyType = 1});
            return pattern;
        }
        std::unique_ptr<PlaySession> SessionWith(const PatternDocument &pattern, const HpGaugeKind gauge)
        {
            PlaySessionOptions options;
            options.play.hpGauge = gauge;
            auto loaded = TaikoMode{options}.CreateSession(pattern);
            Require(loaded.Succeeded(), "The HP fixture must load.");
            return std::move(loaded.session);
        }
        constexpr std::int64_t NoteGap = 500'000;
        // Lets the clock pass every note without a press.
        void MissEverything(PlaySession &session, const std::int64_t count)
        {
            for (std::int64_t time = 0; time <= (count + 1) * NoteGap; time += NoteGap / 2)
                static_cast<void>(session.Update(RhythmTime{time}));
        }
    } // namespace

    void TestHpFormat()
    {
        ChartParser parser;
        const std::string prefix = "[Difficulty]\nMode: Taiko\nJudgeLevel: 50\n";
        const auto legacy = parser.ParsePattern(prefix, "legacy.ymp");
        Require(legacy.Succeeded() && legacy.document.hpLevel == HpLevel{9}, "Missing HP defaults to 9.00.");
        for (const auto value : {"1", "9.00", "15.25", "100.00"})
        {
            const auto parsed = parser.ParsePattern(prefix + "HP: " + value + "\n", "hp.ymp");
            Require(parsed.Succeeded(), "HP accepts the JudgeLevel numeric range and precision.");
            const auto text = ChartEditor::WritePattern(parsed.document);
            Require(text.find("JudgeLevel: 50.00\nHP: " + parsed.document.hpLevel.Format() + "\n") != std::string::npos,
                    "HP is written immediately below JudgeLevel, with two decimal places.");
            const auto again = parser.ParsePattern(text, "again.ymp");
            Require(again.Succeeded() && again.document.hpLevel == parsed.document.hpLevel, "HP must round trip.");
        }
        for (const auto value : {"0", "100.01", "9.001", "NaN", "inf", "-1", "9x", ""})
            Require(!parser.ParsePattern(prefix + "HP: " + value + "\n", "invalid.ymp").Succeeded(),
                    "Invalid HP must diagnose the chart.");
        Require(!HpLevel::IsValid(std::numeric_limits<double>::infinity()), "Infinite HP is invalid.");
        // Data goes through From: a value off the level grid or range is nothing, the next good one is its level.
        for (const double refused : {0.99, 100.01, 17.255, std::numeric_limits<double>::quiet_NaN()})
        {
            Require(!HpLevel::From(refused) && !JudgeLevel::From(refused), "A value that is no level must be refused.");
        }
        Require(HpLevel::From(17.25) == HpLevel{17.25} && JudgeLevel::From(1) == JudgeLevel{1} &&
                    JudgeLevel::From(100)->Format() == "100.00",
                "A level value must come back as that level.");
        auto editor = MakeEditor(legacy.document);
        auto changed = editor.Pattern();
        changed.hpLevel = 17.25;
        RequireEdit(editor.Replace(changed, {}));
        editor.Undo();
        Require(editor.Pattern().hpLevel == HpLevel{9}, "Metadata undo must restore HP.");
        editor.Redo();
        Require(editor.Pattern().hpLevel == HpLevel{17.25}, "Metadata redo must restore HP.");
    }

    void TestHpTimingRecovery()
    {
        // GOOD recovers by where it lands between the GREAT edge (23.5ms, 100%) and BAD (54.5ms, 0%), symmetrically.
        for (const auto error : {-39'000, 39'000})
        {
            HpNoteShares shares(TimingNotes(2));
            Require(Near(Share(shares, {Event(1, NoteEventType::HitAccepted, JudgementGrade::Good, error),
                                        Event(1, NoteEventType::Completed)}), 0.5),
                    "GOOD halfway between GREAT and BAD recovers half, independent of scoreRate.");
        }
        struct Case
        {
            JudgementGrade grade;
            std::int64_t error;
            double expected;
        };
        for (const auto [grade, error, expected] : std::array<Case, 6>{{{JudgementGrade::Max, 0, 1},
                                                                        {JudgementGrade::Perfect, 9'000, 1},
                                                                        {JudgementGrade::Great, 23'000, 1},
                                                                        {JudgementGrade::Good, 24'000, 30'500.0 / 31'000.0},
                                                                        {JudgementGrade::Good, -54'500, 0},
                                                                        {JudgementGrade::Bad, 70'000, -1}}})
        {
            HpNoteShares shares(TimingNotes(2));
            Require(Near(Share(shares, {Event(1, NoteEventType::HitAccepted, grade, error),
                                        Event(1, NoteEventType::Completed)}), expected),
                    "MAX..GREAT recover fully, GOOD by position, BAD loses the note (user decision).");
        }
        {
            // An early BAD, then the recovering MAX: the note settles as a BAD.
            HpNoteShares shares(TimingNotes(4));
            auto recovery = Event(2, NoteEventType::HitAccepted);
            recovery.recovery = true;
            Require(Near(Share(shares, {Event(2, NoteEventType::InputRejected, JudgementGrade::Bad, -70'000)}), 0),
                    "An early BAD waits for its note to settle.");
            Require(Near(Share(shares, {recovery, Event(2, NoteEventType::Completed)}), -1),
                    "A BAD recovery loses the note like a BAD.");
        }
        HpNoteShares shares(TimingNotes(4));
        Require(Near(Share(shares, {Event(4, NoteEventType::Missed, JudgementGrade::Miss)}), -1), "A MISS loses the note.");
        Require(Near(Share(shares, {Event(4, NoteEventType::Missed, JudgementGrade::Miss)}), 0),
                "A settled note settles nothing again.");
        shares.Reset();
        Require(Near(Share(shares, {Event(4, NoteEventType::HitAccepted), Event(4, NoteEventType::Completed)}), 1),
                "Retry settles every note again.");
    }

    void TestHpCompositeSettlements()
    {
        {
            // A big note hit on one side only is a MISS (user decision: "정확는 0 HP도 MISS감소").
            HpNoteShares oneSide(Definitions({NoteAccuracyKind::TimingHits, 2, 0}));
            Require(Near(Share(oneSide, {Event(1, NoteEventType::HitAccepted),
                                         Event(1, NoteEventType::HitAccepted, JudgementGrade::Max, 0, 1),
                                         Event(1, NoteEventType::Completed)}), 1),
                    "A big note hit on both sides recovers fully.");
            Require(Near(Share(oneSide, {Event(2, NoteEventType::HitAccepted)}), 0), "A big note waits until completion.");
            Require(Near(Share(oneSide, {Event(2, NoteEventType::Missed, JudgementGrade::Miss)}), -1),
                    "A big note missed on one side loses a whole MISS.");
        }
        HpNoteShares pair(Definitions({NoteAccuracyKind::TimingHits, 2, 0}));
        Require(Near(Share(pair, {Event(1, NoteEventType::HitAccepted),
                                  Event(1, NoteEventType::HitAccepted, JudgementGrade::Good, 54'500, 1),
                                  Event(1, NoteEventType::Completed)}), 0.5),
                "Each timing hit has half the logical weight.");
        Require(Near(Share(pair, {Event(2, NoteEventType::InputRejected, JudgementGrade::Perfect)}), 0),
                "POOR cannot decrease HP before final settlement.");
        Require(Near(Share(pair, {Event(2, NoteEventType::HitAccepted),
                                  Event(2, NoteEventType::HitAccepted, JudgementGrade::Max, 0, 1),
                                  Event(2, NoteEventType::Completed)}), -1),
                "POOR overrides the whole timing pair with one MISS.");
        {
            // A wrong colour within BAD is a POOR: it waits, then the note settles as a BAD.
            HpNoteShares wrong(TimingNotes(4));
            auto poor = Event(2, NoteEventType::InputRejected, JudgementGrade::Bad, -70'000);
            poor.wrongPress = true;
            Require(Near(Share(wrong, {poor}), 0), "A wrong colour within BAD waits for its note to settle.");
            Require(Near(Share(wrong, {Event(2, NoteEventType::HitAccepted), Event(2, NoteEventType::Completed)}), -1),
                    "A note answered after a wrong colour within BAD loses the note.");
        }

        HpNoteShares count(Definitions({NoteAccuracyKind::HitCount, 4, 0}));
        Require(Near(Share(count, {Event(1, NoteEventType::TickAccepted), Event(1, NoteEventType::TickAccepted)}), 0),
                "Count-only rolls defer HP until completion.");
        Require(Near(Share(count, {Event(1, NoteEventType::Missed)}), 0.5),
                "An incomplete count roll recovers its accepted fraction without extra penalty.");
        for (int i = 0; i < 8; ++i)
            static_cast<void>(Share(count, {Event(2, NoteEventType::TickAccepted)}));
        Require(Near(Share(count, {Event(2, NoteEventType::Completed), Event(2, NoteEventType::Completed)}), 1),
                "Excess counts and repeated completion cannot add weight.");

        HpNoteShares ticks(Definitions({NoteAccuracyKind::Ticks, 0, 4}));
        Require(Near(Share(ticks, {Event(1, NoteEventType::TickAccepted), Event(1, NoteEventType::TickAccepted),
                                   Event(1, NoteEventType::TickMissed, JudgementGrade::Miss, 0, 0, 1),
                                   Event(1, NoteEventType::TickRejected, JudgementGrade::Miss, 0, 0, 2),
                                   Event(1, NoteEventType::TickAccepted, JudgementGrade::Max, 0, 0, 3),
                                   Event(1, NoteEventType::Completed)}), 0.5),
                "Ticks settle individually exactly once; rejected/missed ticks lose nothing.");

        HpNoteShares hold(Definitions({NoteAccuracyKind::Hold, 1, 2}));
        const double head = Share(hold, {Event(1, NoteEventType::HitAccepted, JudgementGrade::Great, 16'500)});
        const double body = Share(hold, {Event(1, NoteEventType::InputRejected, JudgementGrade::Max),
                                         Event(1, NoteEventType::TickAccepted),
                                         Event(1, NoteEventType::TickRejected, JudgementGrade::Miss, 0, 0, 1),
                                         Event(1, NoteEventType::Completed)});
        Require(Near(head, 0.5) && Near(body, 0.25),
                "A GREAT head recovers its half; a wrong colour over a tick only leaves that tick unprocessed.");
        Require(Near(Share(hold, {Event(2, NoteEventType::InputRejected), Event(2, NoteEventType::HitAccepted),
                                  Event(2, NoteEventType::TickAccepted),
                                  Event(2, NoteEventType::TickAccepted, JudgementGrade::Max, 0, 0, 1),
                                  Event(2, NoteEventType::Completed)}), 0),
                "Buzz head POOR loses only the head's half, retaining body recovery.");
        HpNoteShares emptyBody(Definitions({NoteAccuracyKind::Hold, 1, 2}));
        Require(Near(Share(emptyBody, {Event(1, NoteEventType::HitAccepted),
                                       Event(1, NoteEventType::TickMissed, JudgementGrade::Miss),
                                       Event(1, NoteEventType::TickMissed, JudgementGrade::Miss, 0, 0, 1),
                                       Event(1, NoteEventType::Completed)}), 0),
                "A Buzz that took no tick loses its body's half like a MISS.");
        HpNoteShares headOnly(Definitions({NoteAccuracyKind::Hold, 1, 0}));
        Require(Near(Share(headOnly, {Event(1, NoteEventType::HitAccepted), Event(1, NoteEventType::Completed)}), 1),
                "A tickless Buzz assigns all weight to its head.");
    }

    // The numbers of the four gauges (HP-01): where each starts, what a note recovers and loses, and what passes.
    void TestHpGaugeRules()
    {
        constexpr std::size_t Notes = 1200;
        // Normal lets 5% of the notes be missed, Easy 8%, spread evenly.
        Require(Near(PlayedEvenly(HpGaugeKind::Normal, Notes, 60).percent, 60) && PlayedEvenly(HpGaugeKind::Normal, Notes, 60).passed,
                "Normal passes at exactly 60% with 60 of 1200 notes missed.");
        Require(Near(PlayedEvenly(HpGaugeKind::Normal, Notes, 61).percent, 57.5) && !PlayedEvenly(HpGaugeKind::Normal, Notes, 61).passed,
                "Normal fails with 61 of 1200 notes missed.");
        Require(Near(PlayedEvenly(HpGaugeKind::Easy, Notes, 96).percent, 60) && PlayedEvenly(HpGaugeKind::Easy, Notes, 96).passed,
                "Easy passes at exactly 60% with 96 of 1200 notes missed.");
        Require(!PlayedEvenly(HpGaugeKind::Easy, Notes, 97).passed, "Easy fails with 97 of 1200 notes missed.");
        // Long enough that one miss neither empties the gauge nor meets it full.
        for (const std::size_t count : {200U, 1000U, 3000U})
            Require(PlayedEvenly(HpGaugeKind::Normal, count, count / 20).passed && !PlayedEvenly(HpGaugeKind::Normal, count, count / 20 + 1).passed,
                    "The same share of misses passes charts of any length.");
        for (const HpGaugeKind kind : {HpGaugeKind::Easy, HpGaugeKind::Normal})
        {
            const auto gauge = MakeHpGauge(kind, Notes);
            Require(Near(gauge->State().percent, 30) && !gauge->State().passed && gauge->History().empty(),
                    "Easy and Normal start at 30%, below their line, with an empty curve.");
            gauge->Apply({}, 1);
            Require(Near(gauge->State().percent, 30.15), "A note recovers 180 / notes.");
        }
        {
            const auto normal = MakeHpGauge(HpGaugeKind::Normal, Notes), easy = MakeHpGauge(HpGaugeKind::Easy, Notes);
            normal->Apply({}, -1);
            easy->Apply({}, -1);
            Require(Near(normal->State().percent, 30 - 2.35) && Near(easy->State().percent, 30 - 1.4125),
                    "A miss loses 2820 / notes on Normal and 1695 / notes on Easy.");
            normal->Apply({}, 0.5);
            Require(Near(normal->State().percent, 30 - 2.35 + 0.075), "Half a note recovers half.");
            normal->Apply({}, -0.5);
            Require(Near(normal->State().percent, 30 - 2.35 + 0.075 - 1.175), "Half a note loses half.");
        }
        {
            // A chart of few notes: one miss empties Normal, which then recovers, unlike Hard.
            const auto gauge = MakeHpGauge(HpGaugeKind::Normal, 10);
            gauge->Apply(RhythmTime{1}, -1);
            Require(Near(gauge->State().percent, 0) && !gauge->State().passed, "282% of a miss empties the gauge.");
            for (int note = 0; note < 4; ++note)
                gauge->Apply(RhythmTime{2 + note}, 1);
            Require(Near(gauge->State().percent, 72) && gauge->State().passed, "An empty Normal gauge recovers and passes.");
            for (int note = 0; note < 4; ++note)
                gauge->Apply(RhythmTime{6 + note}, 1);
            Require(Near(gauge->State().percent, 100), "HP stops at 100%.");
            gauge->Reset();
            Require(Near(gauge->State().percent, 30) && gauge->History().empty(), "Retry starts over.");
        }
        {
            const auto one = MakeHpGauge(HpGaugeKind::Normal, 1), none = MakeHpGauge(HpGaugeKind::Normal, 0);
            one->Apply({}, 1);
            none->Apply({}, 1);
            Require(one->State().passed && Near(one->State().percent, 100), "A chart of one note passes with it.");
            Require(!none->State().applicable && !none->State().passed, "A chart without notes has no HP.");
        }

        // Hard and Lunatic: fixed amounts, whatever the chart's length. A miss is recovered by 40 and by 100 notes.
        struct Lasting
        {
            HpGaugeKind kind;
            double decrease;
            int recovering;
        };
        for (const auto [kind, decrease, recovering] :
             std::array<Lasting, 2>{{{HpGaugeKind::Hard, 9, 40}, {HpGaugeKind::Lunatic, 18, 100}}})
            for (const std::size_t count : {50U, 1200U})
            {
                const auto gauge = MakeHpGauge(kind, count);
                Require(Near(gauge->State().percent, 100) && gauge->State().passed, "Hard and Lunatic start full.");
                gauge->Apply({}, 1);
                Require(Near(gauge->State().percent, 100) && gauge->History().empty(), "A full gauge stays full.");
                gauge->Apply(RhythmTime{1}, -1);
                Require(Near(gauge->State().percent, 100 - decrease), "A miss loses the gauge's own amount.");
                for (int note = 0; note < recovering - 1; ++note)
                    gauge->Apply(RhythmTime{2 + note}, 1);
                Require(gauge->State().percent < 100 - 1e-6, "One note short of the recovery is not full yet.");
                gauge->Apply(RhythmTime{500}, 1);
                Require(Near(gauge->State().percent, 100), "A miss is recovered by 40 notes on Hard and 100 on Lunatic.");
            }
        {
            const auto hard = MakeHpGauge(HpGaugeKind::Hard, Notes);
            for (int miss = 0; miss < 11; ++miss)
                hard->Apply(RhythmTime{miss}, -1);
            Require(Near(hard->State().percent, 1) && hard->State().passed, "Hard lasts eleven misses in a row.");
            hard->Apply(RhythmTime{11}, -1);
            Require(Near(hard->State().percent, 0) && !hard->State().passed, "The twelfth empties it: it is over.");
            const auto points = hard->History().size();
            for (int note = 0; note < 500; ++note)
                hard->Apply(RhythmTime{12 + note}, 1);
            Require(Near(hard->State().percent, 0) && !hard->State().passed && hard->History().size() == points,
                    "A gauge that ended does not recover.");
            hard->Reset();
            Require(Near(hard->State().percent, 100) && hard->State().passed, "Retry starts it again.");
            // Emptied to the last bit by fractional shares.
            for (int part = 0; part < 9; ++part)
                hard->Apply(RhythmTime{part}, -100.0 / 81.0);
            Require(!hard->State().passed && Near(hard->State().percent, 0), "Exactly empty is over, whatever the rounding.");
        }
        {
            // Parts settled at one time are one point of the curve.
            const auto gauge = MakeHpGauge(HpGaugeKind::Normal, 100);
            gauge->Apply(RhythmTime{5}, 0.5);
            gauge->Apply(RhythmTime{5}, 0.5);
            gauge->Apply(RhythmTime{9}, -1);
            Require(gauge->History().size() == 2 && Near(gauge->History()[0].percent, 31.8) && gauge->History()[1].time == RhythmTime{9},
                    "The curve keeps where each time ends.");
        }
        Require(MakeHpGauge(HpGaugeKind::Floating, 10) == nullptr && MakeHpGauge(HpGaugeKind::Legacy, 10) == nullptr,
                "Floating and Legacy are not gauges that count.");
        Require(HpGauges.front() == HpGaugeKind::Floating && PlayOptions{}.hpGauge == HpGaugeKind::Floating,
                "Floating is the default.");
        constexpr std::array InStoredOrder{HpGaugeKind::Legacy, HpGaugeKind::Floating, HpGaugeKind::Easy,
                                           HpGaugeKind::Normal, HpGaugeKind::Hard,     HpGaugeKind::Lunatic};
        for (std::size_t number = 0; number < InStoredOrder.size(); ++number)
            Require(static_cast<std::size_t>(InStoredOrder[number]) == number, "The stored numbers of the gauges never change.");
        Require(HpClearPercentOf(HpGaugeKind::Easy) == 60.0 && HpClearPercentOf(HpGaugeKind::Normal) == 60.0 &&
                    HpClearPercentOf(HpGaugeKind::Legacy) == 60.0,
                "Easy, Normal and the old gauge have a clear line.");
        Require(!HpClearPercentOf(HpGaugeKind::Hard) && !HpClearPercentOf(HpGaugeKind::Lunatic), "Hard and Lunatic have none.");
    }

    // Floating counts the four together: the play shows Lunatic, then Hard, then Normal; the result is the highest
    // that passed.
    void TestHpFloating()
    {
        {
            HpGaugeSet hp(HpGaugeKind::Floating, TimingNotes(200));
            Require(hp.States().size() == 4 && hp.Shown()->kind == HpGaugeKind::Lunatic && Near(hp.Shown()->percent, 100),
                    "Floating counts four gauges and shows Lunatic first.");
            Require(hp.ShownHistory().size() == 1 && hp.ShownHistory()[0].time == RhythmTime::min(),
                    "What the play shows starts with its first gauge.");
            for (NoteId id = 1; id <= 5; ++id)
                Settle(hp, id, false, id);
            Require(hp.Shown()->kind == HpGaugeKind::Lunatic && Near(hp.Shown()->percent, 10), "Five misses leave Lunatic 10%.");
            Settle(hp, 6, false, 6);
            Require(hp.Shown()->kind == HpGaugeKind::Hard && Near(hp.Shown()->percent, 46),
                    "When Lunatic is empty the play shows Hard, at the value it counted from the start.");
            for (NoteId id = 7; id <= 46; ++id)
                Settle(hp, id, true, id);
            Require(hp.Shown()->kind == HpGaugeKind::Hard && Near(hp.Shown()->percent, 55), "Lunatic does not come back.");
            Require(JudgedHpGauge(hp.States())->kind == HpGaugeKind::Hard, "The highest gauge that lasted decides.");
            for (NoteId id = 47; id <= 53; ++id)
                Settle(hp, id, false, id);
            Require(hp.Shown()->kind == HpGaugeKind::Normal && !hp.RanOut(),
                    "When Hard is empty too the play shows Normal and goes on.");
            const auto states = hp.States();
            Require(!StateOf(states, HpGaugeKind::Lunatic).passed && !StateOf(states, HpGaugeKind::Hard).passed,
                    "Lunatic and Hard are over.");
            Require(Near(hp.Shown()->percent, StateOf(states, HpGaugeKind::Normal).percent), "The shown value is Normal's own.");
            for (const HpShownPoint &point : hp.ShownHistory())
                Require(point.kind != HpGaugeKind::Easy && point.kind != HpGaugeKind::Floating, "Easy is never shown during the play.");
            Require(hp.ShownHistory()[6].kind == HpGaugeKind::Hard && hp.ShownHistory()[6].time == RhythmTime{6},
                    "The change of gauge is a point of what the play showed.");
            // Every miss so far: Normal 30 + 40 * 0.9 - 13 * 14.1 is below 0.
            for (NoteId id = 54; id <= 200; ++id)
                Settle(hp, id, true, id);
            Require(JudgedHpGauge(hp.States())->kind == HpGaugeKind::Normal && JudgedHpGauge(hp.States())->passed,
                    "Normal, back above its line, decides.");
            Require(hp.JudgedHistory().data() != nullptr && Near(hp.JudgedHistory().back().percent, hp.Shown()->percent),
                    "The result's curve is the deciding gauge's.");
            hp.Reset();
            Require(hp.Shown()->kind == HpGaugeKind::Lunatic && hp.ShownHistory().size() == 1, "Retry shows Lunatic again.");
        }
        {
            // 80 of 1200 missed evenly: Lunatic and Hard end, Normal stays below its line, Easy passes.
            constexpr std::size_t Notes = 1200;
            HpGaugeSet hp(HpGaugeKind::Floating, TimingNotes(Notes));
            for (std::size_t index = 0; index < Notes; ++index)
                Settle(hp, static_cast<NoteId>(index + 1), !MissedEvenly(index, Notes, 80), static_cast<std::int64_t>(index));
            const auto states = hp.States();
            const HpGaugeState *const judged = JudgedHpGauge(states);
            Require(judged->kind == HpGaugeKind::Easy && judged->passed && Near(judged->percent, 85),
                    "When Normal ends below its line the result is Easy's.");
            Require(hp.Shown()->kind == HpGaugeKind::Normal && Near(hp.Shown()->percent, 10),
                    "The play itself showed Normal to the end.");
        }
        {
            HpGaugeSet hp(HpGaugeKind::Floating, TimingNotes(20));
            for (NoteId id = 1; id <= 20; ++id)
                Settle(hp, id, false, id);
            const auto states = hp.States();
            Require(JudgedHpGauge(states)->kind == HpGaugeKind::Easy && !JudgedHpGauge(states)->passed,
                    "When every gauge failed the result is Easy's, failed.");
            Require(!hp.RanOut(), "Floating never ends a play.");
        }
        {
            // Hard always outlives Lunatic by the rules, so the choice with both over at once is checked on states.
            const std::array<HpGaugeState, 4> bothOver{{{HpGaugeKind::Lunatic, 0, true, false},
                                                        {HpGaugeKind::Hard, 0, true, false},
                                                        {HpGaugeKind::Normal, 12, true, false},
                                                        {HpGaugeKind::Easy, 40, true, false}}};
            Require(ShownHpGauge(bothOver)->kind == HpGaugeKind::Normal && JudgedHpGauge(bothOver)->kind == HpGaugeKind::Easy,
                    "With Lunatic and Hard over together the play shows Normal.");
            Require(ShownHpGauge({}) == nullptr && JudgedHpGauge({}) == nullptr, "No gauge, nothing shown or decided.");
        }
        {
            HpGaugeSet hard(HpGaugeKind::Hard, TimingNotes(40));
            for (NoteId id = 1; id <= 11; ++id)
                Settle(hard, id, false, id);
            Require(!hard.RanOut() && hard.States().size() == 1, "Hard alone counts one gauge.");
            Settle(hard, 12, false, 12);
            Require(hard.RanOut() && hard.Shown()->kind == HpGaugeKind::Hard && Near(hard.Shown()->percent, 0),
                    "A chosen Hard gauge that is empty ends the play.");
            for (NoteId id = 13; id <= 40; ++id)
                Settle(hard, id, true, id);
            Require(hard.RanOut() && !JudgedHpGauge(hard.States())->passed, "Recovering after 0 does not undo the failure.");
            HpGaugeSet normal(HpGaugeKind::Normal, TimingNotes(10));
            Settle(normal, 1, false, 1);
            Require(Near(normal.Shown()->percent, 0) && !normal.RanOut(), "An empty Normal gauge does not end the play.");
            HpGaugeSet legacy(HpGaugeKind::Legacy, TimingNotes(10));
            Settle(legacy, 1, false, 1);
            Require(legacy.States().empty() && !legacy.Shown() && legacy.ShownHistory().empty(),
                    "The gauge of the old records is not counted.");
            Require(!legacy.RanOut(), "So it never ends a play.");
        }
    }

    void TestHpSessionReplayAndClear()
    {
        const PatternDocument pattern = NotesHalfASecondApart(4);
        const auto owned = SessionWith(pattern, HpGaugeKind::Normal);
        auto &session = *owned;
        HpGaugeSet hp = CreateSessionHp(session);
        session.SetHp(&hp);
        for (const auto us : {0, 500'000, 1'000'000, 1'500'000})
            static_cast<void>(session.ProcessInput('C', InputEdge::Pressed, RhythmTime{us}));
        Require(Near(hp.Shown()->percent, 100), "HP clamps to 100.");
        session.RewindJudgements(RhythmTime{1'500'000});
        Require(Near(hp.Shown()->percent, 100), "Rewind replays earlier changes.");
        session.RewindJudgements(RhythmTime{500'000});
        Require(Near(hp.Shown()->percent, 75), "Rewind replays earlier changes, recovering discarded saturation.");
        session.RecordResume(RhythmTime{1'500'000}, RhythmTime{1'000'000});
        Require(Near(hp.Shown()->percent, 75), "Resume preserves HP.");
        static_cast<void>(session.Update(RhythmTime{3'000'000}));
        Require(Near(hp.Shown()->percent, 0) && !hp.Shown()->passed, "Three misses of four notes empty Normal.");
        auto result = session.TakeResult(PlayEndReason::Completed, RhythmTime{3'000'000});
        const auto &summary = result->Summary();
        Require(!summary.IsCleared() && summary.JudgedHp()->kind == HpGaugeKind::Normal && Near(summary.JudgedHp()->percent, 0),
                "The result includes the final judgement before clear evaluation.");
        Require(summary.hpHistory && Near(summary.hpHistory->back().percent, 0), "The result keeps the deciding gauge's curve.");
        session.Reset();
        Require(Near(hp.Shown()->percent, 30), "Retry resets the lent HP.");
        for (const auto us : {0, 500'000, 1'000'000, 1'500'000})
            static_cast<void>(session.ProcessInput('C', InputEdge::Pressed, RhythmTime{us}));
        Require(Near(hp.Shown()->percent, 100) && hp.Shown()->passed, "A full Normal gauge passes.");
        session.SetHp(nullptr);
    }

    void TestHpLongRuntime()
    {
        for (const auto type :
             {TaikoNoteType::Roll, TaikoNoteType::BigRoll, TaikoNoteType::Balloon, TaikoNoteType::DengDeng,
              TaikoNoteType::TickRoll, TaikoNoteType::BigTickRoll})
        {
            PlaySessionOptions options;
            options.play.hpGauge = HpGaugeKind::Normal;
            auto loaded = TaikoMode{options}.CreateSession(
                MakeLongPattern(type, {"HitCount=4", "TickDivision=8", "Action=Don"}));
            Require(loaded.Succeeded(), "HP long note must load.");
            auto &session = *loaded.session;
            HpGaugeSet hp = CreateSessionHp(session);
            session.SetHp(&hp);
            Require(session.PlayableNoteCount() == 1, "A long note counts as one HP unit.");
            static_cast<void>(session.ProcessInput('C', InputEdge::Pressed, {}));
            static_cast<void>(session.Update(RhythmTime{1'000'000}));
            Require(hp.Shown()->percent > 30 && hp.Shown()->percent <= 100,
                    "Partial count/tick recovery survives completion without non-timing MISS decrease.");
            session.RewindJudgements({});
            Require(Near(hp.Shown()->percent, 30), "Rewind before a long head restores the starting HP.");
            session.SetHp(nullptr);
        }
        PlaySessionOptions options;
        options.play.hpGauge = HpGaugeKind::Hard;
        const TaikoMode mode{options};
        auto loaded = mode.CreateSession(MakeLongPattern(TaikoNoteType::Buzz, {"TickDivision=8", "Action=Don"}));
        auto &session = *loaded.session;
        HpGaugeSet hp = CreateSessionHp(session);
        session.SetHp(&hp);
        static_cast<void>(session.ProcessInput('C', InputEdge::Pressed, {}));
        const auto head = hp.Shown()->percent;
        session.RetireRemaining(RhythmTime{100'000});
        Require(Near(hp.Shown()->percent, head), "Retirement preserves a settled Buzz head.");
        session.SetHp(nullptr);

        // GAME-05: a Buzz whose head was taken but whose ticks were all missed decreases its body share like a MISS.
        auto missedBody = mode.CreateSession(MakeLongPattern(TaikoNoteType::Buzz, {"TickDivision=8", "Action=Don"}));
        Require(missedBody.Succeeded(), "HP Buzz fixture must load.");
        auto &bodySession = *missedBody.session;
        HpGaugeSet bodyHp = CreateSessionHp(bodySession);
        bodySession.SetHp(&bodyHp);
        static_cast<void>(bodySession.ProcessInput('C', InputEdge::Pressed, {}));
        static_cast<void>(bodySession.ProcessInput('C', InputEdge::Released, RhythmTime{1}));
        static_cast<void>(bodySession.Update(RhythmTime{1'000'000}));
        Require(Near(bodyHp.Shown()->percent, 100 - 4.5), "A Buzz that took no body tick loses half a miss at completion.");
        bodySession.SetHp(nullptr);
    }

    void TestHpDeactivationAndHistory()
    {
        const PatternDocument pattern = NotesHalfASecondApart(4);
        auto owned = SessionWith(pattern, HpGaugeKind::Normal);
        auto &session = *owned;
        HpGaugeSet hp = CreateSessionHp(session);
        session.SetHp(&hp);
        session.SetResultInitialTime(RhythmTime{-2'000'000});
        for (const auto time : {0, 500'000})
            static_cast<void>(session.ProcessInput('C', InputEdge::Pressed, RhythmTime{time}));
        Require(Near(hp.Shown()->percent, 100) && !hp.JudgedHistory().empty(),
                "The gauge records real HP changes before deactivation.");
        const auto points = hp.JudgedHistory().size();
        session.RecordPause(RhythmTime{750'000}, true);
        session.Rewind(RhythmTime{750'000}, RhythmTime{500'000});
        session.RecordResume(RhythmTime{750'000}, RhythmTime{250'000});
        for (const auto time : {500'000, 1'000'000})
            static_cast<void>(session.ProcessInput('C', InputEdge::Pressed, RhythmTime{time}));
        session.RetireRemaining(RhythmTime{1'100'000});
        Require(!session.CanUseHp() && Near(hp.Shown()->percent, 100) && hp.JudgedHistory().size() == points,
                "Pause/Rewind freeze HP/history through replay, Resume and retirement.");
        auto result = session.TakeResult(PlayEndReason::Interrupted, RhythmTime{1'100'000});
        Require(!result->Summary().CanUseHp() && !result->Summary().IsCleared() && result->Summary().hpHistory,
                "Results preserve the pre-pause HP curve without clear eligibility.");
        Require(result->Summary().hpHistory->size() == points,
                "Results preserve the pre-pause HP curve without clear eligibility.");
        owned.reset();
        hp.Reset();
        Require(result->Summary().hpHistory->size() == points, "Result history owns its values.");
        owned = SessionWith(pattern, HpGaugeKind::Normal);
        auto &retry = *owned;
        HpGaugeSet retryHp = CreateSessionHp(retry);
        retry.SetHp(&retryHp);
        retry.RecordPause({}, true);
        retry.Reset();
        Require(retry.CanUseHp() && Near(retryHp.Shown()->percent, 30) && retryHp.JudgedHistory().empty(),
                "Retry re-enables HP and clears the old history.");
        retry.RecordPause({}, false);
        static_cast<void>(retry.ProcessInput('C', InputEdge::Pressed, {}));
        Require(retry.CanUseHp() && Near(retryHp.Shown()->percent, 75), "Debug pause retains its existing exception.");
        retry.Rewind(RhythmTime{250'000}, {});
        static_cast<void>(retry.Update(RhythmTime{3'000'000}));
        Require(!retry.CanUseHp() && Near(retryHp.Shown()->percent, 75), "Rewind alone disables HP without clearing its value.");
        retry.SetHp(nullptr);
    }

    // A chosen Hard or Lunatic gauge that runs out ends the play at that step (HP-01).
    void TestHpRunOut()
    {
        constexpr std::int64_t Notes = 16;
        const PatternDocument pattern = NotesHalfASecondApart(Notes);
        {
            const auto owned = SessionWith(pattern, HpGaugeKind::Hard);
            auto &session = *owned;
            HpGaugeSet hp = CreateSessionHp(session);
            session.SetHp(&hp);
            session.SetResultInitialTime(RhythmTime{-2'000'000});
            static_cast<void>(session.ProcessInput('C', InputEdge::Pressed, {}));
            MissEverything(session, Notes);
            Require(session.HpRanOut() && hp.RanOut(), "Twelve misses in a row empty a chosen Hard gauge.");
            Require(session.FinalizedNoteCount() == static_cast<std::size_t>(Notes),
                    "Every note left is settled when HP runs out.");
            const RhythmTime ranOutAt = *session.HpRanOutAt();
            Require(session.HpFailed(), "A play whose chosen gauge ran out has failed, before its result is taken.");
            // The first note was hit: the thirteenth is the twelfth miss, half a second apart.
            Require(ranOutAt > RhythmTime{12 * NoteGap} && ranOutAt < RhythmTime{13 * NoteGap},
                    "HP runs out at the step that judged the twelfth miss.");
            auto result = session.TakeResult(PlayEndReason::Completed, ranOutAt + RhythmDuration{1'000});
            const auto &summary = result->Summary();
            const auto counts = result->JudgementCounts();
            Require(summary.endReason == PlayEndReason::Completed && summary.CanUseHp() && !summary.IsCleared(),
                    "A play its gauge ended is completed and not cleared.");
            Require(summary.IsFailed() && summary.EndedByHp(), "It failed, where its gauge ended.");
            Require(summary.JudgedHp()->kind == HpGaugeKind::Hard && !summary.JudgedHp()->passed && Near(summary.JudgedHp()->percent, 0),
                    "Its result is the empty gauge's.");
            Require(summary.processedNotes + summary.unprocessedNotes == static_cast<std::size_t>(Notes) && summary.hpHistory &&
                        summary.hpHistory->back().time <= ranOutAt,
                    "The curve ends where the gauge did.");
            const auto &replay = *summary.replay;
            Require(StepTime(replay.log.Steps().back()) == ranOutAt, "The attempt's log ends with the step HP ran out at.");
            // The replay ends at the same step and gives the same result.
            const auto again = SessionWith(pattern, HpGaugeKind::Hard);
            const auto checked = RunCheckedReplay(*again, replay, *result);
            Require(std::holds_alternative<ReplayRun>(checked), "The replay of a play its gauge ended gives the same result.");
            // What plays the replay counts no HP, so its script says that the play failed.
            const auto scripted = SessionWith(pattern, HpGaugeKind::Hard);
            auto run = RunCheckedReplay(*scripted, replay, *result);
            Require(std::holds_alternative<ReplayRun>(run) && MakeReplayScript(summary, std::get<ReplayRun>(std::move(run))).failed,
                    "The replay's script says the play failed.");
            Require(std::get<ReplayRun>(checked).hpRanOutAt == ranOutAt && again->HpRanOut(),
                    "The replay's gauge runs out at the same step.");
            Require(std::get<ReplayRun>(checked).hpShown.back().percent == 0, "The replay shows the gauge empty at the end.");
            // A log that goes on after that step is not this play's.
            AttemptReplay longer = replay;
            static_cast<void>(longer.log.Add(AttemptClock{ranOutAt + RhythmDuration{10'000}, {}}));
            const auto longerSession = SessionWith(pattern, HpGaugeKind::Hard);
            const auto refused = RunCheckedReplay(*longerSession, longer, *result);
            Require(std::holds_alternative<ReplayProblem>(refused) && std::get<ReplayProblem>(refused) == ReplayProblem::ResultDiffers,
                    "A step after the one HP ran out at fails the check.");
        }
        {
            // After HP ran out nothing is judged or logged.
            const auto owned = SessionWith(pattern, HpGaugeKind::Lunatic);
            auto &session = *owned;
            HpGaugeSet hp = CreateSessionHp(session);
            session.SetHp(&hp);
            MissEverything(session, 6);
            Require(session.HpRanOut(), "Six misses in a row empty a chosen Lunatic gauge.");
            const auto steps = session.JudgedSteps().size();
            const auto late = session.ProcessInput('C', InputEdge::Pressed, RhythmTime{20 * NoteGap});
            static_cast<void>(session.Update(RhythmTime{21 * NoteGap}));
            Require(late.events.empty() && late.audioCues.empty() && session.JudgedSteps().size() == steps,
                    "A play that is over takes no step.");
            session.Reset();
            Require(!session.HpRanOut() && Near(hp.Shown()->percent, 100), "Retry starts the gauge again.");
            session.SetHp(nullptr);
        }
        {
            // Exactly twelve notes: the last one empties the gauge.
            const PatternDocument twelve = NotesHalfASecondApart(12);
            const auto owned = SessionWith(twelve, HpGaugeKind::Hard);
            auto &session = *owned;
            HpGaugeSet hp = CreateSessionHp(session);
            session.SetHp(&hp);
            MissEverything(session, 12);
            Require(session.HpRanOut() && session.FinalizedNoteCount() == 12, "The last note may be the one that empties the gauge.");
            Require(!session.TakeResult(PlayEndReason::Completed, RhythmTime{7'000'000})->Summary().IsCleared(),
                    "It is a failure all the same.");
            session.SetHp(nullptr);
        }
        {
            // HP that is off never ends the play: the pause menu, and Rewind.
            const auto owned = SessionWith(pattern, HpGaugeKind::Lunatic);
            auto &session = *owned;
            HpGaugeSet hp = CreateSessionHp(session);
            session.SetHp(&hp);
            session.RecordPause(RhythmTime{-1'000}, true);
            MissEverything(session, Notes);
            Require(!session.HpRanOut() && !hp.RanOut() && Near(hp.Shown()->percent, 100),
                    "After the pause menu the gauge neither counts nor ends the play.");
            Require(!session.HpFailed(), "A play whose HP is off does not fail.");
            const auto result = session.TakeResult(PlayEndReason::Completed, RhythmTime{9'000'000});
            Require(!result->Summary().CanUseHp() && !result->Summary().IsCleared(), "Such a play is neither cleared nor failed.");
            Require(!result->Summary().IsFailed(), "Its result is not a failure.");
            session.SetHp(nullptr);
        }
        {
            // Floating goes on to the end and falls back to Easy.
            const auto owned = SessionWith(pattern, HpGaugeKind::Floating);
            auto &session = *owned;
            HpGaugeSet hp = CreateSessionHp(session);
            session.SetHp(&hp);
            MissEverything(session, Notes);
            Require(!session.HpRanOut() && hp.Shown()->kind == HpGaugeKind::Normal, "Floating shows Normal and never ends the play.");
            Require(session.HpFailed(), "With no gauge passed, a Floating play has failed once it is over.");
            const auto result = session.TakeResult(PlayEndReason::Completed, RhythmTime{9'000'000});
            const auto &summary = result->Summary();
            Require(summary.hpGauges.size() == 4 && summary.JudgedHp()->kind == HpGaugeKind::Easy && !summary.IsCleared(),
                    "When every gauge of Floating failed the result is Easy's.");
            Require(summary.IsFailed() && !summary.EndedByHp(), "It failed at the chart's end, not where a gauge ended.");
            // The same play left early is no failure, and neither is one that cleared.
            PlayResultSummary left = summary;
            left.endReason = PlayEndReason::Interrupted;
            PlayResultSummary cleared = summary;
            cleared.hpGauges.back().passed = true;
            Require(!left.IsFailed() && !cleared.IsFailed() && cleared.IsCleared(),
                    "A play left early and a play that cleared did not fail.");
            const auto again = SessionWith(pattern, HpGaugeKind::Floating);
            const auto checked = RunCheckedReplay(*again, *summary.replay, *result);
            Require(std::holds_alternative<ReplayRun>(checked), "A Floating play's replay gives the same four gauges.");
            const auto &shown = std::get<ReplayRun>(checked).hpShown;
            Require(shown.front().kind == HpGaugeKind::Lunatic && shown.back().kind == HpGaugeKind::Normal,
                    "The replay shows the gauges the play showed.");
            session.SetHp(nullptr);
        }
    }

    namespace
    {
        // What one attempt left behind, to compare with the attempt before it.
        struct AttemptTrace
        {
            std::vector<HpShownPoint> shown;
            std::size_t steps{}, finalized{};
            std::optional<RhythmTime> ranOutAt;
        };
        bool SameTrace(const AttemptTrace &left, const AttemptTrace &right)
        {
            const auto samePoint = [](const HpShownPoint &a, const HpShownPoint &b) {
                return a.time == b.time && a.kind == b.kind && a.percent == b.percent;
            };
            const bool sameEnd = left.steps == right.steps && left.finalized == right.finalized && left.ranOutAt == right.ranOutAt;
            return sameEnd && std::ranges::equal(left.shown, right.shown, samePoint);
        }
        AttemptTrace TraceOf(const PlaySession &session, const HpGaugeSet &hp)
        {
            const auto shown = hp.ShownHistory();
            return {{shown.begin(), shown.end()}, session.JudgedSteps().size(), session.FinalizedNoteCount(), session.HpRanOutAt()};
        }
        // The same attempt `rounds` times on one session and one HpGaugeSet, every note missed, each begun by Retry.
        // Every round must be the first over again. The first round's trace and the milliseconds of all rounds.
        std::pair<AttemptTrace, double> MissedAgainAndAgain(const PatternDocument &pattern, const HpGaugeKind gauge,
                                                           const std::int64_t notes, const int rounds)
        {
            const auto owned = SessionWith(pattern, gauge);
            auto &session = *owned;
            HpGaugeSet hp = CreateSessionHp(session);
            session.SetHp(&hp);
            std::optional<AttemptTrace> first;
            const auto begin = std::chrono::steady_clock::now();
            for (int round = 0; round < rounds; ++round)
            {
                MissEverything(session, notes);
                AttemptTrace trace = TraceOf(session, hp);
                Require(!first || SameTrace(*first, trace), "Every retried attempt is the first one over again.");
                if (!first)
                    first = std::move(trace);
                session.Reset();
                const auto restarted = hp.ShownHistory();
                Require(!session.HpRanOut() && session.FinalizedNoteCount() == 0 && restarted.size() == 1,
                        "Retry leaves nothing of the attempt before it.");
            }
            const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;
            session.SetHp(nullptr);
            return {std::move(*first), spent.count()};
        }
        // A chart like the longest one seen: taps of every kind 98 ms apart with a long note in every sixteen.
        PatternDocument LongestChartLike(const std::int64_t notes)
        {
            constexpr std::array Taps{TaikoNoteType::Don, TaikoNoteType::Kat, TaikoNoteType::BigDon, TaikoNoteType::BigKat};
            constexpr std::array Longs{TaikoNoteType::Roll, TaikoNoteType::Balloon, TaikoNoteType::TickRoll, TaikoNoteType::Buzz};
            ChartBuilder chart;
            for (std::int64_t i = 0; i < notes; ++i)
            {
                const RhythmTime at{i * 98'000};
                const auto turn = static_cast<std::size_t>(i);
                if (i % 16 == 15)
                    chart.Long(Longs[turn / 16 % Longs.size()], at, at + RhythmDuration{90'000},
                               {"Action=Don", "HitCount=4", "TickDivision=64"});
                else
                    chart.Tap(Taps[turn % Taps.size()], at);
            }
            return chart.Pattern();
        }
        // The frame a chosen gauge runs out in, on a chart of `notes` notes that is missed from its first note: the
        // step that settles every note left, then the result. Milliseconds of each, and of the replay's check.
        void MeasureRunOut(const HpGaugeKind gauge, const std::int64_t notes)
        {
            using Milliseconds = std::chrono::duration<double, std::milli>;
            const PatternDocument pattern = LongestChartLike(notes);
            const auto owned = SessionWith(pattern, gauge);
            auto &session = *owned;
            HpGaugeSet hp = CreateSessionHp(session);
            session.SetHp(&hp);
            const auto total = session.PlayableNoteCount();
            Milliseconds step{};
            // A frame at 1000 fps until the gauge is empty; the last of them is the frame that ends the play.
            for (std::int64_t time = 0; !session.HpRanOut(); time += 1'000)
            {
                Require(time < 60'000'000, "A chart missed from the start empties a chosen gauge within its first notes.");
                const auto begin = std::chrono::steady_clock::now();
                static_cast<void>(session.Update(RhythmTime{time}));
                step = std::chrono::steady_clock::now() - begin;
            }
            const RhythmTime ranOutAt = *session.HpRanOutAt();
            Require(session.FinalizedNoteCount() == total, "The frame the gauge runs out in settles every note left.");
            auto begin = std::chrono::steady_clock::now();
            constexpr int LaterFrames = 10'000;
            for (int frame = 1; frame <= LaterFrames; ++frame)
                static_cast<void>(session.Update(ranOutAt + RhythmDuration{frame * 1'000LL}));
            const Milliseconds later = std::chrono::steady_clock::now() - begin;
            Require(session.JudgedSteps().empty() || StepTime(session.JudgedSteps().back().step) == ranOutAt,
                    "Frames after the play is over take no step.");
            begin = std::chrono::steady_clock::now();
            const auto result = session.TakeResult(PlayEndReason::Completed, ranOutAt + RhythmDuration{1'000});
            const Milliseconds taken = std::chrono::steady_clock::now() - begin;
            const auto &summary = result->Summary();
            Require(summary.processedNotes == total && summary.unprocessedNotes == 0 && !summary.IsCleared(),
                    "Every note of a play its gauge ended is processed, and the play failed.");
            Require(summary.maximumCombo == 0 && summary.accuracy == AccuracyScore{} && summary.score == 0,
                    "Nothing was hit: no combo, no accuracy, no score.");
            const auto again = SessionWith(pattern, gauge);
            begin = std::chrono::steady_clock::now();
            const auto checked = RunCheckedReplay(*again, *summary.replay, *result);
            const Milliseconds replayed = std::chrono::steady_clock::now() - begin;
            Require(std::holds_alternative<ReplayRun>(checked) && std::get<ReplayRun>(checked).hpRanOutAt == ranOutAt,
                    "The replay of the longest chart ends at the same step.");
            std::cout << std::format("HP run-out, {} of {} notes: ending frame {:.3f} ms, result {:.3f} ms, {} later frames "
                                     "{:.3f} ms, replay check {:.3f} ms\n",
                                     FindHpGauge(gauge)->name, total, step.count(),
                                     taken.count(), LaterFrames, later.count(), replayed.count());
            session.SetHp(nullptr);
        }
    } // namespace

    // Stress (HP-01.9, HP-01.11): Floating's changes of gauge, a chosen gauge ending the play and Retry, again and
    // again; then the frame that ends the play on a chart of the size of the longest one seen, 28,359 notes.
    void TestHpRunOutStress()
    {
        constexpr int Rounds = 300;
        constexpr std::int64_t Notes = 64;
        const PatternDocument pattern = NotesHalfASecondApart(Notes);
        {
            const auto [trace, milliseconds] = MissedAgainAndAgain(pattern, HpGaugeKind::Floating, Notes, Rounds);
            std::vector<HpGaugeKind> kinds;
            for (const HpShownPoint &point : trace.shown)
                if (kinds.empty() || kinds.back() != point.kind)
                    kinds.push_back(point.kind);
            Require(kinds == std::vector{HpGaugeKind::Lunatic, HpGaugeKind::Hard, HpGaugeKind::Normal},
                    "Floating shows Lunatic, then Hard, then Normal, each once.");
            Require(!trace.ranOutAt && trace.finalized == static_cast<std::size_t>(Notes), "Floating plays to the end.");
            std::cout << std::format("HP stress: Floating, {} attempts of {} notes {:.1f} ms\n", Rounds, Notes, milliseconds);
        }
        // Six misses empty Lunatic, twelve empty Hard; the notes are half a second apart.
        for (const auto &[gauge, misses] : {std::pair{HpGaugeKind::Lunatic, 6}, std::pair{HpGaugeKind::Hard, 12}})
        {
            const auto [trace, milliseconds] = MissedAgainAndAgain(pattern, gauge, Notes, Rounds);
            const RhythmTime lastMiss{(misses - 1) * NoteGap}, nextNote{misses * NoteGap};
            Require(trace.ranOutAt && *trace.ranOutAt > lastMiss && *trace.ranOutAt < nextNote,
                    "A chosen gauge ends the play at the step that judged its last miss.");
            Require(trace.finalized == static_cast<std::size_t>(Notes) && trace.shown.back().percent == 0,
                    "Every note left is settled and the gauge is shown empty.");
            std::cout << std::format("HP stress: {}, {} attempts ended at miss {} {:.1f} ms\n",
                                     FindHpGauge(gauge)->name, Rounds, misses, milliseconds);
        }
        constexpr std::int64_t LongestChart = 28'359;
        for (const auto notes : {LongestChart / 8, LongestChart / 2, LongestChart})
            MeasureRunOut(HpGaugeKind::Lunatic, notes);
        MeasureRunOut(HpGaugeKind::Hard, LongestChart);
    }

    void TestEmptyHpEligibility()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.notes.push_back({.position = {}, .keyType = 11, .actionType = 1}); // Unmatched head is ignored.
        auto loaded = TaikoMode{}.CreateSession(pattern);
        Require(loaded.Succeeded(), "Editor documents may contain no effective playable notes.");
        auto &session = *loaded.session;
        HpGaugeSet hp = CreateSessionHp(session);
        session.SetHp(&hp);
        Require(!session.CanEnterGameplay() && !session.CanUseHp() && !hp.Shown()->applicable,
                "An effectively empty chart is editor-only and excluded from HP.");
        Require(!hp.Shown()->passed && !hp.RanOut(), "An effectively empty chart is editor-only and excluded from HP.");
        static_cast<void>(session.Update(RhythmTime{1'000'000}));
        auto result = session.TakeResult(PlayEndReason::Completed, RhythmTime{1'000'000});
        Require(!result->Summary().CanUseHp() && !result->Summary().IsCleared(),
                "Empty tests cannot become HP clears.");
        session.SetHp(nullptr);
    }
} // namespace tests
