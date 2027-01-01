#include <Windows.h>
#include "CanvasQueries.h"
#include "GameFlow/ChartLoadJob.h"
#include "GameFlow/GameplayLaunchStore.h"
#include "GameFlow/PlayResultSlot.h"
#include "GameFlow/SongLibrary.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "GameScene/MusicSelectScene/MusicSelectScene.h"
#include "Presentation/UiModal.h"
#include "MusicSelectTestInput.h"
#include "OptionsTestPoints.h"
#include "QuietTextHost.h"
#include "ScopedTestFolder.h"
#include "TestAssets.h"
#include "../CountedSeeds.h"
#include "../SongSelectionEdits.h"
#include "../TestFailureReporting.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <variant>

using namespace PhantomCore;

// The song select Scene as the game runs it: the real SceneManager, song library, chart loads on their workers and
// views, with a renderer that draws nothing.
namespace
{
    namespace fs = std::filesystem;

    void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    class NullRenderer final : public Visual2DRenderSystem
    {
      public:
        std::variant<ImageHandle, std::string> LoadImageFile(const fs::path &, ImageFit) override
        {
            return ImageHandle{++images_};
        }
        std::optional<Size> GetImageSize(ImageHandle) const noexcept override { return Size{96, 96}; }
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point, std::uint32_t) override {}
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &, Size, const Float4x4 &) override {}
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t,
                                                                                      std::uint32_t) override
        {
            return {};
        }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override {}

      private:
        std::uint64_t images_{};
    };

    class OtherScreen final : public GameScene
    {
      public:
        void Update(const UpdateContext &, SceneManager &) override {}
        void Render(const RenderContext &) override {}
    };

    // Keeps both chart load workers busy while it lives, so a chart asked for now opens only after Release.
    class HeldWorkers final
    {
      public:
        explicit HeldWorkers(ChartLoadWorkers &workers) : state_(std::make_shared<State>())
        {
            for (int worker = 0; worker < WorkerCount; ++worker)
                workers.Enqueue({}, [state = state_](std::stop_token) {
                    std::unique_lock lock(state->mutex);
                    ++state->held;
                    state->changed.notify_all();
                    state->changed.wait(lock, [&state] { return state->released; });
                });
            std::unique_lock lock(state_->mutex);
            state_->changed.wait(lock, [this] { return state_->held == WorkerCount; });
        }
        ~HeldWorkers() { Release(); }
        HeldWorkers(const HeldWorkers &) = delete;
        HeldWorkers &operator=(const HeldWorkers &) = delete;
        void Release()
        {
            const std::lock_guard lock(state_->mutex);
            state_->released = true;
            state_->changed.notify_all();
        }

      private:
        static constexpr int WorkerCount = 2;
        struct State
        {
            std::mutex mutex;
            std::condition_variable changed;
            int held{};
            bool released{};
        };
        std::shared_ptr<State> state_; // Shared with the workers' waiting jobs, which may end after this object.
    };

    // One song with its charts (no music file) in a folder of its own, an Option.ini beside it, and the game's song
    // select over them. On the heap in every test: the theme and the input are large.
    class Game final
    {
      public:
        explicit Game(const WindowResolution size = {1280, 720}) : window_(size)
        {
            const fs::path song = L"Takahashi yoko - Angel Dream Handshaking";
            const fs::path source = fs::path(L"Client/Assets/Songs") / song, target = folder_.Path() / L"Songs" / song;
            fs::create_directories(target / L"Music");
            fs::copy(source / L"Chart", target / L"Chart", fs::copy_options::recursive);
            fs::copy_file(source / L"Music" / L"Takahashi yoko - Angel Dream Handshaking.ymm",
                          target / L"Music" / L"Takahashi yoko - Angel Dream Handshaking.ymm");
            auto values = options.Values();
            values.songFolders = SongFolders::Of(folder_.Path() / L"Songs");
            Check(!options.Save(values), "The test's Songs folder is saved.");

            visuals.Initialize(renderer_, {static_cast<float>(size.width), static_cast<float>(size.height)});
            scenes.Initialize(services_);
            Check(scenes.RegisterScene(std::string(LobbySceneId), SceneRetention::KeepAlive, [this] {
                return std::make_unique<MusicSelectScene>(visuals, library, launch, workers, SongSelectPurpose::Gameplay,
                                                          texts, options, skin_, theme_, assets_, seeds, &results_);
            }), "Song select registers.");
            for (const auto id : {LogoSceneId, RhythmTestSceneId, EditorSceneId, ResultSceneId})
                Check(scenes.RegisterScene(std::string(id), SceneRetention::KeepAlive,
                                           [] { return std::make_unique<OtherScreen>(); }),
                      "The other screens register.");
            Check(scenes.Start(LobbySceneId), "Song select starts.");
            Until([this] { return !library.Selection().CatalogLoading() && !library.Selection().VisibleSongs().empty(); },
                  "The song list loads.");
            // The scan may leave another difficulty chosen.
            while (Difficulty() > 0)
                Key(VK_UP);
        }
        ~Game()
        {
            scenes.Shutdown();
            visuals.Shutdown();
        }
        Game(const Game &) = delete;
        Game &operator=(const Game &) = delete;

        // One Update of the game with what the input holds now; this frame's presses and releases then end.
        void Frame(const double seconds = 0.02)
        {
            InputStateTestAccess::Pixel(input, pointer_);
            static_cast<void>(scenes.Update({seconds, total_ += seconds, ++frames_, input, audio_, std::nullopt}));
            visuals.Update(seconds);
            InputStateTestAccess::Begin(input);
        }
        void Until(const std::function<bool()> &condition, const char *what)
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
            while (!condition())
            {
                Check(std::chrono::steady_clock::now() < deadline, what);
                Frame();
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
        }
        void Key(const std::uint16_t key, const bool control = false)
        {
            if (control)
                InputStateTestAccess::Key(input, VK_LCONTROL, true);
            InputStateTestAccess::Key(input, key, true);
            Frame();
            InputStateTestAccess::Key(input, key, false);
            if (control)
                InputStateTestAccess::Key(input, VK_LCONTROL, false);
            Frame();
        }
        void PointAt(const Point canvasPoint)
        {
            pointer_ = Pixel(canvasPoint);
            Frame();
        }
        // A left click on a Canvas point: a frame to point, one to press and one to release.
        void Click(const Point canvasPoint)
        {
            PointAt(canvasPoint);
            InputStateTestAccess::Button(input, true);
            Frame();
            InputStateTestAccess::Button(input, false);
            Frame();
        }
        void Click(const std::string_view name) { Click(Middle(name)); }
        void Wheel(const Point canvasPoint, const float turn)
        {
            PointAt(canvasPoint);
            InputStateTestAccess::AddWheel(input, turn);
            Frame();
        }
        // Types into the focused control as the window reports it: the key and its text event.
        void Type(const std::wstring_view text)
        {
            for (const wchar_t character : text)
            {
                InputStateTestAccess::Text(input, {TextInputEvent::Character{static_cast<char32_t>(character)}});
                Frame();
            }
        }
        void EditKey(const std::uint16_t key)
        {
            InputStateTestAccess::Key(input, key, true);
            InputStateTestAccess::Text(input, {TextInputEvent::EditKey{key, false, false, false}});
            Frame();
            InputStateTestAccess::Key(input, key, false);
            Frame();
        }
        // Puts that many songs more (an .osu chart each, no music file) in the Songs folder; the list reads them after
        // the next LookAtSongs. Titles in no order of their files, so they come in all over the list.
        void AddSongs(const int count)
        {
            for (int song = 0; song < count; ++song)
            {
                const auto folder = folder_.Path() / L"Songs" / std::format("new-{:04}", song);
                fs::create_directories(folder);
                std::ofstream chart(folder / L"chart.osu", std::ios::binary);
                chart << "osu file format v14\n\n[General]\nAudioFilename: a.mp3\nMode: 1\n\n[Metadata]\nTitle:"
                      << std::format("Song {:04}", song * 7919 % count)
                      << "\nArtist:Test\nCreator:Test\nVersion:Oni\n\n[Difficulty]\nHPDrainRate:5\nCircleSize:5\n"
                         "OverallDifficulty:6\nApproachRate:5\nSliderMultiplier:1.4\nSliderTickRate:1\n\n"
                         "[TimingPoints]\n100,500,4,1,0,100,1,0\n\n[HitObjects]\n";
                for (int note = 0; note < NotesOfAddedSong; ++note)
                    chart << "256,192," << 100 + note * 125 << ",1,0,0:0:0:0:\n";
            }
        }
        // Lets slides and catalog work end.
        void Settle()
        {
            for (int frame = 0; frame < 20; ++frame)
                Frame();
        }
        void OpenDrawer()
        {
            Key('O', true);
            Settle();
            Check(DrawerOpen(), "Ctrl+O opens the options panel.");
        }
        [[nodiscard]] bool DrawerOpen() const { return Node("Options.Panel").IsVisible() && Node("Options.ScreenDim").IsEnabled(); }
        [[nodiscard]] Point Middle(const std::string_view name) const
        {
            const Rect bounds = Node(name).BoundsInCanvas();
            return {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
        }
        // Song select's Canvas.
        [[nodiscard]] Visual2DCanvas &Screen()
        {
            for (ScreenCanvasId id = 1; id <= MaximumTestCanvasId; ++id)
                if (auto *canvas = visuals.FindCanvas(id); canvas != nullptr && FindNamedNode(canvas->Root(), "Options.Panel"))
                    return *canvas;
            throw std::runtime_error("Song select has its Canvas.");
        }
        // The drawer's body scrolled until the control is inside it.
        void Reveal(const std::string_view name)
        {
            auto &screen = Screen();
            options_test::Reveal(screen, *screen.FindNode(Node("Options.Viewport").Id()), *screen.FindNode(Node(name).Id()));
            Settle();
        }
        [[nodiscard]] std::size_t Difficulty() const { return library.Selection().PatternIndex(); }
        [[nodiscard]] const Visual2DNode &Node(const std::string_view name) const
        {
            const auto *node = FindOnCanvases(visuals, name);
            if (node == nullptr)
                throw std::runtime_error("Missing node " + std::string(name));
            return *node;
        }
        [[nodiscard]] bool OnSongSelect() const { return scenes.CurrentSceneId() == LobbySceneId; }
        // A result screen that queued a save, and Back: whether song select took the save.
        [[nodiscard]] bool TakesSaveOnReturn()
        {
            Check(scenes.ChangeScene(ResultSceneId), "The result screen shows.");
            Frame();
            results_.PutSave(std::make_shared<const RecordSave>());
            Check(scenes.ChangeScene(LobbySceneId), "Back returns to song select.");
            Frame();
            return OnSongSelect() && results_.TakeSave() == nullptr;
        }

      private:
        static constexpr int NotesOfAddedSong = 400; // Reading them takes the list a while.
        // Canvas coordinates (from the centre, Y up, 720 high) to the window's pixels.
        [[nodiscard]] Point Pixel(const Point canvas) const
        {
            const auto size = window_.ClientSize();
            const float scale = static_cast<float>(size.height) / 720.0F;
            return {std::round(static_cast<float>(size.width) / 2 + canvas.x * scale),
                    std::round(static_cast<float>(size.height) / 2 - canvas.y * scale)};
        }
        ScopedTestFolder folder_{fs::temp_directory_path() / L"youmu-song-select-options-tests", L"game"};
        const BuiltInAssets assets_ = InstallTestAssets();
        NullRenderer renderer_;
        MeshRenderSystem meshes_;
        TextRenderSystem textRendering_;
        AudioSystem audio_;
        FixedWindowSize window_;
        QuietTextHost textHost_;
        EngineServices services_{meshes_, textRendering_, renderer_, audio_, window_, nullptr, nullptr, &textHost_};
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        SkinSetSelection skin_{assets_};
        AudioPlaybackManager playback_;
        PlayResultSlot results_;
        Point pointer_{640, 5};
        double total_{};
        std::uint64_t frames_{};

      public:
        ChartLoadWorkers workers;
        TextCatalog texts{assets_};
        OptionSettings options{folder_.Path() / L"Option.ini", assets_};
        ChartDifficulties difficulties{std::nullopt, DifficultyRules{}};
        SongLibrary library{playback_, options, assets_, workers, difficulties, SongFolders::Screen::Gameplay};
        GameplayLaunchStore launch;
        CountedSeeds seeds;
        ScreenVisual2DManager visuals;
        SceneManager scenes;
        InputState input;
    };

    // Starts the selected chart while the workers are held, runs open, lets the chart open, and gives the game time
    // to enter the play screen.
    void StartThen(Game &game, const std::function<void()> &open)
    {
        HeldWorkers held(game.workers);
        game.Key(VK_RETURN);
        Check(game.OnSongSelect(), "The chart is still opening.");
        open();
        held.Release();
        for (int frame = 0; frame < 200; ++frame)
        {
            game.Frame();
            std::this_thread::sleep_for(std::chrono::milliseconds{2});
        }
    }

    // The options a play starts with are copied when it is asked for. Opening a panel that changes them while the
    // chart still opens drops that start, so a play never begins with the options from before the change.
    void TestOpeningOptionsDropsTheStart()
    {
        {
            const auto game = std::make_unique<Game>();
            StartThen(*game, [] {});
            Check(game->scenes.CurrentSceneId() == RhythmTestSceneId, "Left alone, the chart starts.");
        }
        {
            const auto game = std::make_unique<Game>();
            StartThen(*game, [&game] { game->Key(VK_F1); });
            Check(game->OnSongSelect() && game->Node("PlayOptions.Overlay").IsVisible(),
                  "Opening Play options while the chart opens drops the start.");
        }
        {
            const auto game = std::make_unique<Game>();
            StartThen(*game, [&game] { game->Key('O', true); });
            Check(game->OnSongSelect() && game->Node("Options.Panel").IsVisible(),
                  "Opening the options panel while the chart opens drops the start.");
        }
    }

    // Every start of a play without a chosen seed draws one, and the opened session plays with the drawn one. The choice
    // stays open, so the next start draws again.
    void TestEachStartDrawsASeed()
    {
        const auto owned = std::make_unique<Game>();
        Game &game = *owned;
        // Starts the selected chart, checks that its request and its session have one seed and gives that seed.
        const auto start = [&game] {
            game.Key(VK_RETURN);
            game.Until([&game] { return !game.OnSongSelect(); }, "The chart starts.");
            const auto session = game.launch.TakeValidatedSession();
            const auto options = game.launch.Snapshot().playOptions;
            Check(session && session->Options().randomSeed == options.randomSeed, "The session plays with the request's seed.");
            Check(game.scenes.ChangeScene(LobbySceneId), "Back to song select.");
            game.Settle();
            return options.randomSeed;
        };
        auto &selection = game.library.Selection();
        Check(start() == 0 && game.seeds.Draws() == 0, "A play without Random draws no seed.");
        EditPlayOptions(selection, [](auto &options) { options.random.enabled = true; });
        constexpr std::uint64_t Starts = 12;
        for (std::uint64_t play = 0; play < Starts; ++play)
        {
            Check(start() == CountedSeeds::First + play, "Each start has the next drawn seed.");
            Check(game.seeds.Draws() == play + 1, "One start draws one seed.");
            Check(!selection.CurrentPlayOptions().randomSeed, "The choice stays without a seed.");
        }
        game.Key(VK_F1);
        auto &field = *game.Screen().FindNode(game.Node("PlayOptions.seed.Field").Id());
        Check(ui_modal::FieldInput(field).Text().empty(), "Play options still shows an empty seed.");
        game.Key(VK_F1);
        game.Settle();
        EditPlayOptions(selection, [](auto &options) { options.randomSeed = 0; });
        Check(start() == 0, "The seed 0 is played as chosen.");
        Check(start() == 0 && game.seeds.Draws() == Starts, "A chosen seed is played each time and nothing is drawn.");
        EditPlayOptions(selection, [](auto &options) { options.randomSeed.reset(); });
        Check(start() == CountedSeeds::First + Starts, "Without it a start draws again.");
    }

    // While a scan reads many songs the list is used as ever: every key and every click moves the focus, and a list
    // scrolled away from the focus stays with the songs the player looks at.
    void TestListWhileSongsLoad()
    {
        const auto owned = std::make_unique<Game>();
        Game &game = *owned;
        constexpr int Songs = 1500;
        game.AddSongs(Songs);
        game.library.CheckSongsFolder();
        auto &state = game.library.Selection();
        const auto focused = [&state] { return state.FocusedSong()->metadataPath; };
        // A card's title and its height on the screen, of the first card at or below `height`.
        const auto firstCard = [&game](const float height) {
            std::pair<std::wstring, float> first;
            for (const auto &card : game.Node("SongContent").Children())
            {
                const auto bounds = card->BoundsInCanvas();
                const auto *const title = FindNamedNode(*card, "Title");
                if (title == nullptr || bounds.y + bounds.height > height)
                    continue;
                if (first.first.empty() || bounds.y > first.second)
                    first = {std::wstring(title->GetComponent<TextVisualComponent>()->Text()), bounds.y};
            }
            return first;
        };
        game.Until([&state] { return state.VisibleSongs().size() > 50; }, "The songs come in.");
        // At either side of the focused card, which the key before the click left in the middle part of the list.
        constexpr float AsideFromFocus = 200.0F;
        constexpr float FarTurn = -30.0F; // Past the height of the view, so no part of the focused card is left.
        constexpr int Watched = 8;
        int rounds = 0, watched = 0;
        while (state.CatalogLoading())
        {
            ++rounds;
            auto before = focused();
            game.Key(state.FocusedPosition() == 0 ? VK_RIGHT : VK_LEFT);
            Check(focused() != before, "A key moves the focus while songs load.");
            const auto viewport = game.Node("SongViewport").BoundsInCanvas();
            const Point middle = game.Middle("SongViewport");
            const auto card = game.Middle(std::format("Song.{}", state.FocusedPosition()));
            before = focused();
            game.Click({middle.x, card.y > middle.y ? card.y - AsideFromFocus : card.y + AsideFromFocus});
            Check(focused() != before, "A click moves the focus while songs load.");
            game.Wheel(middle, FarTurn);
            const auto *const focusedCard = FindNamedNode(game.Node("SongContent"), std::format("Song.{}", state.FocusedPosition()));
            const bool away = focusedCard == nullptr || focusedCard->BoundsInCanvas().y > viewport.y + viewport.height;
            // At the end of the list the turn cannot take the focused card out of view.
            if (!away)
                continue;
            ++watched;
            const auto seen = firstCard(viewport.y + viewport.height);
            for (int frame = 0; frame < Watched; ++frame)
                game.Frame();
            const auto after = firstCard(viewport.y + viewport.height);
            // Far down a long list a place is only as fine as a float.
            const bool still = std::abs(after.second - seen.second) < 0.05F;
            Check(after.first == seen.first && still, "A scrolled list stays with its songs while others come in.");
        }
        Check(rounds > 3 && watched > 1, "The songs took long enough to be read.");
        Check(state.VisibleSongs().size() == Songs + 1, "Every song is listed at the end.");
        std::cout << "The list while " << Songs << " songs load: " << rounds << " rounds of a key, a click and the wheel, " << watched
                  << " of them scrolled away\n";
    }

    // The save a play's result left goes to the record list, which opens that record's page (TestSavedRecordPage).
    void TestSaveIsTakenOnReturn()
    {
        const auto game = std::make_unique<Game>();
        Check(game->TakesSaveOnReturn() && game->TakesSaveOnReturn(), "Song select takes the save each time it returns.");
    }

    // osu!lazer's settings panel: what is behind the open drawer takes no click; a press and release out there only
    // closes the drawer.
    void TestClicksOutsideClose()
    {
        const auto owned = std::make_unique<Game>();
        Game &game = *owned;
        Check(game.Difficulty() == 0, "The first difficulty is chosen.");
        for (const std::string_view target : {"Difficulty.1", "Go", "OptionSelect", "PlayOptions", "GameModeSelect", "SearchInput"})
        {
            const std::string at(target);
            game.OpenDrawer();
            game.Click(target);
            Check(!game.DrawerOpen(), "A click outside closes the drawer: " + at);
            game.Settle();
            Check(!game.Node("Options.Panel").IsVisible(), "It stays closed (the gear does not open it again): " + at);
            Check(game.OnSongSelect() && game.Difficulty() == 0, "The click itself does nothing: " + at);
            Check(!game.Node("PlayOptions.Overlay").IsVisible(), "No other panel opens: " + at);
        }
        game.Click("Difficulty.1");
        Check(game.Difficulty() == 1, "The next click reaches the list.");

        // Right and middle clicks outside close it too and open no menu.
        for (const MouseButton button : {MouseButton::Right, MouseButton::Middle})
        {
            game.OpenDrawer();
            game.PointAt(game.Middle("Difficulty.0"));
            InputStateTestAccess::AnyButton(game.input, button, true);
            game.Frame();
            Check(game.DrawerOpen(), "The press alone closes nothing.");
            InputStateTestAccess::AnyButton(game.input, button, false);
            game.Frame();
            Check(!game.DrawerOpen() && game.Difficulty() == 1, "The release closes it.");
            game.Settle();
        }

        // Right after the close, while the drawer still slides out, the screen takes input again.
        game.OpenDrawer();
        game.Click("Go");
        Check(game.Node("Options.Panel").IsVisible() && !game.DrawerOpen(), "The drawer is sliding out.");
        game.Click("Difficulty.0");
        Check(game.Difficulty() == 0, "A click during the slide counts.");
        game.Click("Go");
        game.Until([&game] { return !game.OnSongSelect(); }, "GO starts the chart.");
    }

    // A press that begins on one side and ends on the other closes nothing.
    void TestDragsAcrossTheEdge()
    {
        const auto owned = std::make_unique<Game>();
        Game &game = *owned;
        game.OpenDrawer();
        game.Reveal("Options.Volume.Music");
        const auto &track = game.Node("Options.Volume.Music");
        auto &slider = *game.Screen().FindNode(track.Id());
        const int before = game.options.Values().volumes.music;
        game.PointAt(options_test::SliderPoint(slider, .5F));
        InputStateTestAccess::Button(game.input, true);
        game.Frame();
        game.PointAt(game.Middle("Difficulty.1"));
        InputStateTestAccess::Button(game.input, false);
        game.Frame();
        game.Settle();
        Check(game.DrawerOpen() && game.Difficulty() == 0, "A drag from the drawer let go outside keeps it open.");
        Check(game.options.Values().volumes.music != before, "The dragged volume is saved.");

        game.PointAt(game.Middle("Difficulty.1"));
        InputStateTestAccess::Button(game.input, true);
        game.Frame();
        game.PointAt(game.Middle("Options.Title"));
        InputStateTestAccess::Button(game.input, false);
        game.Frame();
        Check(game.DrawerOpen(), "A press from outside let go over the drawer keeps it open.");

        // Another window comes to the front during the press, and the player clicks outside later.
        game.PointAt(game.Middle("Difficulty.1"));
        InputStateTestAccess::Button(game.input, true);
        game.Frame();
        InputStateTestAccess::LoseWindow(game.input);
        game.Frame();
        game.Settle();
        Check(game.DrawerOpen(), "A press lost to another window closes nothing.");
        game.Click("Difficulty.1");
        Check(!game.DrawerOpen() && game.Difficulty() == 0, "The next whole click does.");
    }

    void TestKeysStayWithTheDrawer()
    {
        const auto owned = std::make_unique<Game>();
        Game &game = *owned;
        game.OpenDrawer();
        const float section = game.Node("Options.Section.Audio").BoundsInCanvas().y;
        for (const std::uint16_t key : std::initializer_list<std::uint16_t>{VK_RETURN, VK_SPACE, VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_F1})
        {
            game.Key(key);
            game.Settle();
            Check(game.DrawerOpen() && game.OnSongSelect() && game.Difficulty() == 0, "No key reaches song select: " + std::to_string(key));
        }
        Check(!game.Node("PlayOptions.Overlay").IsVisible(), "F1 opens nothing over the drawer.");
        Check(game.Node("Options.Section.Audio").BoundsInCanvas().y == section, "Up and Down do not move the drawer's sections.");
        game.Key('F', true);
        game.Type(L"zzz");
        Check(game.DrawerOpen() && !game.library.Selection().VisibleSongs().empty(), "Ctrl+F starts no search.");

        game.Key(VK_ESCAPE);
        Check(!game.DrawerOpen() && game.OnSongSelect(), "Esc closes the drawer only.");
        game.OpenDrawer();
        game.Key('O', true);
        Check(!game.DrawerOpen(), "Ctrl+O closes it.");
        game.Settle();
        game.Key(VK_DOWN);
        Check(game.Difficulty() == 1, "With the drawer closed the keys are song select's again.");
        // The drawer lets Esc go as soon as it closes, also while it slides out.
        game.OpenDrawer();
        game.Key(VK_ESCAPE);
        game.Key(VK_ESCAPE);
        game.Until([&game] { return game.scenes.CurrentSceneId() == LogoSceneId; }, "The next Esc leaves for the title.");
    }

    void TestControlsInUse()
    {
        const auto owned = std::make_unique<Game>();
        Game &game = *owned;
        // Typing a number: Enter takes it, a click outside takes it and closes the drawer.
        const auto type = [&game](const std::wstring_view text) {
            game.OpenDrawer();
            game.Reveal("Options.Offset.Input");
            game.Click("Options.Offset.Input");
            InputStateTestAccess::Text(game.input, {TextInputEvent::EditKey{'A', true, false, false}});
            game.Frame();
            game.Type(text);
        };
        type(L"12");
        game.EditKey(VK_RETURN);
        game.Settle();
        Check(game.options.Values().globalOffsetMs == 12 && game.DrawerOpen() && game.OnSongSelect(), "Enter takes the offset only.");
        game.Key(VK_ESCAPE);
        game.Settle();
        type(L"34");
        game.Click("Go");
        game.Settle();
        Check(game.options.Values().globalOffsetMs == 34 && !game.DrawerOpen() && game.OnSongSelect(),
              "A click outside takes the typed offset and closes the drawer, and GO does not start.");

        // An open list: the first click outside closes the list, the second the drawer.
        game.OpenDrawer();
        game.Reveal("Options.Language.Combo");
        game.Click("Options.Language.Combo");
        auto &combo = *game.Screen().FindNode(game.Node("Options.Language.Combo").Id());
        Check(ui_kit::DropdownOf(combo).IsOpen(), "The list opens.");
        game.Click("Difficulty.1");
        Check(!ui_kit::DropdownOf(combo).IsOpen() && game.DrawerOpen(), "The first click closes the list.");
        game.Click("Difficulty.1");
        Check(!game.DrawerOpen() && game.Difficulty() == 0, "The second closes the drawer.");
        game.Settle();

        // Waiting for the restart key: Enter is an answer, and a click outside gives the wait up.
        game.OpenDrawer();
        game.Reveal("Options.RestartKey");
        const auto restart = game.options.Values().restartKey;
        game.Click("Options.RestartKey");
        game.Click("Difficulty.1");
        game.Settle();
        game.Key('P');
        Check(game.options.Values().restartKey == restart && !game.DrawerOpen() && game.OnSongSelect(), "The wait ended with the drawer.");

        // The key settings window covers everything: neither keys nor clicks around it reach the drawer or the list.
        game.OpenDrawer();
        game.Reveal("Options.Taiko.OpenKeys");
        game.Click("Options.Taiko.OpenKeys");
        game.Settle();
        for (const Point at : {game.Middle("Options.Taiko.Title"), game.Middle("Go")})
        {
            game.PointAt(at);
            game.Key(VK_RETURN);
            game.Key(VK_DOWN);
            game.Settle();
            Check(game.OnSongSelect() && game.Difficulty() == 0, "The key settings window keeps the keys.");
        }
        game.Click("Go");
        game.Settle();
        Check(game.DrawerOpen() && game.Node("Options.Taiko.Keys.Panel").BoundsInCanvas().width > 0, "A click beside it closes nothing.");
        game.Key(VK_ESCAPE);
        game.Key(VK_ESCAPE);
        Check(!game.DrawerOpen() && game.OnSongSelect(), "Esc closes the window, then the drawer.");
    }

    // The screen behind: half as bright and 5% of the drawer's width to the right, with the drawer's slide, at every
    // aspect; the drawer's edge is where the two sides part.
    void TestDimAndShift()
    {
        for (const WindowResolution size : {WindowResolution{1024, 768}, {1280, 720}, {1680, 720}, {2560, 720}})
        {
            const std::string at = " at " + std::to_string(size.width) + "x" + std::to_string(size.height);
            const auto owned = std::make_unique<Game>(size);
            Game &game = *owned;
            const Point before = game.Middle("Go");
            game.OpenDrawer();
            const float half = game.Screen().LogicalSize().width / 2;
            Check(std::abs(game.Middle("Go").x - before.x - 21.6F) < .01F && std::abs(game.Middle("Go").y - before.y) < .01F,
                  "The screen moves 21.6 right" + at);
            const auto &dim = game.Node("Options.ScreenDim");
            const Rect cover = dim.BoundsInCanvas();
            const Color colour = dim.GetComponent<SpriteVisualComponent>()->Style().normal;
            Check(colour.alpha == .5F && colour.red == 0, "The dim halves the brightness" + at);
            Check(std::abs(cover.x + half) < .1F && std::abs(cover.width - half * 2) < .1F, "It covers the whole screen" + at);
            const Rect drawer = game.Node("Options.Panel").BoundsInCanvas();
            game.Click(Point{drawer.x + drawer.width - 3, 355});
            Check(game.DrawerOpen(), "A click just inside the drawer stays there" + at);
            game.Click(Point{drawer.x + drawer.width + 3, 355});
            Check(!game.DrawerOpen(), "A click just outside closes it" + at);
            float last = game.Middle("Go").x;
            for (int frame = 0; frame < 15; ++frame)
            {
                game.Frame();
                Check(game.Middle("Go").x <= last, "The screen slides back with the drawer" + at);
                last = game.Middle("Go").x;
            }
            Check(std::abs(last - before.x) < .001F && !dim.IsVisible(), "It ends where it was, undimmed" + at);
        }
    }

    // Quick repeated use: open, close in every way, choose difficulties and start charts that a reopened drawer drops.
    void TestRepeatedUse()
    {
        const auto owned = std::make_unique<Game>();
        Game &game = *owned;
        const auto count = [](const Visual2DNode &node, const auto &self) -> std::size_t {
            std::size_t nodes = 1;
            for (const auto &child : node.Children())
                nodes += self(*child, self);
            return nodes;
        };
        game.OpenDrawer();
        game.Click("Go");
        game.Settle();
        const std::size_t nodes = count(game.Screen().Root(), count);
        for (int round = 0; round < 300; ++round)
        {
            game.Key('O', true);
            switch (round % 4)
            {
            case 0: game.Key(VK_ESCAPE); break;
            case 1: game.Click("Difficulty.1"); break;
            case 2: game.Key('O', true); break;
            default: game.Click("OptionSelect"); break;
            }
            Check(!game.DrawerOpen() && game.OnSongSelect(), "Every way closes the drawer.");
            if (round % 10 == 9)
            {
                // The next round's Ctrl+O comes in the frame after this start and drops it.
                InputStateTestAccess::Key(game.input, VK_RETURN, true);
                game.Frame();
                InputStateTestAccess::Key(game.input, VK_RETURN, false);
            }
        }
        game.Key('O', true);
        game.Key(VK_ESCAPE);
        game.Settle();
        Check(game.OnSongSelect() && count(game.Screen().Root(), count) == nodes, "No node is left behind.");
    }
} // namespace

int main()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        TestListWhileSongsLoad();
        TestOpeningOptionsDropsTheStart();
        TestEachStartDrawsASeed();
        TestSaveIsTakenOnReturn();
        TestClicksOutsideClose();
        TestDragsAcrossTheEdge();
        TestKeysStayWithTheDrawer();
        TestControlsInUse();
        TestDimAndShift();
        TestRepeatedUse();
        std::cout << "Song select options tests passed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
