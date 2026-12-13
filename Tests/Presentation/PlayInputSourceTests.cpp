#include "GameFlow/Submodules/KeyboardInputSource.h"
#include "Mode/Submodules/PlaySession.h"
#include "Taiko/TaikoMode.h"
#include "Time/RhythmTimer.h"
#include "../TestFailureReporting.h"
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <optional>
#include <stdexcept>
#include <variant>
#include <vector>

using namespace PhantomCore;

namespace PhantomCore
{
struct InputStateTestAccess
{
    static void Begin(InputState &input) { input.BeginUpdate(); }
    static void Set(InputState &input, std::uint16_t key, bool down, std::int64_t ticks) { input.SetKey(key, down, ticks); }
};
} // namespace PhantomCore

namespace
{
    void Check(const bool value, const char *message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    constexpr PhysicalKey DonKey = 'C', OtherDonKey = 'M', KatKey = 'D', UnmappedKey = 'Q';
    constexpr std::int64_t Second = 1'000'000;

    // A key edge at a QPC time. The fixture's clock ticks once a microsecond from chart time 0, so it is also the time.
    struct Edge
    {
        std::int64_t ticks{};
        PhysicalKey key{};
        bool down{};
    };

    // What the source handed on, in order.
    struct Received
    {
        bool pressed{};
        std::size_t events{};
    };

    // A Taiko session with the clock running from chart time 0, played through a KeyboardInputSource.
    class Fixture final : private IPlayStepReceiver
    {
      public:
        // One whole note lasts four seconds (60 BPM).
        explicit Fixture(std::vector<PatternNote> notes)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 60;
            pattern.notes = std::move(notes);
            auto loaded = TaikoMode{}.CreateSession(pattern);
            Check(loaded.Succeeded(), "The input source fixture must load.");
            session_ = std::move(loaded.session);
            timer_.Start(0, Second, RhythmTime{});
        }
        // Keys that change while nothing is judged (Loading, Pause): only the snapshot knows them.
        void Unjudged(const std::initializer_list<Edge> edges) { Begin(edges); }
        // One frame judged to its end.
        void Frame(const std::initializer_list<Edge> edges, const std::int64_t until)
        {
            Begin(edges);
            Judge(0, edges.size(), edges.size(), until);
        }
        // One part of the frame Begin filled.
        void Judge(const std::size_t first, const std::size_t end, const std::size_t heldBefore, const std::int64_t until)
        {
            source_.Judge({input_, first, end, heldBefore, timer_, startTicks, RhythmTime{until}}, *session_, *this);
        }
        void Begin(const std::initializer_list<Edge> edges)
        {
            InputStateTestAccess::Begin(input_);
            for (const auto &edge : edges)
                InputStateTestAccess::Set(input_, edge.key, edge.down, edge.ticks);
        }
        // The steps so far, as a replay keeps them; ends the attempt.
        [[nodiscard]] std::vector<AttemptStep> TakeSteps()
        {
            const auto result = session_->TakeResult(PlayEndReason::Interrupted, {});
            const auto steps = result->Summary().replay.value().log.Steps();
            return {steps.begin(), steps.end()};
        }
        [[nodiscard]] const PlayKeyState &Keys() const noexcept { return source_.Keys(); }
        [[nodiscard]] const PlaySession &Session() const noexcept { return *session_; }

        std::int64_t startTicks{};
        std::vector<Received> received;

      private:
        void Receive(const NoteProcessResult result, const bool keyPressed) override
        {
            received.push_back({keyPressed, result.events.size()});
        }
        std::unique_ptr<PlaySession> session_;
        RhythmTimer timer_;
        InputState input_;
        KeyboardInputSource source_;
    };

    [[nodiscard]] PatternNote Don(const std::int64_t numerator, const std::int64_t denominator)
    {
        return {.position = {0, {numerator, denominator}}, .keyType = 1};
    }
    // A Don Buzz from 1 s to 2 s with a tick each 1/16 (0.25 s).
    [[nodiscard]] std::vector<PatternNote> Buzz()
    {
        return {{.position = {0, {1, 4}}, .keyType = 17, .actionType = 1, .extraData = {"Action=Don", "TickDivision=16"}},
                {.position = {0, {2, 4}}, .keyType = 17, .actionType = 2}};
    }
    [[nodiscard]] PhysicalKeySet Keys(const std::initializer_list<PhysicalKey> keys)
    {
        PhysicalKeySet set;
        for (const auto key : keys)
            set.Insert(key);
        return set;
    }
    [[nodiscard]] bool IsInput(const AttemptStep &step, const std::int64_t time, const PhysicalKey key, const InputEdge edge)
    {
        const auto *input = std::get_if<AttemptInput>(&step);
        return input != nullptr && input->time == RhythmTime{time} && std::pair{input->key, input->edge} == std::pair{key, edge};
    }
    [[nodiscard]] bool IsClock(const AttemptStep &step, const std::int64_t time, const PhysicalKeySet &held)
    {
        const auto *clock = std::get_if<AttemptClock>(&step);
        return clock != nullptr && clock->time == RhythmTime{time} && clock->heldKeys == held;
    }

