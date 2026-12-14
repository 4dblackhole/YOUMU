#include <Windows.h>
#include <Psapi.h>
#include "CanvasQueries.h"
#include "GameFlow/GameplayReplay.h"
#include "GameFlow/GameplayRetry.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "GameScene/ResultScene/ResultScene.h"
#include "GameScene/RhythmTestScene/RhythmTestScene.h"
#include "Mode/Replay/AutoPlay.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "Records/LocalOffsetStore.h"
#include "ScopedTestFolder.h"
#include "Taiko/TaikoMode.h"
#include "TestAssets.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include "../TestFailureReporting.h"

using namespace PhantomCore;

namespace PhantomCore
{
struct InputStateTestAccess
{
    static void Begin(InputState &input) { input.BeginUpdate(); }
    static void Press(InputState &input, std::uint16_t key, std::int64_t ticks) { input.SetKey(key, true, ticks); }
    static void Release(InputState &input, std::uint16_t key, std::int64_t ticks) { input.SetKey(key, false, ticks); }
    static void Pointer(InputState &input, float x, float y)
    { input.SetMousePosition(static_cast<std::int32_t>(x), static_cast<std::int32_t>(y), true); }
    static void Button(InputState &input, bool down) { input.SetMouseButton(MouseButton::Left, down, 1); }
};
} // namespace PhantomCore

// The production result screen, play Scene and Replay button together on a hidden engine window: from a result into its
// replay and back, as YOUMUGame wires them. What the replay judges is GameplayPauseTests' and the logic tests' matter.
namespace
{
    void Check(const bool value, const char *message)
    {
        if (value)
            return;
        std::fprintf(stderr, "CHECK FAILED: %s\n", message);
        throw std::runtime_error(message);
    }

    // A quiet tone, 48 kHz mono PCM.
    void WriteMusic(const std::filesystem::path &path, const std::uint32_t seconds)
    {
        std::ofstream wav(path, std::ios::binary);
        const auto integer = [&wav](const std::uint32_t value, const int bytes)
        {
            for (int byte = 0; byte < bytes; ++byte)
                wav.put(static_cast<char>((value >> (8 * byte)) & 255));
        };
        constexpr std::uint32_t Rate = 48'000;
        const std::uint32_t dataBytes = Rate * seconds * 2;
        wav.write("RIFF", 4);
        integer(36 + dataBytes, 4);
        wav.write("WAVEfmt ", 8);
        integer(16, 4);
        integer(1, 2);
        integer(1, 2);
        integer(Rate, 4);
        integer(Rate * 2, 4);
        integer(2, 2);
        integer(16, 2);
        wav.write("data", 4);
        integer(dataBytes, 4);
        for (std::uint32_t sample = 0; sample < Rate * seconds; ++sample)
            integer(sample / 100 % 2 == 0 ? 300U : 0xFED4U, 2);
    }

