#include <Windows.h>
#include <Psapi.h>
#include "CanvasQueries.h"
#include "App/GameDataPaths.h"
#include "App/OptionSettings.h"
#include "GameFlow/GameplayReplay.h"
#include "GameFlow/GameplayRetry.h"
#include "GameFlow/OsuChartReader.h"
#include "GameFlow/PlaySessionLoader.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "GameScene/MusicSelectScene/Submodules/RecordLaunch.h"
#include "GameScene/ResultScene/ResultScene.h"
#include "GameScene/RhythmTestScene/RhythmTestScene.h"
#include "Mode/ChartLoading.h"
#include "Mode/Replay/AutoPlay.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "Records/LocalOffsetStore.h"
#include "Records/RecordReplayCheck.h"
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
#include <string_view>
#include <utility>
#include <variant>
#include <vector>
#include "../TestFailureReporting.h"
#include "../RecordStoreResults.h"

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

    // The chart the checks run on, in one of the kinds of file the game opens. 120 BPM: Don 0 s, Kat 0.5 s, Don 1.0 s,
    // Kat 1.5 s.
    struct ChartFixture
    {
        const char *file;
        const char *text;
        const char *oneMoreNote; // Appended for a changed chart.
        // Charts no play starts from, each for its own reason.
        std::vector<std::string> (*broken)();
    };
    std::vector<std::string> BrokenPatterns()
    {
        const std::string header = "Version: 1\nPattern Name: Broken\nMode: Taiko\nBase BPM: 120\n[Pattern]\n";
        return {header + "0/0,1,0\n", header + "not a note\n", "Mode: Taiko\nBase BPM: none\n[Pattern]\n0/1,1,0\n"};
    }
    // What the osu! charts that are refused are refused for.
    std::vector<std::string> BrokenOsuCharts()
    {
        const auto map = [](const std::string_view timing, const std::string_view objects)
        {
            return "osu file format v14\n\n[General]\nAudioFilename: music.wav\nMode: 1\n\n[Difficulty]\n"
                   "OverallDifficulty:5\nSliderMultiplier:1.4\nSliderTickRate:1\n\n[TimingPoints]\n" +
                   std::string(timing) + "\n\n[HitObjects]\n" + std::string(objects) + "\n";
        };
        constexpr std::string_view Red = "0,500,4,1,0,100,1,0", Don = "256,192,0,1,0";
        return {"",
                map(Red, ""),
                map("-500,-100,4,1,0,100,0,0\n0,500,4,1,0,100,1,0", Don),
                map("0,0.5,4,1,0,100,1,0", Don),
                map("0,NaN,4,1,0,100,1,0", Don),
                map("0,500,4,1,0,100,1,0\n0,400,4,1,0,100,1,0", Don),
                map(Red, "256,192,0,2,0,L|300:192,1,-5"),
                map("0,60000000,4,1,0,100,1,0", "256,192,0,2,0,L|300:192,9000,1000"),
                map(Red, "256,192,1000,12,0,900"),
                map(Red, "256,192,0,12,0,8000000"),
                map(Red, "256,192,90000000,1,0"),
                map(Red, "256,192")};
    }
    constexpr ChartFixture PatternChart{
        "replay.ymp",
        "Version: 1\nPattern Name: Replay\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n1/4,2,0\n1/2,1,0\n3/4,2,0\n",
        "--\n0/1,1,0\n", &BrokenPatterns};
    // Its times are 25 ms earlier: a .osu chart plays that much later than it says.
    constexpr ChartFixture OsuChart{
        "replay.osu",
        "osu file format v14\n\n[General]\nAudioFilename: music.wav\nMode: 1\n\n[Metadata]\nTitle:Replay\nArtist:Test\n"
        "Creator:Test\nVersion:Oni\n\n[Difficulty]\nHPDrainRate:5\nCircleSize:5\nOverallDifficulty:5\nApproachRate:5\n"
        "SliderMultiplier:1.4\nSliderTickRate:1\n\n[TimingPoints]\n-25,500,4,1,0,100,1,0\n\n[HitObjects]\n"
        "256,192,-25,1,0,0:0:0:0:\n256,192,475,1,8,0:0:0:0:\n256,192,975,1,0,0:0:0:0:\n256,192,1475,1,8,0:0:0:0:\n",
        "256,192,1975,1,0,0:0:0:0:\n", &BrokenOsuCharts};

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
            SavedOffset,    // The offset saved during the play, then + once in the replay.
            StopAndJump,    // Space, Left, Right, then Esc.
            LooksLeft,      // Left and a new speed drop the looks of the place they leave.
            ShortMusic,     // Right past the music's end, then to the end.
            Brightness,     // The brightness saved during the play stays.
            BackAtOnce,     // Esc in the replay's first frame, its sounds still loading.
            Repeats,        // Replay and Esc again and again.
            ChangedChart,   // The button says why it does not play.
            MissingMusic,   // Plays without its music.
            AutoPlayLeft,    // From song select; its own name, and Back leads there again.
            AutoPlayToEnd,   // Its result, Retry and what is not saved.
            AutoPlayRepeats, // Started and left again and again.
            OwnPlay,         // A player's play after them, saved as ever.
            FailedPlay,      // A player's play that fails: its failure, then its result.
            FailedReplay,    // Its replay fails at the same place, and can be moved back out of it.
            RetryBrightness, // Its Retry keeps the saved brightness too, left on its loading screen.
            RecordRetry,     // A record opened from song select, and its Retry with the record's options.
            StoppedLoads,    // Cancelled and broken loads.
            BrokenCharts,    // A play Scene entered with a chart that does not open: it says why, and Esc leaves.
            Done
        };

      public:
        ReplayClient(bool &verified, const ChartFixture &chart) : verified_(verified), fixture_(chart) {}
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig config;
            config.showWindow = false;
            config.audio.preferredBackend = AudioOutputBackend::NoSound;
            return config;
        }
        void Initialize(const EngineServices &services) override
        {
            visuals_.Initialize(*services.visual2DRendering, {1280, 720});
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
                                                         std::ref(results_), std::ref(options_)),
                  "Register the play Scene.");
            Check(scenes_.RegisterScene(std::string(ResultSceneId), SceneRetention::DestroyOnExit,
                                        [this] { return NewResultScene(); }),
                  "Register the result Scene.");
            Check(scenes_.Start(ResultSceneId), "The result screen starts.");
        }
        bool Update(const UpdateContext &context) override
        {
            constexpr double TimeoutSeconds = 240;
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
            services_.reset();
        }

      private:
        static constexpr std::array<std::uint16_t, 9> PlayKeys{
            'C', 'D', 'K', 'M', VK_OEM_PLUS, VK_OEM_MINUS, VK_F9, VK_RETURN, VK_UP};
        // Starts an attempt from its loading screen and is no key of the play.
        static constexpr std::uint16_t StartKey = 'Q';
        static constexpr int RepeatRounds = 130;
        // Over the 70 rounds measured: wider than the 57 MB the lowest of ten rounds swings by in 300 rounds, and what
        // 1 MB lost a round adds up to.
        static constexpr std::size_t MaximumGrowth = 70U << 20;

        void WriteChart() const { std::ofstream(chart_, std::ios::binary) << fixture_.text; }
        // An attempt on the chart's file: a pause, a Rewind, one MISS, then its end.
        [[nodiscard]] std::unique_ptr<IPlayResult> Play()
        {
            const OsuChartReader osuCharts;
            const auto loaded = LoadChartSession(TaikoMode{}, chart_, std::nullopt, &osuCharts);
            Check(loaded.Succeeded(), "The replay chart loads.");
            auto &session = *loaded.session;
            PlayHp gauge = CreateSessionHp(session);
            session.SetHp(&gauge);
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
            Check(taken.recorded != std::exchange(expectsRecord_, false), "Only a play's own first result screen saves a record.");
            ++resultScreens_;
            shownResult_ = taken.result.get();
            const auto launch = store_.Snapshot();
            ResultViewContext display{L"Replay fixture", L"Regression", launch.IsValid()};
            display.difficulty = launch.difficulty;
            if (!taken.recorded)
                display.recordDatabase = database_;
            const bool hasReplay = GameplayReplay::HasReplay(*taken.result, taken.record);
            Check(hasReplay != taken.result->Summary().playOptions.autoPlay,
                  "A player's result keeps its replay from screen to screen; an autoplay's has none.");
            std::unique_ptr<GameplayReplay> replay;
            if (hasReplay)
                replay = std::make_unique<GameplayReplay>(store_, workers_, texts_, std::move(taken.record),
                                                          launch.effectPath, OffsetFile());
            auto retry = std::make_unique<GameplayRetry>(store_, launch, workers_, folder_.Path() / "offsets.ini");
            auto scene = std::make_unique<ResultScene>(std::move(taken.result), visuals_, texts_, skins_, theme_,
                                                       records_, std::move(display), std::move(retry), ResultMusic{},
                                                       std::move(replay));
            resultScene_ = scene.get();
            return scene;
        }

        // The local offset file the play Scene saves to (next to the test program).
        [[nodiscard]] std::filesystem::path OffsetFile() const { return LocalOffsetFilePath(assets_.ExecutableDirectory()); }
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
            const auto window = services_->window->ClientSize();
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
            phaseBegan_ = now_;
        }
        void NextPhase()
        {
            ++phase_;
            frames_ = 0;
            phaseBegan_ = now_;
        }
        // Whether the phase may go on waiting for what takes real time (the replay's clock, a load, a save). A frame count
        // would not do: Release draws thousands of frames a second.
        [[nodiscard]] bool MayWait() const
        {
            constexpr double WaitSeconds = 20;
            return now_ - phaseBegan_ < WaitSeconds;
        }
        // Writes the music file anew; false while another thread still holds the old one, which keeps it as it was.
        [[nodiscard]] bool RewriteMusic(const std::uint32_t seconds) const
        {
            constexpr std::uintmax_t Header = 44, BytesPerSecond = 48'000 * 2;
            WriteMusic(music_, seconds);
            std::error_code error;
            return std::filesystem::file_size(music_, error) == Header + BytesPerSecond * seconds && !error;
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
            // In Step order, up to Done.
            using Run = void (ReplayClient::*)();
            static constexpr std::array<Run, static_cast<std::size_t>(Step::Done)> steps{
                &ReplayClient::PlayToTheEnd,   &ReplayClient::SaveOffset,     &ReplayClient::StopAndJump,
                &ReplayClient::LeaveLooks,     &ReplayClient::EndShortMusic,  &ReplayClient::KeepBrightness,
                &ReplayClient::BackAtOnce,
                &ReplayClient::Repeat,         &ReplayClient::ChangeChart,    &ReplayClient::LoseMusic,
                &ReplayClient::LeaveAutoPlay,  &ReplayClient::FinishAutoPlay, &ReplayClient::RepeatAutoPlay,
                &ReplayClient::PlayByHand,     &ReplayClient::FailByHand,     &ReplayClient::ReplayFailure,
                &ReplayClient::RetryKeepsBrightness, &ReplayClient::RetryRecord,
                &ReplayClient::StopLoads,      &ReplayClient::ShowBrokenCharts};
            if (step_ != Step::Done)
                (this->*steps[static_cast<std::size_t>(step_)])();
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
                Check(offsetNoticeShown_, "The local offset keys reach a replay and show their notice.");
                return Next(Step::SavedOffset);
            }
            if (frames_ == 1)
            {
                Check(!Shown("Hud.GameProgress"), "The replay's bar stands in the progress bar's place.");
                Check(!Shown("Gameplay.Skip"), "A replay has no SKIP.");
                Check(TextOf("Replay.Tag.Text") == texts_.Get("Replay.tag"), "The plate names the replay.");
            }
            // The player's keys, the Debug freeze and the restart key held: none is a replay's. The local offset keys
            // pass as in a play (+ and - in one frame cancel out, so nothing is saved) and show their notice.
            for (const std::uint16_t key : PlayKeys)
                Press(key);
            const auto *notice = FindOnCanvases(visuals_, "Gameplay.OffsetNotice.Text");
            const auto *noticeText = notice != nullptr ? notice->GetComponent<TextVisualComponent>() : nullptr;
            offsetNoticeShown_ = offsetNoticeShown_ || (noticeText != nullptr && !noticeText->Text().empty());
            InputStateTestAccess::Press(input_, VK_OEM_3, ticks_);
        }

        // The play the result is of moved its local offset from 0 to +10, saved when it ended; the launch request still
        // holds the 0 it was entered with. + once in the replay saves +15 and shows +15. The replay judges and saves
        // nothing else: the very result comes back and no record is added.
        void SaveOffset()
        {
            const LocalOffsetStore offsets(OffsetFile());
            constexpr std::int32_t Saved = 10, Changed = 15;
            switch (phase_)
            {
            case 0:
                Check(!offsets.Set(record_results::Chart(chart_, {}), Saved).has_value(), "The play's offset is saved.");
                return NextPhase();
            case 1:
                if (EnterReplay())
                    NextPhase();
                return;
            case 2:
            {
                // One press that takes: a press while the start is being scheduled is refused, so press until it shows.
                const auto *notice = FindOnCanvases(visuals_, "Gameplay.OffsetNotice.Text");
                const auto *text = notice != nullptr ? notice->GetComponent<TextVisualComponent>() : nullptr;
                const std::wstring shown = text != nullptr ? std::wstring(text->Text()) : L"";
                if (shown.empty())
                {
                    Check(MayWait(), "+ in the replay moves the local offset.");
                    return Press(VK_OEM_PLUS);
                }
                Check(shown.find(L"+15") != std::wstring::npos, "The notice shows the saved +10 moved to +15.");
                Press(VK_ESCAPE);
                return NextPhase();
            }
            default:
                if (frames_ < 3)
                    return;
                CheckReturned();
                Check(offsets.Get(record_results::Chart(chart_, {})) == Changed, "Leaving the replay saves +15, not the entered 0 moved to +5.");
                // Back to no offset, so the steps after this and other runs start from 0.
                Check(!offsets.Set(record_results::Chart(chart_, {}), 0).has_value() && offsets.Get(record_results::Chart(chart_, {})) == 0, "The offset is cleared.");
                return Next(Step::StopAndJump);
            }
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
                return Next(Step::LooksLeft);
            }
        }

        // Whether the play screen still shows a judgement: a hit line on the timing bar (5 s), and with it the mean.
        [[nodiscard]] bool ShowsJudgements() const
        {
            const auto *canvas = FindCanvasWith(visuals_, "Judgement.HitLine.0");
            if (canvas == nullptr)
                throw std::runtime_error("The play screen has its timing bar.");
            for (int line = 0;; ++line)
            {
                const auto *node = FindNamedNode(canvas->Root(), "Judgement.HitLine." + std::to_string(line));
                if (node == nullptr)
                    break;
                if (node->IsVisible())
                    return true;
            }
            const auto *beam = Shown("Lane.KeyBeam");
            const auto *sprite = beam != nullptr ? beam->GetComponent<SpriteVisualComponent>() : nullptr;
            return sprite != nullptr && sprite->Style().normal.alpha > 0.0F;
        }

        // A hit line stays 5 s, so the hits before a move or a change of speed would still show long after it.
        void LeaveLooks()
        {
            if (phase_ == 0)
            {
                if (EnterReplay())
                    NextPhase();
                return;
            }
            const bool hit = phase_ == 1 || phase_ == 3;
            if (hit)
            {
                Check(InReplay() && MayWait(), "The replay shows its hits.");
                if (!ShowsJudgements())
                    return;
                if (phase_ == 1)
                    Press(VK_LEFT); // To the start, before the first hit.
                else
                    Click("Replay.Slower");
                return NextPhase();
            }
            // The button works when it is let go, a frame after the press.
            constexpr int Released = 3;
            if (phase_ == 2)
            {
                Check(!ShowsJudgements(), "A move drops the judgements and key beam of the place it leaves.");
                return NextPhase();
            }
            if (phase_ == 4)
            {
                if (frames_ < Released)
                    return;
                Check(TextOf("Replay.Rate").find(L"0.75") != std::wstring::npos, "The replay is slower.");
                Check(!ShowsJudgements(), "A new speed drops the judgements and key beam shown before it.");
                Press(VK_ESCAPE);
                return NextPhase();
            }
            if (frames_ < 3)
                return;
            CheckReturned();
            Next(Step::ShortMusic);
        }

        // The music file is shorter than the play: moved past its end, the replay ends silent, and no music goes on to
        // the result screen and song select, where it would look as if it played and never sound or repeat.
        void EndShortMusic()
        {
            constexpr std::uint32_t Short = 1, Whole = 6;
            switch (phase_)
            {
            case 0:
                if (playback_.PlaybackCount() != 0)
                    return Check(MayWait(), "Leaving a replay lets go of its voices.");
                if (!RewriteMusic(Short))
                    return Check(MayWait(), "The replay's music file can be written again.");
                return NextPhase();
            case 1:
                if (!EnterReplay())
                    return;
                Press(VK_RIGHT); // To the end, past the music's.
                return NextPhase();
            case 2:
                if (InReplay())
                    return Check(MayWait(), "The replay ends.");
                if (frames_ < 3)
                    return;
                CheckReturned();
                Check(!results_.HasMusic(), "Music that had ended does not go on to the result screen.");
                return NextPhase();
            default:
                if (!RewriteMusic(Whole))
                    return Check(MayWait(), "The replay's music file can be written again.");
                return Next(Step::Brightness);
            }
        }

        // The play the result is of was dimmed on its loading screen, which saved the option; the launch request still
        // holds the brightness it was entered with.
        static constexpr int SavedBrightness = 40;
        void KeepBrightness()
        {
            switch (phase_)
            {
            case 0:
            {
                auto values = options_.Values();
                Check(values.backgroundBrightness != SavedBrightness, "The play was entered with another brightness.");
                values.backgroundBrightness = SavedBrightness;
                Check(!options_.Save(values), "The loading screen's brightness is saved.");
                return NextPhase();
            }
            case 1:
            {
                if (!EnterReplay())
                    return;
                const auto *canvas = FindCanvasWith(visuals_, "Hud.Accuracy");
                const auto *background = canvas != nullptr ? FindNamedNode(canvas->Root(), "Background") : nullptr;
                const auto *sprite =
                    background != nullptr ? background->GetComponent<SpriteVisualComponent>() : nullptr;
                if (sprite == nullptr)
                    throw std::runtime_error("The replay is on the play screen, which has its background.");
                // Without a BG the plain colour, at the same brightness.
                const auto shown = sprite->Style().normal;
                Check(shown.blue > 0.39F && shown.blue < 0.41F, "The replay is as dim as the play was.");
                Press(VK_ESCAPE);
                return NextPhase();
            }
            default:
                if (frames_ < 3)
                    return;
                CheckReturned();
                Check(options_.Values().backgroundBrightness == SavedBrightness, "A replay keeps the saved brightness.");
                return Next(Step::BackAtOnce);
            }
        }
        void RetryKeepsBrightness()
        {
            if (phase_ == 0)
            {
                if (frames_ == 3)
                    Click("Result.Retry");
                if (!InReplay())
                    return Check(MayWait(), "Retry enters the play Scene.");
                Press(VK_ESCAPE);
                return NextPhase();
            }
            if (frames_ < 3)
                return;
            Check(OnSongSelect(), "Esc on the loading screen leads to song select.");
            Check(options_.Values().backgroundBrightness == SavedBrightness, "A Retry keeps the saved brightness.");
            Next(Step::RecordRetry);
        }

        // Whether the result's banner shows the difficulty of the record's Accelerate.
        [[nodiscard]] bool ResultShowsRecordDifficulty() const
        {
            const auto *const badge = Shown("Result.LevelBadge");
            return badge != nullptr && std::ranges::any_of(badge->Parent()->Children(), [](const auto &child) {
                       const auto *const text = child->template GetComponent<TextVisualComponent>();
                       return text != nullptr && text->Text() == L"12.34";
                   });
        }
        // A record played at another Accelerate than the chosen one: its result, the loading screen of its Retry and the
        // result after that show the one number the record was opened with, and the Retry plays at the record's Accelerate.
        void RetryRecord()
        {
            constexpr double RecordAccelerate = 1.25, RecordDifficulty = 12.34;
            switch (phase_)
            {
            case 0:
            {
                auto request = store_.Snapshot();
                request.playOptions = {};
                request.difficulty = RecordDifficulty; // As song select works it out for the record.
                auto record = Records().front();
                record.options.accelerate = RecordAccelerate;
                opening_.Start(std::move(request), database_, std::move(record), "Replay");
                return NextPhase();
            }
            case 1:
            {
                auto finished = opening_.Poll();
                if (!finished)
                    return Check(MayWait(), "The record is read.");
                auto *const opened = std::get_if<RecordLaunch::Opened>(&*finished);
                if (opened == nullptr)
                    throw std::runtime_error("The record does not open.");
                store_.Set(std::move(opened->request));
                results_.PutRecorded(std::move(opened->result), std::move(opened->record));
                Check(scenes_.ChangeScene(ResultSceneId), "Its result is entered.");
                return NextPhase();
            }
            case 2:
                if (!OnResult() || frames_ < 3)
                    return Check(MayWait(), "The record's result shows.");
                Check(ResultShowsRecordDifficulty(), "It shows the difficulty of the record's Accelerate.");
                expectsRecord_ = true;
                Click("Result.Retry");
                return NextPhase();
            case 3:
                if (!InReplay())
                    return Check(MayWait(), "Its Retry enters the play Scene.");
                Check(TextOf("Loading.Pattern").find(L"12.34") != std::wstring::npos, "The loading screen shows the same difficulty.");
                return NextPhase();
            case 4:
                if (!OnResult())
                {
                    if (frames_ % 10 == 0) // Starts the attempt from its loading screen, as in FailByHand.
                        Press(StartKey);
                    return Check(MayWait(), "The Retry ends in its result.");
                }
                if (frames_ < 3)
                    return;
                Check(shownResult_->Summary().playOptions.accelerate == RecordAccelerate, "It was played at the record's Accelerate.");
                Check(ResultShowsRecordDifficulty(), "And shows the same difficulty.");
                if (Records().size() < 4)
                    return Check(MayWait(), "It is saved like any play.");
                Press(VK_ESCAPE);
                return NextPhase();
            default:
                if (!OnSongSelect())
                    return Check(MayWait(), "Back leads to song select.");
                return Next(Step::StoppedLoads);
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
                return Check(MayWait(), "Leaving a replay lets go of its voices.");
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
                std::ofstream(chart_, std::ios::binary | std::ios::app) << fixture_.oneMoreNote;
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
            Press(VK_ESCAPE);
            Next(Step::AutoPlayLeft);
        }

        // Song select's Go with these options: opens the chart and enters the play Scene. True once it is entered.
        [[nodiscard]] bool Start(const PlayOptions &options)
        {
            auto request = store_.Snapshot();
            request.playOptions = options;
            if (!loader_.Busy())
                loader_.Start(request);
            auto loaded = loader_.Poll();
            if (!loaded)
                return false;
            Check(std::holds_alternative<PreparedPlay>(*loaded), "The chart opens.");
            store_.SetValidated(request, std::get<PreparedPlay>(std::move(*loaded)));
            Check(scenes_.ChangeScene(RhythmTestSceneId), "The play Scene is entered.");
            return true;
        }
        [[nodiscard]] bool OnSongSelect() const { return scenes_.CurrentSceneId() == LobbySceneId; }
        // The records saved so far; a play's own result is the only thing that adds one.
        [[nodiscard]] std::vector<PlayRecord> Records() const
        {
            return record_results::Records(PlayRecordStore(database_).Query(record_results::ChartOfFiles(chart_), "Taiko", "", 0, 100));
        }

        // Back before the end: song select, with no result. Slow notes, so the first one shows before the log starts.
        void LeaveAutoPlay()
        {
            switch (phase_)
            {
            case 0:
            {
                WriteMusic(music_, 12); // The step before took it away.
                PlayOptions options;
                options.autoPlay = true;
                options.scrollSpeed = 0.25;
                if (Start(options))
                    NextPhase();
                return;
            }
            case 1:
                if (!InReplay() || !Shown("Replay.Strip"))
                    return;
                Check(TextOf("Replay.Tag.Text") == texts_.Get("Replay.autoPlay"), "The plate names the autoplay.");
                shownAt_ = now_;
                return NextPhase();
            case 2:
            {
                constexpr double LogLead = 2.0;
                if (TextOf("Replay.Time") == L"0:00")
                    return;
                // The label leaves 0:00 a second after the chart's 0.
                Check(now_ - shownAt_.value() > LogLead + 1.5, "The play starts before its first note is on screen.");
                shownAt_.reset();
                Press(VK_ESCAPE);
                return NextPhase();
            }
            default:
                if (frames_ < 3)
                    return;
                Check(OnSongSelect() && results_.Empty(), "Back in an autoplay leads to song select, with no result.");
                return Next(Step::AutoPlayToEnd);
            }
        }

        // To its result and, with Retry, the same play again; the player's keys change nothing. Back leads to song select
        // with the music going on, and nothing of it is saved.
        void FinishAutoPlay()
        {
            constexpr int Retries = 2;
            const bool starting = phase_ == 0;
            if (starting)
            {
                PlayOptions options;
                options.autoPlay = options.mirror = true;
                options.random = {true, 0.5};
                options.randomSeed = 77;
                options.accelerate = 2;
                if (Start(options))
                    NextPhase();
                return;
            }
            const bool last = phase_ == 2 * Retries + 3;
            if (last)
            {
                if (frames_ < 3)
                    return;
                Check(OnSongSelect() && results_.Empty() && results_.HasMusic(),
                      "Song select follows the result, with the song still playing.");
                results_.StopMusic();
                Check(Records().size() == 1, "Played to the end three times, an autoplay saves nothing.");
                return Next(Step::AutoPlayRepeats);
            }
            if (phase_ % 2 == 1)
            {
                if (InReplay())
                {
                    if (Shown("Replay.Strip") && !shownAt_)
                        shownAt_ = now_;
                    for (const std::uint16_t key : PlayKeys)
                        Press(key);
                    return;
                }
                // The result before it stays on screen while Retry opens the chart.
                if (!OnResult() || !shownAt_)
                    return;
                // 2 s before the first note, 1.5 s of notes, the last key up and 3 s, the notes at twice the speed.
                Check(now_ - shownAt_.value() > (2.0 + 1.5) / 2 + 3.0 - 0.2, "It goes on 3 s after its last note.");
                shownAt_.reset();
                return NextPhase();
            }
            if (frames_ < 3)
                return;
            const auto &summary = shownResult_->Summary();
            Check(IsPerfectPlay(summary) && summary.score == 100'000'000, "Every note was hit.");
            const auto &played = summary.playOptions;
            Check(played.autoPlay && played.mirror && played.accelerate == 2, "Each retry plays the same options.");
            Check(played.random.enabled && played.randomSeed == 77, "Its Random keeps the seed.");
            Check(Shown("Result.AutoPlay") != nullptr, "The result says it is an autoplay.");
            Check(!Shown("Result.RecordStatus"), "It has no line about a saved record.");
            Check(!Shown("Result.Replay")->IsEnabled() && Shown("Result.Retry")->IsEnabled(),
                  "Retry plays it again; there is no replay to open.");
            if (phase_ < 2 * Retries + 2)
                Click("Result.Retry");
            else
                Press(VK_ESCAPE);
            NextPhase();
        }

        // Started and left again and again, at once and while it plays.
        void RepeatAutoPlay()
        {
            constexpr int Rounds = 60, WarmUp = 6;
            switch (phase_ % 3)
            {
            case 0:
            {
                PlayOptions options;
                options.autoPlay = true;
                if (Start(options))
                    NextPhase();
                return;
            }
            case 1:
            {
                const bool ready = InReplay() && (phase_ % 2 == 1 || Shown("Replay.Strip"));
                if (!ready)
                    return;
                Press(VK_ESCAPE);
                return NextPhase();
            }
            default:
                break;
            }
            if (frames_ < 3)
                return;
            Check(OnSongSelect() && results_.Empty(), "Each round ends on song select.");
            if (playback_.PlaybackCount() != 0)
                return Check(MayWait(), "Leaving an autoplay lets go of its voices.");
            const int round = phase_ / 3;
            if (round == WarmUp)
            {
                canvases_ = visuals_.CanvasCount();
                leases_ = visuals_.LiveLeases();
            }
            if (round > WarmUp)
                Check(visuals_.CanvasCount() == canvases_ && visuals_.LiveLeases() == leases_,
                      "Each round ends with the Canvases and images of the one before.");
            if (round + 1 < Rounds)
                return NextPhase();
            Check(Records().size() == 1, "No round saved anything.");
            std::printf("Autoplay started and left %d times: %zu canvases, %zu leases\n", Rounds, canvases_, leases_);
            Next(Step::OwnPlay);
        }

        // Auto off again: the player's play, its record and its replay are what they always were.
        void PlayByHand()
        {
            switch (phase_)
            {
            case 0:
                expectsRecord_ = true;
                if (Start({}))
                    NextPhase();
                return;
            case 1:
                if (InReplay())
                {
                    Check(!Shown("Replay.Strip"), "A player's play has no replay controls.");
                    if (Shown("Hud.GameProgress") && frames_ % 10 == 0)
                        Press('C');
                    return;
                }
                if (OnResult())
                    NextPhase();
                return;
            case 2:
            {
                if (frames_ < 3)
                    return;
                const auto &summary = shownResult_->Summary();
                Check(!summary.playOptions.autoPlay && !Shown("Result.AutoPlay"), "It is not called an autoplay.");
                Check(Shown("Result.Replay")->IsEnabled(), "It has its replay.");
                if (Records().size() < 2)
                    return Check(MayWait(), "Its record is saved.");
                const auto records = Records();
                Check(records.size() == 2, "One play is one record.");
                PlayRecord record = *std::ranges::max_element(records, {}, &PlayRecord::id); // The newest.
                const PlayRecordStore store(database_);
                record.detail = record_results::Detail(store.LoadDetail(record.id));
                record.replay = record_results::Replay(store.LoadReplay(record.id));
                Check(record.score == summary.score && record.replay && !record.options.autoPlay,
                      "The record is the play's, with its replay.");
                const OsuChartReader osuCharts;
                Check(!CheckRecordReplay(record, *record.replay, std::nullopt, &osuCharts),
                      "The saved replay gives the same play.");
                return NextPhase();
            }
            default:
                return Next(Step::FailedPlay);
            }
        }

        // A player's play that fails (FAIL-01): no key takes a note, so its Normal gauge is below the clear line at the
        // chart's end. The failure shows over the play screen, cut in two, for its time; then its result is saved like
        // any play's.
        void FailByHand()
        {
            switch (phase_)
            {
            case 0:
            {
                expectsRecord_ = true;
                PlayOptions options;
                options.hpGauge = HpGaugeKind::Normal;
                if (Start(options))
                    NextPhase();
                return;
            }
            case 1:
                Check(!OnResult(), "A play that ends below its clear line shows its failure before its result.");
                if (!Shown("Gameplay.Fail"))
                {
                    // A key that plays no note starts the attempt from its loading screen (the hidden window holds it).
                    if (frames_ % 10 == 0)
                        Press(StartKey);
                    return Check(MayWait(), "The play fails at its end.");
                }
                failureBegan_ = now_;
                cutShown_ = wordShown_ = false;
                return NextPhase();
            case 2:
                if (!OnResult())
                {
                    cutShown_ = cutShown_ || (Shown("Gameplay.Fail.Upper") && Shown("Gameplay.Fail.Lower"));
                    wordShown_ = wordShown_ || Shown("Gameplay.Fail.WordUpper");
                    // Keys of the play, the pause menu's and the Debug freeze: none does anything to a failure.
                    constexpr std::array<std::uint16_t, 5> Keys{'C', 'D', 'K', 'M', VK_F9};
                    for (const std::uint16_t key : Keys)
                        Press(key);
                    return Check(MayWait(), "The failure ends in the result.");
                }
                Check(now_ - failureBegan_ > GameplaySessionController::FailingDuration - 0.2, "The failure lasts its time.");
                Check(cutShown_ && wordShown_, "The screen was shown cut in two, and then the word.");
                return NextPhase();
            case 3:
            {
                if (frames_ < 3)
                    return;
                const auto &summary = shownResult_->Summary();
                Check(summary.IsFailed() && !summary.EndedByHp() && summary.maximumCombo == 0,
                      "Its result is the failure at the chart's end, with nothing the keys pressed afterwards.");
                Check(!Shown("Gameplay.Fail") && playback_.PlaybackCount() == 0, "The failure and its sounds went with the play.");
                constexpr std::size_t RecordsNow = 3;
                if (Records().size() < RecordsNow)
                    return Check(MayWait(), "Its record is saved.");
                Check(Records().size() == RecordsNow, "A failed play is one record.");
                failed_ = shownResult_;
                return NextPhase();
            }
            default:
                return Next(Step::FailedReplay);
            }
        }

        // Its replay fails at the same place, with the replay's controls over the failure. The bar moved back ends the
        // failure: the replay plays on from there, fails again and then returns to the result.
        void ReplayFailure()
        {
            switch (phase_)
            {
            case 0:
                if (EnterReplay())
                    NextPhase();
                return;
            case 1:
                if (!Shown("Gameplay.Fail"))
                    return Check(MayWait() && InReplay(), "The replay shows the failure where the play failed.");
                Check(Shown("Replay.Strip") != nullptr, "The replay's controls stay over the failure.");
                Press(VK_LEFT);
                return NextPhase();
            case 2:
                if (frames_ == 1)
                    Check(!Shown("Gameplay.Fail") && InReplay(), "Moving the bar back ends the failure.");
                if (!Shown("Gameplay.Fail"))
                    return Check(MayWait() && InReplay(), "From there the replay plays on and fails again.");
                return NextPhase();
            case 3:
                if (!OnResult())
                    return Check(MayWait(), "The replay's failure ends in the result.");
                Check(shownResult_ == failed_, "Leaving the replay shows the very result it was started from.");
                return NextPhase();
            default:
                return Next(Step::RetryBrightness);
            }
        }

        // A load left while it opens the chart hands nothing over, and a broken chart says why, as without Auto.
        void StopLoads()
        {
            auto request = store_.Snapshot();
            request.playOptions.autoPlay = true;
            if (phase_ == 0)
            {
                for (int i = 0; i < 100; ++i)
                {
                    loader_.Start(request);
                    loader_.Cancel();
                    Check(!loader_.Busy() && !loader_.Poll(), "A cancelled load hands nothing over.");
                }
                request.patternPath = (folder_.Path() / "gone").replace_extension(chart_.extension());
                loader_.Start(request);
                return NextPhase();
            }
            const auto loaded = loader_.Poll();
            if (!loaded)
                return;
            Check(std::holds_alternative<std::string>(*loaded) && !std::get<std::string>(*loaded).empty(),
                  "A chart that does not open says why.");
            Next(Step::BrokenCharts);
        }

        // Song select's Go gets the reason and stays there. The play Scene opens the chart itself after a Retry, whose
        // file may have been changed since: it shows the same reason on its loading screen and waits for Esc.
        void ShowBrokenCharts()
        {
            constexpr int Phases = 3;
            const auto broken = fixture_.broken();
            const auto round = static_cast<std::size_t>(phase_ / Phases);
            if (round == broken.size())
            {
                WriteChart();
                Check(Records().size() == 4, "A chart that does not open leaves no record.");
                return Next(Step::Done);
            }
            switch (phase_ % Phases)
            {
            case 0:
            {
                std::ofstream(chart_, std::ios::binary) << broken[round];
                auto request = store_.Snapshot();
                request.playOptions = {};
                loader_.Start(request);
                store_.Set(std::move(request));
                return NextPhase();
            }
            case 1:
            {
                const auto loaded = loader_.Poll();
                if (!loaded)
                    return Check(MayWait(), "The load ends.");
                const auto *const problem = std::get_if<std::string>(&*loaded);
                Check(problem != nullptr && !problem->empty(), "Song select is told why the chart does not open.");
                refusal_ = utf8::ToWideOr(*problem, L"");
                Check(scenes_.ChangeScene(RhythmTestSceneId), "The play Scene is entered.");
                return NextPhase();
            }
            default:
                if (OnSongSelect())
                {
                    if (frames_ < 3)
                        return;
                    Check(leaving_ && results_.Empty(), "Only Esc leaves, to song select and with no result.");
                    leaving_ = false;
                    return NextPhase();
                }
                if (leaving_)
                    return Check(MayWait(), "Esc leaves the chart that does not open.");
                if (!Shown("Hud.Error.Cause"))
                    return Check(MayWait(), "The loading screen shows an error.");
                Check(TextOf("Hud.Error.Kind") == texts_.Get("Gameplay.errorChart") &&
                          TextOf("Hud.Error.Location") == chart_.filename().wstring(),
                      "The line names the chart.");
                Check(!refusal_.empty() && TextOf("Hud.Error.Cause") == refusal_, "It gives the reason.");
                // Keys of the play and of its menus do nothing here.
                for (const std::uint16_t key : PlayKeys)
                    Press(key);
                constexpr int StaysFrames = 20;
                if (frames_ < StaysFrames)
                    return;
                Press(VK_ESCAPE);
                leaving_ = true;
                return;
            }
        }

        bool &verified_;
        const ChartFixture fixture_;
        Step step_{Step::ToTheEnd};
        int phase_{}, frames_{}, resultScreens_{};
        bool expectsRecord_{true}; // The next result screen is a play's own.
        bool offsetNoticeShown_{}; // A local offset key pressed in the replay showed its notice.
        double now_{}, phaseBegan_{};
        std::optional<double> shownAt_; // When the controls of the autoplay running now showed.
        std::int64_t ticks_{};
        std::size_t canvases_{}, leases_{};
        std::size_t bytes_{std::numeric_limits<std::size_t>::max()}, lastBytes_{bytes_};
        std::wstring stoppedAt_;
        std::wstring refusal_; // Why the broken chart shown now does not open.
        bool leaving_{};       // Esc was pressed on it.
        double failureBegan_{};          // When the failure of the failed play showed.
        bool cutShown_{}, wordShown_{};  // What its failure showed.
        const IPlayResult *failed_{};    // The failed play's result, compared as an address only.
        const IPlayResult *played_{}, *shownResult_{}; // Compared as addresses only.
        const ResultScene *resultScene_{};             // The current result screen while OnResult().
        const ScopedTestFolder folder_{std::filesystem::temp_directory_path(), L"YOUMU-replay-scene"};
        const std::filesystem::path chart_ = folder_.Path() / fixture_.file, music_ = folder_.Path() / "music.wav",
                                    database_ = folder_.Path() / "plays.sqlite3";
        InputState input_;
        Point pointer_{};
        std::optional<EngineServices> services_;
        ScreenVisual2DManager visuals_;
        ChartLoadWorkers workers_;
        PlaySessionLoader loader_{workers_};
        RecordLaunch opening_;
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        AudioPlaybackManager playback_;
        TextCatalog texts_{assets_};
        OptionSettings options_{folder_.Path() / "Option.ini", assets_};
        RecordWriter records_;
        PlayResultSlot results_;
        GameplayLaunchStore store_;
        // Declared last: the Scenes it makes borrow everything above, and go first.
        SceneManager scenes_;
    };
} // namespace

// --osu runs every check on a .osu chart instead of a YMP.
int main(const int argumentCount, char *arguments[])
{
    ReportTestFailuresWithoutWindows();
    try
    {
        const bool osu = argumentCount == 2 && std::string_view(arguments[1]) == "--osu";
        Check(osu || argumentCount == 1, "Usage: ReplaySceneTests [--osu]");
        bool verified{};
        Check(Run(std::make_unique<ReplayClient>(verified, osu ? OsuChart : PatternChart)) == 0 && verified,
              "The replay must run from result to result.");
        std::puts(osu ? "On a .osu chart:" : "On a YMP:");
        std::puts("Replay from the result screen: to the end, stop, jump, looks dropped, short music, brightness, back, repeats, "
                  "changed chart, no music. "
                  "Autoplay from song select: back, to the end, Retry, repeats, nothing saved, a play by hand after. "
                  "A record opened and played again. "
                  "Charts that do not open.");
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