    // Two keys of one frame: the clock runs to just before the first one only, each key at its own time, then to the end.
    void TestFrameOrder()
    {
        Fixture play({Don(1, 4), Don(2, 4)});
        play.Frame({{Second, DonKey, true}, {Second + 10, DonKey, false}, {2 * Second, OtherDonKey, true}}, 2 * Second + 500);
        Check(play.received.size() == 5, "A frame is one clock step, its keys and one clock step.");
        Check(!play.received[0].pressed && play.received[1].pressed && !play.received[2].pressed && play.received[3].pressed &&
                  !play.received[4].pressed,
              "Only a key press is handed on as a press.");
        Check(play.Session().FinalizedNoteCount() == 2 && play.Session().AccuracyRate() == 1.0,
              "Both keys must be judged at their own time, not at the frame's.");
        const auto steps = play.TakeSteps();
        Check(steps.size() == 3 && IsInput(steps[0], Second, DonKey, InputEdge::Pressed) &&
                  IsInput(steps[1], Second + 10, DonKey, InputEdge::Released) &&
                  IsInput(steps[2], 2 * Second, OtherDonKey, InputEdge::Pressed),
              "The clock steps of keys the inputs already tell leave nothing in the log.");
    }

    // A note the clock passes before a late key of the same frame is missed first.
    void TestClockBeforeKey()
    {
        Fixture play({Don(1, 4), Don(2, 4)});
        play.Frame({{2 * Second, DonKey, true}}, 2 * Second + 500);
        const auto steps = play.TakeSteps();
        Check(steps.size() == 2 && IsClock(steps[0], 2 * Second - 1, {}) && IsInput(steps[1], 2 * Second, DonKey, InputEdge::Pressed),
              "The clock must reach one microsecond before the first key, with that key not held yet.");
    }

    // Keys that changed while nothing was judged are known only from the snapshot, with the frame's own edges undone.
    void TestHeldFromBefore()
    {
        Fixture play(Buzz());
        play.startTicks = 500'000;
        play.Unjudged({{100'000, KatKey, true}});
        // The Don press comes before the clock's start: it is held, not judged.
        play.Frame({{400'000, DonKey, true}, {900'000, KatKey, false}}, 950'000);
        auto steps = play.TakeSteps();
        Check(steps.size() == 2 && IsClock(steps[0], 899'999, Keys({DonKey, KatKey})) &&
                  IsInput(steps[1], 900'000, KatKey, InputEdge::Released),
              "Keys held since before the clock's start must be held, not pressed.");
    }

    // ESC: later keys are not judged, and the held keys are the ones before ESC, so a release after it cannot fail the
    // Buzz tick at the exit time.
    void TestExit()
    {
        constexpr std::int64_t exit = 1'500'000;
        Fixture play(Buzz());
        play.Frame({{Second, DonKey, true}}, Second + 500);
        play.Begin({{exit, VK_ESCAPE, true}, {exit + 1, DonKey, false}, {exit + 2, KatKey, true}});
        play.Judge(0, 0, 0, exit);
        const auto &accuracy = play.Session().Gear().Lanes().front().Notes().front().Accuracy();
        Check(accuracy.acceptedTicks == 2, "Both Buzz ticks up to ESC must be accepted, the one at its time included.");
        const auto steps = play.TakeSteps();
        Check(steps.size() == 2 && IsInput(steps[0], Second, DonKey, InputEdge::Pressed) && IsClock(steps[1], exit, Keys({DonKey})),
              "The last clock step must hold the keys held before ESC, and nothing after ESC may be judged.");
    }

    // A control key inside a frame splits it: the clock runs to just before it, also after a key of the same part.
    void TestSplitFrame()
    {
        Fixture play({Don(1, 4), Don(2, 4), Don(3, 4)});
        play.Begin({{Second, DonKey, true}, {2 * Second + 200'000, VK_SPACE, true}, {3 * Second, OtherDonKey, true}});
        play.Judge(0, 1, 1, 2 * Second + 200'000 - 1);
        Check(play.Session().FinalizedNoteCount() == 2, "The part before the control key must miss the note it passed.");
        play.Judge(2, 3, 3, 3 * Second);
        const auto steps = play.TakeSteps();
        Check(steps.size() == 3 && IsInput(steps[0], Second, DonKey, InputEdge::Pressed) &&
                  IsClock(steps[1], 2 * Second + 200'000 - 1, Keys({DonKey})) &&
                  IsInput(steps[2], 3 * Second, OtherDonKey, InputEdge::Pressed),
              "Each part must judge its own events once, with the keys of its own end.");
    }

    // A key no binding uses is neither judged nor a reason to run the clock in the middle of a frame.
    void TestUnmappedKey()
    {
        Fixture play({Don(1, 4)});
        play.Frame({{Second, UnmappedKey, true}}, Second + 500);
        Check(play.received.size() == 1 && play.TakeSteps().empty(), "An unmapped key must leave one clock step and no log.");
        Check(play.Keys().held.Empty() && play.Keys().pressed.Empty(), "An unmapped key must not be lit.");
    }

    // The keys to light follow the snapshot: a tap inside one frame is pressed but no longer held.
    void TestKeys()
    {
        Fixture play({Don(3, 4)});
        play.Unjudged({{1, KatKey, true}});
        play.Frame({{10, DonKey, true}, {11, DonKey, false}}, 500);
        Check(play.Keys().held == Keys({KatKey}) && play.Keys().pressed == Keys({DonKey}),
              "A tap inside one frame must show its press and not stay held.");
        play.Frame({}, 1'000);
        Check(play.Keys().held == Keys({KatKey}) && play.Keys().pressed.Empty(), "A press shows in its own frame only.");
        play.Frame({{1'100, KatKey, false}}, 1'200);
        Check(play.Keys().held.Empty(), "A released key must go out.");
    }
} // namespace

int main()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        TestFrameOrder();
        TestClockBeforeKey();
        TestHeldFromBefore();
        TestExit();
        TestSplitFrame();
        TestUnmappedKey();
        TestKeys();
        std::puts("Play input source: frame order, held keys, ESC, split frames, unmapped and lit keys passed.");
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "PLAY INPUT SOURCE TEST FAILED: %s\n", error.what());
        return 1;
    }
}