    [[nodiscard]] std::size_t PrivateBytes()
    {
        PROCESS_MEMORY_COUNTERS_EX counters{};
        counters.cb = sizeof(counters);
        Check(GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                                   sizeof(counters)) != FALSE, "The process memory can be read.");
        return counters.PrivateUsage;
    }

    class SongSelectStub final : public GameScene
    {
      public:
        void Initialize(const EngineServices &) override {}
        void Update(const UpdateContext &, SceneManager &) override {}
        void Render(const RenderContext &) override {}
    };

    class ReplayClient final : public IGameClient
    {
        // One after another; each starts and ends on the result screen unless it says so.
        enum class Step
        {
            ToTheEnd,       // Plays to its end while keys of every kind are pressed.
            StopAndJump,    // Space, Left, Right, then Esc.
            BackAtOnce,     // Esc in the replay's first frame, its sounds still loading.
            Repeats,        // Replay and Esc again and again.
            ChangedChart,   // The button says why it does not play.
            MissingMusic,   // Plays without its music.
            AutoPlay,       // Its own name, and Back leads to song select.
            Done
        };

      public:
        explicit ReplayClient(bool &verified) : verified_(verified) {}
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig config;
            config.showWindow = false;
            config.audio.preferredBackend = AudioOutputBackend::NoSound;
            return config;
        }
        void Initialize(const EngineServices &services) override
        {
            visuals_.Initialize(services.visual2DRendering, {1280, 720});
            theme_.Refresh(skins_, visuals_);
            services_.emplace(services);
            WriteChart();
            WriteMusic(music_, 6);
            store_.Set({chart_, {}, music_, "Taiko"});
            auto played = Play();
            played_ = played.get();
            results_.PutPlayed(std::move(played));
            scenes_.Initialize(*services_);
            Check(scenes_.RegisterScene<SongSelectStub>(std::string(LobbySceneId), SceneRetention::KeepAlive),
                  "Register the song select stub.");
            Check(scenes_.RegisterScene<RhythmTestScene>(std::string(RhythmTestSceneId), SceneRetention::DestroyOnExit,
                                                         std::ref(store_), std::ref(playback_), std::ref(workers_),
                                                         std::ref(visuals_), std::cref(skins_), std::cref(theme_),
                                                         std::cref(assets_), false, std::ref(texts_),
                                                         std::ref(results_)),
                  "Register the play Scene.");
            Check(scenes_.RegisterScene(std::string(ResultSceneId), SceneRetention::DestroyOnExit,
                                        [this] { return NewResultScene(); }),
                  "Register the result Scene.");
            Check(scenes_.Start(ResultSceneId), "The result screen starts.");
        }
        bool Update(const UpdateContext &context) override
        {
            constexpr double TimeoutSeconds = 120;
            if (context.totalSeconds >= TimeoutSeconds)
                std::fprintf(stderr, "Replay scene timeout: step=%d phase=%d scene=%s frames=%d screens=%d\n",
                             static_cast<int>(step_), phase_, std::string(scenes_.CurrentSceneId()).c_str(), frames_,
                             resultScreens_);
            Check(context.totalSeconds < TimeoutSeconds, "The replay scene checks timed out.");
            InputStateTestAccess::Begin(input_);
            // Every frame starts with the pointer outside the window, so the one that lifts the button places it again.
            InputStateTestAccess::Pointer(input_, pointer_.x, pointer_.y);
            InputStateTestAccess::Button(input_, false);
            ticks_ = context.audio.CaptureClockSnapshot().performanceCounterTicks;
            now_ = context.totalSeconds;
            ++frames_;
            Check(!Shown("Pause.Panel"), "A replay never opens the pause menu.");
            try
            {
                Run();
                static_cast<void>(scenes_.Update({context.deltaSeconds, context.totalSeconds, context.updateIndex,
                                                  input_, context.audio, context.performance}));
            }
            catch (const std::exception &error)
            {
                std::fprintf(stderr, "Step %d phase %d frame %d: %s\n", static_cast<int>(step_), phase_, frames_,
                             error.what());
                throw;
            }
            if (step_ == Step::Done)
            {
                verified_ = true;
                return false;
            }
            playback_.Update();
            visuals_.Update(context.deltaSeconds);
            return true;
        }
        void Render(const RenderContext &context) override
        {
            scenes_.Render(context);
            visuals_.Render(context);
        }
        void OnResize(const std::uint32_t width, const std::uint32_t height) override
        {
            visuals_.OnResize(width, height);
            scenes_.OnResize(width, height);
        }
        void Shutdown() noexcept override
        {
            scenes_.Shutdown();
            results_.StopMusic();
            playback_.StopAll();
            visuals_.Shutdown();
        }

      private:
        static constexpr std::array<std::uint16_t, 9> PlayKeys{
            'C', 'D', 'K', 'M', VK_OEM_PLUS, VK_OEM_MINUS, VK_F9, VK_RETURN, VK_UP};
        static constexpr int RepeatRounds = 90;
        // Over the 40 rounds measured: wider than the 28 MB a reading swings by, narrower than 1 MB lost a round.
        static constexpr std::size_t MaximumGrowth = 40U << 20;

        // 120 BPM: Don 0 s, Kat 0.5 s, Don 1.0 s, Kat 1.5 s.
        void WriteChart() const
        {
            std::ofstream(chart_, std::ios::binary) << "Version: 1\nPattern Name: Replay\nMode: Taiko\nBase BPM: 120\n"
                                                       "[Pattern]\n0/1,1,0\n1/4,2,0\n1/2,1,0\n3/4,2,0\n";
        }
        // An attempt on the chart's file: a pause, a Rewind, one MISS, then its end.
        [[nodiscard]] std::unique_ptr<IPlayResult> Play()
        {
            const auto loaded = TaikoMode{}.LoadSession(chart_);
            Check(loaded.Succeeded(), "The replay chart loads.");
            auto &session = *loaded.session;
            const auto gauge = CreateSessionHpGauge(session);
            session.SetHpGauges(std::array{std::ref(*gauge)});
            constexpr RhythmTime Start{-1'000'000}, Paused{800'000}, Rewound{300'000}, End{2'500'000};
            session.SetResultInitialTime(Start);
            const auto tap = [&session](const PhysicalKey key, const RhythmTime at)
            {
                static_cast<void>(session.ProcessInput(key, InputEdge::Pressed, at));
                static_cast<void>(session.ProcessInput(key, InputEdge::Released, at + RhythmDuration{30'000}));
            };
            tap('C', RhythmTime{4'000});
            tap('D', RhythmTime{510'000});
            static_cast<void>(session.Update(Paused));
            session.RecordPause(Paused, true);
            session.Rewind(Paused, Rewound);
            tap('D', RhythmTime{495'000});
            tap('C', RhythmTime{1'000'000});
            static_cast<void>(session.Update(End));
            return session.TakeResult(PlayEndReason::Completed, End, {});
        }

        [[nodiscard]] std::unique_ptr<GameScene> NewResultScene()
        {
            auto taken = results_.Take();
            Check(taken.result != nullptr, "The result screen has a result to show.");
            Check(taken.recorded == (resultScreens_ > 0), "Only the play's own first result screen saves a record.");
            ++resultScreens_;
            shownResult_ = taken.result.get();
            const auto launch = store_.Snapshot();
            ResultViewContext display{L"Replay fixture", L"Regression", launch.IsValid()};
            Check(GameplayReplay::HasReplay(*taken.result, taken.record),
                  "A result keeps its replay from screen to screen.");
            auto replay = std::make_unique<GameplayReplay>(store_, workers_, texts_, std::move(taken.record),
                                                           launch.effectPath);
            auto retry = std::make_unique<GameplayRetry>(store_, launch, workers_, folder_.Path() / "offsets.ini");
            auto scene = std::make_unique<ResultScene>(std::move(taken.result), visuals_, texts_, skins_, theme_,
                                                       records_, std::move(display), std::move(retry), ResultMusic{},
                                                       std::move(replay));
            resultScene_ = scene.get();
            return scene;
        }

        [[nodiscard]] bool OnResult() const { return scenes_.CurrentSceneId() == ResultSceneId; }
        [[nodiscard]] bool InReplay() const { return scenes_.CurrentSceneId() == RhythmTestSceneId; }
        [[nodiscard]] const Visual2DNode *Shown(const std::string_view name) const
        {
            const auto *node = FindOnCanvases(visuals_, name);
            for (const auto *at = node; at != nullptr; at = at->Parent())
                if (!at->IsVisible())
                    return nullptr;
            return node;
        }
        [[nodiscard]] std::wstring TextOf(const std::string_view name) const
        {
            const auto *node = FindOnCanvases(visuals_, name);
            const auto *text = node != nullptr ? node->GetComponent<TextVisualComponent>() : nullptr;
            if (text == nullptr)
                throw std::runtime_error("A label is missing.");
            return std::wstring(text->Text());
        }
        // One click of a named button: down in this frame, up in the next (Update lifts the button).
        void Click(const std::string_view name)
        {
            const auto *canvas = FindCanvasWith(visuals_, name);
            const auto *button = canvas != nullptr ? FindNamedNode(canvas->Root(), name) : nullptr;
            if (button == nullptr)
                throw std::runtime_error("A button is missing.");
            const auto bounds = button->BoundsInCanvas();
            const auto window = services_->window.ClientSize();
            const float scale = static_cast<float>(window.height) / canvas->LogicalSize().height;
            pointer_ = {(canvas->LogicalSize().width * 0.5F + bounds.x + bounds.width * 0.5F) * scale,
                        (canvas->LogicalSize().height * 0.5F - bounds.y - bounds.height * 0.5F) * scale};
            InputStateTestAccess::Pointer(input_, pointer_.x, pointer_.y);
            InputStateTestAccess::Button(input_, true);
        }
        void Press(const std::uint16_t key)
        {
            InputStateTestAccess::Press(input_, key, ticks_);
            InputStateTestAccess::Release(input_, key, ticks_ + 1);
        }
        void Next(const Step step)
        {
            step_ = step;
            phase_ = frames_ = 0;
        }
        void NextPhase()
        {
            ++phase_;
            frames_ = 0;
        }
        // On the result screen: presses Replay once it has been drawn; true once the replay runs with its controls.
        [[nodiscard]] bool EnterReplay()
        {
            if (OnResult())
            {
                Check(!resultScene_->LaunchError().IsShown(), "A replay that fits the chart opens.");
                if (frames_ % 30 == 3)
                    Click("Result.Replay");
                return false;
            }
            Check(InReplay(), "The Replay button leads to the play Scene.");
            return Shown("Replay.Strip") != nullptr;
        }
        void CheckReturned() const
        {
            Check(OnResult() && shownResult_ == played_, "Leaving a replay shows the very result it was started from.");
        }

        void Run()
        {
            switch (step_) // style-allow(enum-switch): the test's own script.
            {
            case Step::ToTheEnd: return PlayToTheEnd();
            case Step::StopAndJump: return StopAndJump();
            case Step::BackAtOnce: return BackAtOnce();
            case Step::Repeats: return Repeat();
            case Step::ChangedChart: return ChangeChart();
            case Step::MissingMusic: return LoseMusic();
            case Step::AutoPlay: return PlayItself();
            case Step::Done: return;
            }
        }

        void PlayToTheEnd()
        {
            if (phase_ == 0)
            {
                if (EnterReplay())
                    NextPhase();
                return;
            }
            if (OnResult())
            {
                CheckReturned();
                Check(frames_ > 10, "The replay played before it ended.");
                return Next(Step::StopAndJump);
            }
            if (frames_ == 1)
            {
                Check(!Shown("Hud.GameProgress"), "The replay's bar stands in the progress bar's place.");
                Check(!Shown("Gameplay.Skip"), "A replay has no SKIP.");
                Check(TextOf("Replay.Tag.Text") == texts_.Get("Replay.tag"), "The plate names the replay.");
            }
            // The player's keys, the local offset, the Debug freeze and the restart key held: none is a replay's.
            for (const std::uint16_t key : PlayKeys)
                Press(key);
            InputStateTestAccess::Press(input_, VK_OEM_3, ticks_);
        }

        void StopAndJump()
        {
            constexpr int StillFrames = 40;
            switch (phase_)
            {
            case 0:
                InputStateTestAccess::Release(input_, VK_OEM_3, ticks_);
                if (!EnterReplay())
                    return;
                Press(VK_SPACE);
                return NextPhase();
            case 1:
                if (frames_ == 3)
                    stoppedAt_ = TextOf("Replay.Time");
                if (frames_ < StillFrames)
                    return;
                Check(TextOf("Replay.Time") == stoppedAt_ && InReplay(), "A stopped replay stands still.");
                Press(VK_RIGHT); // Longer than the chart: to its end, still stopped.
                return NextPhase();
            case 2:
                if (frames_ < StillFrames)
                    return;
                Check(InReplay(), "Going to the end while stopped does not leave.");
                Check(TextOf("Replay.Time") == TextOf("Replay.Length"), "The time is the end's.");
                Press(VK_LEFT);
                return NextPhase();
            case 3:
                if (frames_ < 3)
                    return;
                Check(TextOf("Replay.Time") != TextOf("Replay.Length"), "And back to the start.");
                Press(VK_SPACE);
                Press(VK_ESCAPE); // Esc wins over everything else in its frame.
                return NextPhase();
            default:
                if (frames_ < 3)
                    return;
                CheckReturned();
                return Next(Step::BackAtOnce);
            }
        }

        void BackAtOnce()
        {
            if (phase_ == 0)
            {
                if (frames_ == 3)
                    Click("Result.Replay");
                if (!InReplay())
                    return;
                Check(!Shown("Replay.Strip"), "The sounds are still loading in the first frame.");
                Press(VK_ESCAPE);
                return NextPhase();
            }
            if (frames_ < 3)
                return;
            CheckReturned();
            Next(Step::Repeats);
        }

        void Repeat()
        {
            if (phase_ % 2 == 0)
            {
                if (!EnterReplay())
                    return;
                if (phase_ % 4 == 2)
                    Press(VK_RIGHT); // Every other round leaves while the music is being prepared again.
                Press(VK_ESCAPE);
                return NextPhase();
            }
            if (frames_ < 3)
                return;
            CheckReturned();
            const auto released = [this] { return playback_.PlaybackCount() == 0; };
            if (!released())
                return Check(frames_ < 600, "Leaving a replay lets go of its voices.");
            const int round = phase_ / 2;
            // The first rounds fill what is kept for the whole run: images and sounds at once, the memory pools of the
            // engine and the driver over some 50 rounds. After that a reading swings but stays level (300 rounds), so the lowest of ten rounds is compared with the lowest of the last ten.
            constexpr int WarmUp = 6, PoolsFull = 50, Window = 10;
            if (round == WarmUp)
            {
                canvases_ = visuals_.CanvasCount();
                leases_ = visuals_.LiveLeases();
            }
            if (round >= PoolsFull && round < PoolsFull + Window)
                bytes_ = std::min(bytes_, PrivateBytes());
            if (round >= RepeatRounds - Window)
                lastBytes_ = std::min(lastBytes_, PrivateBytes());
            if (round > WarmUp)
                Check(visuals_.CanvasCount() == canvases_ && visuals_.LiveLeases() == leases_,
                      "Each round ends with the Canvases and images of the one before.");
            if (round + 1 < RepeatRounds)
                return NextPhase();
            std::printf("Replay opened and left %d times: %zu canvases, %zu leases, %.1f MB after 50 -> %.1f MB\n",
                        RepeatRounds, canvases_, leases_, static_cast<double>(bytes_) / 1048576.0,
                        static_cast<double>(lastBytes_) / 1048576.0);
            Check(lastBytes_ < bytes_ + MaximumGrowth, "Repeated replays do not grow the memory.");
            Next(Step::ChangedChart);
        }

        void ChangeChart()
        {
            if (phase_ == 0)
            {
                std::ofstream(chart_, std::ios::binary | std::ios::app) << "--\n0/1,1,0\n";
                return NextPhase();
            }
            Check(OnResult(), "A replay that does not fit the chart keeps the result on screen.");
            if (frames_ == 3)
                Click("Result.Replay");
            if (!resultScene_->LaunchError().IsShown())
                return;
            const auto &shown = resultScene_->LaunchError().Text();
            Check(shown.kind == texts_.Get("Result.replayFailed") && shown.cause == texts_.Get("Replay.chartChanged"),
                  "The line says the chart was changed, in the player's language.");
            CheckReturned();
            // The chart as it was: the same button, the same screen, plays again.
            WriteChart();
            std::filesystem::remove(music_);
            Next(Step::MissingMusic);
        }

        void LoseMusic()
        {
            if (phase_ == 0)
            {
                if (frames_ == 3)
                    Click("Result.Replay");
                if (!InReplay() || !Shown("Replay.Strip"))
                    return;
                return NextPhase();
            }
            if (InReplay())
                return;
            CheckReturned();
            Check(frames_ > 10, "Without its music the replay still plays to its end.");
            Next(Step::AutoPlay);
        }

        // What autoplay will hand over: its own log and name, no result to go back to.
        void PlayItself()
        {
            if (phase_ == 0)
            {
                // Slow notes: in this window the first one shows earlier than the second the log starts before it.
                PlaySessionOptions options;
                options.play.scrollSpeed = 0.25;
                const TaikoMode mode(options);
                const auto planned = mode.LoadSession(chart_), checked = mode.LoadSession(chart_);
                auto playing = mode.LoadSession(chart_);
                auto result = RunAutoPlay(mode, *planned.session, RhythmTime{-1'000'000});
                auto script = OpenReplay(*checked.session, *result->Summary().replay, *result);
                Check(std::holds_alternative<ReplayScript>(script), "An autoplay opens like a replay.");
                store_.SetReplay({{std::get<ReplayScript>(std::move(script)), std::move(playing.session)},
                                  "Replay.autoPlay", std::move(result), std::nullopt, false});
                Check(scenes_.ChangeScene(RhythmTestSceneId), "Autoplay enters the play Scene.");
                return NextPhase();
            }
            if (phase_ == 1)
            {
                if (!InReplay() || !Shown("Replay.Strip"))
                    return;
                Check(TextOf("Replay.Tag.Text") == texts_.Get("Replay.autoPlay"), "The plate names the autoplay.");
                shownAt_ = now_;
                return NextPhase();
            }
            if (phase_ == 2)
            {
                constexpr double LogLead = 1.0;
                if (TextOf("Replay.Time") == L"0:00")
                    return;
                // The label leaves 0:00 a second after the chart's 0.
                Check(now_ - shownAt_ > LogLead + 1.5, "The play starts before its first note is on screen.");
                Press(VK_ESCAPE);
                return NextPhase();
            }
            if (frames_ < 3)
                return;
            Check(scenes_.CurrentSceneId() == LobbySceneId && results_.Empty(),
                  "Back in an autoplay leads to song select, with no result.");
            Next(Step::Done);
        }

        bool &verified_;
        Step step_{Step::ToTheEnd};
        int phase_{}, frames_{}, resultScreens_{};
        double now_{}, shownAt_{};
        std::int64_t ticks_{};
        std::size_t canvases_{}, leases_{};
        std::size_t bytes_{std::numeric_limits<std::size_t>::max()}, lastBytes_{bytes_};
        std::wstring stoppedAt_;
        const IPlayResult *played_{}, *shownResult_{}; // Compared as addresses only.
        const ResultScene *resultScene_{};             // The current result screen while OnResult().
        const ScopedTestFolder folder_{std::filesystem::temp_directory_path(), L"YOUMU-replay-scene"};
        const std::filesystem::path chart_ = folder_.Path() / "replay.ymp", music_ = folder_.Path() / "music.wav";
        InputState input_;
        Point pointer_{};
        std::optional<EngineServices> services_;
        ScreenVisual2DManager visuals_;
        ChartLoadWorkers workers_;
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        AudioPlaybackManager playback_;
        TextCatalog texts_{assets_};
        RecordWriter records_;
        PlayResultSlot results_;
        GameplayLaunchStore store_;
        // Declared last: the Scenes it makes borrow everything above, and go first.
        SceneManager scenes_;
    };
} // namespace

int main()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        bool verified{};
        Check(Run(std::make_unique<ReplayClient>(verified)) == 0 && verified,
              "The replay must run from result to result.");
        std::puts("Replay from the result screen: to the end, stop, jump, back, repeats, changed chart, no music, "
                  "autoplay.");
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
