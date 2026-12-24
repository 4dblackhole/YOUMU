// Title music player controls through the production LogoView: keys, buttons, seek bar
// click and drag, the empty state, and Space no longer running the menu.
#include <Windows.h>
#include "App/AssetPaths.h"
#include "GameScene/YOUMULogoScene/Submodules/LogoView.h"
#include "OptionsTestPoints.h"
#include "YOUMUAssets.h"
#include "TestAssets.h"
#include "../CommandChecks.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <iostream>
#include <optional>
#include <map>
#include <set>
#include <utility>
#include <stdexcept>
#include <string>
#include <variant>
#include "../TestFailureReporting.h"

namespace PhantomCore
{
    // What the test window last reported: the pointer position and the input clock. The harness owns one and lends
    // it to each frame it builds, so nothing carries over between harnesses.
    struct TestPointer
    {
        std::optional<std::pair<std::int32_t, std::int32_t>> last;
        std::int64_t ticks{100};
    };

    struct InputStateTestAccess
    {
        // A frame forgets whether the mouse is inside the window; the window reports it again each frame.
        static void Begin(InputState &input, const TestPointer &pointer)
        {
            input.BeginUpdate();
            if (pointer.last)
                input.SetMousePosition(pointer.last->first, pointer.last->second, true);
        }
        static void Key(InputState &input, const std::uint16_t key, const bool down) { input.SetKey(key, down, 1); }
        // A text event as the window's text input host records it while a node has the keyboard focus.
        static void Text(InputState &input, TextInputEvent event)
        {
            input.SetTextRecording(true);
            input.PushTextEvent(std::move(event));
        }
        // Window pixels with a top-left origin; a 1280x720 window maps them one to one onto the title board.
        static void Pointer(InputState &input, TestPointer &pointer, const float x, const float y)
        {
            pointer.last = std::pair{static_cast<std::int32_t>(x), static_cast<std::int32_t>(y)};
            input.SetMousePosition(pointer.last->first, pointer.last->second, true);
        }
        // Pointer events arrive in QPC order, so every button change gets a later timestamp.
        static void Button(InputState &input, TestPointer &pointer, const bool down)
        {
            input.SetMouseButton(MouseButton::Left, down, ++pointer.ticks);
        }
        static void Wheel(InputState &input, TestPointer &pointer, const float delta)
        {
            input.AddMouseWheel(delta, ++pointer.ticks);
        }
    };
} // namespace PhantomCore

using namespace PhantomCore;

namespace
{
    namespace fs = std::filesystem;
    using Access = InputStateTestAccess;

    void Check(const bool value, const char *message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    class Renderer final : public Visual2DRenderSystem
    {
      public:
        // Every file is 1920x1080, read at the size step asked for (ImageFitExtent) like the D3D12 renderer.
        std::variant<ImageHandle, std::string> LoadImageFile(const fs::path &, const ImageFit fit) override
        {
            if (failLoads)
                return std::string("The art does not decode.");
            steps[++loaded] = ImageFitStep(fit);
            releasedAtLoad[loaded] = released.size();
            return ImageHandle{loaded};
        }
        // How many images had been released when each image was loaded, and whether loads fail.
        std::map<std::uint64_t, std::size_t> releasedAtLoad;
        bool failLoads{};
        // A released image reports no size, as the D3D12 renderer's does.
        std::optional<Size> GetImageSize(ImageHandle image) const noexcept override
        {
            const auto step = steps.find(image.value);
            if (released.contains(image.value) || step == steps.end())
                return std::nullopt;
            const ImageExtent read = ImageFitExtent(1920, 1080, step->second);
            return Size{static_cast<float>(read.width), static_cast<float>(read.height)};
        }
        std::map<std::uint64_t, std::uint32_t> steps;
        void ReleaseImage(ImageHandle image) noexcept override { released.insert(image.value); }
        std::set<std::uint64_t> released;
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point, std::uint32_t) override {}
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &, Size, const Float4x4 &) override {}
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t,
                                                                                      std::uint32_t) override
        {
            return {};
        }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override {}
        std::uint64_t loaded{};
    };

    Visual2DNode &Find(Visual2DNode &root, const std::string_view name)
    {
        const auto search = [&](auto &&self, Visual2DNode &node) -> Visual2DNode * {
            if (node.Name() == name)
                return &node;
            for (const auto &child : node.Children())
                if (auto *found = self(self, *child))
                    return found;
            return nullptr;
        };
        auto *found = search(search, root);
        Check(found != nullptr, "A title player node is missing.");
        return *found;
    }

    std::wstring Text(Visual2DNode &root, const std::string_view name)
    {
        return std::wstring(Find(root, name).GetComponent<TextVisualComponent>()->Text());
    }

    class TitleHarness
    {
      public:
        TitleHarness()
            : options_(fs::temp_directory_path() / L"youmu-title-player-tests" / L"unused.ini", assets_),
              services_{meshes_, textRendering_, renderer_, audio_, window_},
              view_(visuals_, texts_, options_, skin_, theme_)
        {
            // Selected like the game client selects its one at start.
            skin_.Initialize(L"Default Skin");
            visuals_.Initialize(renderer_, {1280, 720});
            view_.Initialize(services_);
            view_.BeginScene();
        }
        ~TitleHarness() { view_.Shutdown(); }
        TitleHarness(const TitleHarness &) = delete;
        TitleHarness &operator=(const TitleHarness &) = delete;

        template <typename Setup> LogoCommand Frame(const TitlePlayerDisplay &display, Setup setup)
        {
            Access::Begin(input_, pointer_);
            setup(input_, pointer_);
            view_.SetPlayer(display);
            return view_.Update(input_, 1.0 / 60.0);
        }
        LogoCommand Key(const TitlePlayerDisplay &display, const std::uint16_t key)
        {
            const auto command = Frame(display, [key](InputState &input, TestPointer &) { Access::Key(input, key, true); });
            static_cast<void>(Frame(display, [key](InputState &input, TestPointer &) { Access::Key(input, key, false); }));
            return command;
        }
        // Hover, press in the next frame and release in the one after, as a real click arrives.
        LogoCommand Click(const TitlePlayerDisplay &display, const float x, const float y)
        {
            static_cast<void>(Frame(display, [x, y](InputState &input, TestPointer &pointer) { Access::Pointer(input, pointer, x, y); }));
            const auto pressed = Frame(display, [](InputState &input, TestPointer &pointer) { Access::Button(input, pointer, true); });
            const auto released = Frame(display, [](InputState &input, TestPointer &pointer) { Access::Button(input, pointer, false); });
            Check(!pressed.player || !released.player, "One click reports one player request.");
            return pressed.player ? pressed : released;
        }
        Visual2DNode &Root() { return visuals_.FindCanvas(1)->Root(); }
        Visual2DCanvas &Canvas() { return *visuals_.FindCanvas(1); }
        OptionSettings &Options() { return options_; }
        ScreenVisual2DManager &Visuals() { return visuals_; }
        [[nodiscard]] std::uint64_t Loaded() const { return renderer_.loaded; }
        [[nodiscard]] bool Released(std::uint64_t image) const { return renderer_.released.contains(image); }
        [[nodiscard]] std::uint32_t StepOf(std::uint64_t image) const { return renderer_.steps.at(image); }
        [[nodiscard]] std::size_t ReleasedCount() const { return renderer_.released.size(); }
        [[nodiscard]] std::size_t ReleasedAtLoad(std::uint64_t image) const { return renderer_.releasedAtLoad.at(image); }
        void FailLoads(const bool fail) { renderer_.failLoads = fail; }
        [[nodiscard]] std::optional<Size> SizeOf(ImageHandle image) const { return renderer_.GetImageSize(image); }
        void Resize(const std::uint32_t width, const std::uint32_t height)
        {
            window_.SetClientSize({width, height});
            visuals_.OnResize(width, height);
            view_.OnResize(width, height);
        }

      private:
        Renderer renderer_;
        ScreenVisual2DManager visuals_;
        MeshRenderSystem meshes_;
        TextRenderSystem textRendering_;
        AudioSystem audio_;
        // The window lent to the view through services_; declared before them.
        FixedWindowSize window_{{1280, 720}};
        // The harness's own assets, fonts, texts, options and skin selection, lent to the view; declared before it.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        TextCatalog texts_{assets_};
        OptionSettings options_;
        EngineServices services_;
        SkinSetSelection skin_{assets_};
        LogoView view_;
        InputState input_;
        TestPointer pointer_;
    };

    // Board coordinates of the UI-02 title player at 1280x720 (top-left origin).
    constexpr float PlayX = 542.0F, StopX = 606.0F, NextX = 658.0F, ButtonY = 250.0F;
    constexpr float SeekLeft = 558.0F, SeekWidth = 352.0F, SeekY = 208.0F;


    void EmptyLibraryDisablesThePlayer()
    {
        const auto owner = std::make_unique<TitleHarness>(); // On the heap: tests keep their stack small.
        auto &title = *owner;
        const TitlePlayerDisplay empty;
        for (const auto key : {static_cast<std::uint16_t>(VK_SPACE), static_cast<std::uint16_t>(VK_LEFT),
                               static_cast<std::uint16_t>(VK_RIGHT)})
        {
            const auto command = title.Key(empty, key);
            Check(!command.player && !command.menu, "Without a song the player keys do nothing, Space included.");
        }
        Check(!title.Click(empty, PlayX, ButtonY).player && !title.Click(empty, NextX, ButtonY).player &&
                  !title.Click(empty, SeekLeft + SeekWidth * 0.5F, SeekY).player,
              "Without a song the buttons and the seek bar are off.");
        auto &root = title.Root();
        Check(!Find(root, "YOUMU.PlayerPlay").IsEnabled() && !Find(root, "YOUMU.PlayerSeek").IsEnabled(),
              "The empty player shows its controls disabled.");
        Check(Text(root, "YOUMU.PlayerTitle").empty() && Text(root, "YOUMU.PlayerArtist").empty() &&
              Text(root, "YOUMU.PlayerElapsed").empty(),
              "The empty player leaves every caption blank instead of borrowing another song.");
        Check(Text(root, "YOUMU.PlayerLength").empty(),
              "The empty player leaves every caption blank instead of borrowing another song.");
        Check(Find(root, "YOUMU.PlayerArtworkEmpty").IsVisible() && !Find(root, "YOUMU.PlayerArtwork").IsVisible(),
              "The empty player shows the empty art box.");
        const auto enter = title.Key(empty, VK_RETURN);
        Check(Asks<LogoMenuCommand::StartGame>(enter.menu) && !enter.player, "Enter still runs the selected menu item.");
    }

    void SongPlayerKeysAndButtons()
    {
        const auto owner = std::make_unique<TitleHarness>(); // On the heap: tests keep their stack small.
        auto &title = *owner;
        TitlePlayerDisplay song;
        song.song = TitlePlayerSong{L"Angel Dream", L"Takahashi", L"chart-background.png"};
        song.playback.playing = true;
        song.playback.positionMicroseconds = 37'000'000;
        song.playback.durationMicroseconds = 104'000'000;

        static_cast<void>(title.Frame(song, [](InputState &, TestPointer &) {}));
        auto &root = title.Root();
        Check(Text(root, "YOUMU.PlayerTitle") == L"Angel Dream" && Text(root, "YOUMU.PlayerArtist") == L"Takahashi",
              "The player shows the song's title and artist.");
        Check(Text(root, "YOUMU.PlayerElapsed") == L"0:37" && Text(root, "YOUMU.PlayerLength") == L"1:44",
              "The player shows elapsed time and length.");
        Check(Find(root, "YOUMU.PlayerArtwork").IsVisible(), "The chart background becomes the album art.");
        const auto &art = *Find(root, "YOUMU.PlayerArtwork").GetComponent<SpriteVisualComponent>();
        Check(std::abs(art.UvScale().x - 0.5625F) < 0.002F && art.UvScale().y == 1.0F,
              "A wide background is cropped to its centre square.");
        {
            // The player holds its own lease of the art: nothing else can release it, and the same song reads nothing.
            const auto before = title.Loaded();
            const ImageHandle shownArt = art.Style().normalImage;
            Check(title.Visuals().LeaseCount(shownArt) == 1, "The player leases the album art it shows.");
            static_cast<void>(title.Frame(song, [](InputState &, TestPointer &) {}));
            Check(title.Loaded() == before && art.Style().normalImage.value == shownArt.value &&
                      Find(root, "YOUMU.PlayerArtwork").IsVisible(),
                  "The same song keeps its album art without a read.");
            // Another song: the player keeps one album art, so the previous one is released.
            const auto previous = art.Style().normalImage.value;
            auto next = song;
            next.song->artwork = L"next-background.png";
            static_cast<void>(title.Frame(next, [](InputState &, TestPointer &) {}));
            Check(title.Released(previous) && art.Style().normalImage.value == title.Loaded(),
                  "Changing songs releases the previous album art.");
        }

        {
            // The art box is 160x160 board units: at 1280x720 it is read at the 256 step (456x256 of 1920x1080).
            const auto shown = [&] { return art.Style().normalImage; };
            const auto atStart = shown();
            const auto size = title.SizeOf(atStart);
            Check(title.StepOf(atStart.value) == 256 && size && size->height == 256,
                  "The album art is read just large enough for its box.");
            const auto releasedBefore = title.ReleasedCount();
            title.Resize(2560, 1440);
            Check(title.StepOf(shown().value) == 512 && title.Released(atStart.value) &&
                      Find(root, "YOUMU.PlayerArtwork").IsVisible(),
                  "A window that needs the next step reads the art again and releases the smaller one.");
            const auto larger = shown();
            Check(title.ReleasedAtLoad(larger.value) == releasedBefore,
                  "The larger art is registered before the smaller one is released (it may borrow its texture).");
            title.Resize(1920, 1080);
            title.Resize(1280, 720);
            Check(shown().value == larger.value, "A smaller window keeps the art it has.");
            // Back and forth: one read per step reached.
            const auto loadsBefore = title.Loaded();
            for (int round = 0; round < 50; ++round)
                title.Resize(round % 2 == 0 ? 2560U : 640U, round % 2 == 0 ? 1440U : 360U);
            Check(title.Loaded() == loadsBefore, "Resizing within the steps already read reads nothing.");
            // A larger read that fails keeps the art that was showing (re-entering the title after a resize).
            const auto kept = shown();
            title.FailLoads(true);
            title.Resize(3840, 2160);
            title.FailLoads(false);
            Check(shown().value == kept.value && !title.Released(kept.value) &&
                      Find(root, "YOUMU.PlayerArtwork").IsVisible(),
                  "A failed read for a larger window keeps the album art shown.");
            title.Resize(1280, 720);
        }

        const auto space = title.Key(song, VK_SPACE);
        Check(Asks<TitlePlayerCommand::TogglePlay>(space.player) && !space.menu, "Space plays or pauses and no longer runs the menu.");
        Check(Asks<TitlePlayerCommand::Previous>(title.Key(song, VK_LEFT).player), "Left goes to the previous song.");
        Check(Asks<TitlePlayerCommand::Next>(title.Key(song, VK_RIGHT).player), "Right goes to the next song.");
        const auto enter = title.Key(song, VK_RETURN);
        Check(Asks<LogoMenuCommand::StartGame>(enter.menu) && !enter.player, "Enter runs the menu while a song plays.");

        const auto exit = title.Click(song, 640.0F, 562.0F);
        Check(Asks<LogoMenuCommand::Quit>(exit.menu) && !exit.player, "Menu items still respond to clicks below the player.");
        Check(Asks<TitlePlayerCommand::TogglePlay>(title.Click(song, PlayX, ButtonY).player), "The play button plays or pauses.");
        Check(Asks<TitlePlayerCommand::Stop>(title.Click(song, StopX, ButtonY).player), "The stop button stops.");
        Check(Asks<TitlePlayerCommand::Next>(title.Click(song, NextX, ButtonY).player), "The next button goes to the next song.");

        // Drag: the bar follows the pointer while held and seeks only on release.
        const auto pressed = title.Frame(song, [](InputState &input, TestPointer &pointer) {
            Access::Pointer(input, pointer, SeekLeft + SeekWidth * 0.25F, SeekY);
            Access::Button(input, pointer, true);
        });
        Check(!pressed.player && Text(root, "YOUMU.PlayerElapsed") == L"0:26",
              "Pressing the seek bar previews the position without seeking.");
        const auto dragged = title.Frame(song, [](InputState &input, TestPointer &pointer) {
            Access::Pointer(input, pointer, SeekLeft + SeekWidth * 0.5F, SeekY + 30.0F);
        });
        Check(!dragged.player && Text(root, "YOUMU.PlayerElapsed") == L"0:52",
              "Dragging keeps following the pointer, even off the bar.");
        const auto released = title.Frame(song, [](InputState &input, TestPointer &pointer) { Access::Button(input, pointer, false); });
        Check(Asks<TitlePlayerCommand::Seek>(released.player) && std::abs(std::get<TitlePlayerCommand::Seek>(*released.player).ratio - 0.5F) < 0.01F,
              "Releasing seeks to where the drag ended.");
        static_cast<void>(title.Frame(song, [](InputState &, TestPointer &) {}));
        Check(Text(root, "YOUMU.PlayerElapsed") == L"0:37", "After the drag the bar shows the playing position again.");

        const auto clicked = title.Click(song, SeekLeft + SeekWidth * 0.75F, SeekY);
        Check(Asks<TitlePlayerCommand::Seek>(clicked.player) && std::abs(std::get<TitlePlayerCommand::Seek>(*clicked.player).ratio - 0.75F) < 0.01F,
              "Clicking the seek bar seeks there.");
        Check(!title.Click(song, SeekLeft - 20.0F, SeekY).player, "A click beside the bar does not seek.");

        auto unknownLength = song;
        unknownLength.playback.durationMicroseconds.reset();
        Check(!title.Click(unknownLength, SeekLeft + SeekWidth * 0.5F, SeekY).player,
              "The bar cannot seek before the song's length is known.");

        // The options panel owns the keyboard while it is open.
        static_cast<void>(title.Frame(song, [](InputState &input, TestPointer &) {
            Access::Key(input, VK_LCONTROL, true);
            Access::Key(input, 'O', true);
        }));
        static_cast<void>(title.Frame(song, [](InputState &input, TestPointer &) {
            Access::Key(input, VK_LCONTROL, false);
            Access::Key(input, 'O', false);
        }));
        Check(!title.Key(song, VK_SPACE).player, "Player keys are ignored while the options panel is open.");
    }
    // The options drawer on the title screen: a drop-down list there takes the keys, and Escape closes only the
    // list, not the drawer.
    void OptionsListKeys()
    {
        const auto owner = std::make_unique<TitleHarness>(); // On the heap: tests keep their stack small.
        auto &title = *owner;
        const TitlePlayerDisplay empty;
        static_cast<void>(title.Frame(empty, [](InputState &input, TestPointer &) {
            Access::Key(input, VK_LCONTROL, true);
            Access::Key(input, 'O', true);
        }));
        for (int frame = 0; frame < 20; ++frame)
            static_cast<void>(title.Frame(empty, [](InputState &input, TestPointer &) {
                Access::Key(input, VK_LCONTROL, false);
                Access::Key(input, 'O', false);
            }));
        auto &panel = Find(title.Root(), "Options.Panel");
        auto &combo = Find(title.Root(), "Options.Language.Combo");
        Check(panel.IsVisible(), "Ctrl+O opens the options drawer on the title screen.");
        const Rect box = combo.BoundsInCanvas();
        // The title Canvas is 1280x720 with its origin at the centre and Y up; the window is the same size.
        static_cast<void>(title.Click(empty, box.x + box.width * .5F + 640.0F, 360.0F - (box.y + box.height * .5F)));
        auto &dropdown = ui_kit::DropdownOf(combo);
        Check(dropdown.IsOpen(), "A click opens the language list.");
        static_cast<void>(title.Frame(empty, [](InputState &input, TestPointer &) {
            Access::Key(input, VK_ESCAPE, true);
            // The open list has the keyboard, so the window reports the key to it as a text event as well.
            Access::Text(input, {TextInputEvent::EditKey{VK_ESCAPE, false, false, false}});
        }));
        static_cast<void>(title.Frame(empty, [](InputState &input, TestPointer &) { Access::Key(input, VK_ESCAPE, false); }));
        Check(!dropdown.IsOpen() && panel.IsVisible(), "Escape closes the list and leaves the drawer open.");
    }
    // The open drawer holds the title: no menu or player key or click works, a click outside only closes the drawer,
    // and the title stands dimmed and a little right meanwhile.
    void OptionsHoldTheTitle()
    {
        const auto owner = std::make_unique<TitleHarness>(); // On the heap: tests keep their stack small.
        auto &title = *owner;
        TitlePlayerDisplay song;
        song.song = TitlePlayerSong{};
        const auto idle = [&title, &song](const int frames) {
            for (int frame = 0; frame < frames; ++frame)
                static_cast<void>(title.Frame(song, [](InputState &, TestPointer &) {}));
        };
        const auto open = [&title, &song, &idle] {
            static_cast<void>(title.Frame(song, [](InputState &input, TestPointer &) {
                Access::Key(input, VK_LCONTROL, true);
                Access::Key(input, 'O', true);
            }));
            static_cast<void>(title.Frame(song, [](InputState &input, TestPointer &) {
                Access::Key(input, VK_LCONTROL, false);
                Access::Key(input, 'O', false);
            }));
            idle(20);
        };
        auto &panel = Find(title.Root(), "Options.Panel");
        auto &dim = Find(title.Root(), "Options.ScreenDim");
        auto &menu = Find(title.Root(), "YOUMU.GameStart");
        const float before = menu.BoundsInCanvas().x;
        open();
        Check(panel.IsVisible() && dim.IsVisible(), "The drawer opens over a dimmed title.");
        Check(std::abs(menu.BoundsInCanvas().x - before - 21.6F) < .01F, "The title moves 21.6 right.");
        for (const auto key : {VK_RETURN, VK_SPACE, VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN})
        {
            const auto command = title.Key(song, static_cast<std::uint16_t>(key));
            Check(!command.player && !command.menu, "No key reaches the title under the open drawer.");
        }
        const Rect start = menu.BoundsInCanvas();
        const Point onMenu{start.x + start.width * .5F + 640.0F, 360.0F - (start.y + start.height * .5F)};
        const auto click = [&title, &song](const Point at) { return title.Click(song, at.x, at.y); };
        auto command = click(onMenu);
        Check(!command.menu && !dim.IsEnabled(), "A click on the menu only closes the drawer.");
        idle(20);
        Check(!panel.IsVisible() && !dim.IsVisible() && std::abs(menu.BoundsInCanvas().x - before) < .001F, "The title is back.");
        open();
        command = click({NextX + 21.6F, ButtonY});
        Check(!command.player && !dim.IsEnabled(), "A click on the player only closes the drawer.");
        command = click({NextX, ButtonY});
        Check(command.player.has_value(), "The next click works at once, also during the slide.");
        idle(20);
        command = click(onMenu);
        Check(command.menu.has_value(), "The menu works again.");
        open();
        static_cast<void>(title.Key(song, VK_ESCAPE));
        Check(!dim.IsEnabled(), "Escape closes the drawer.");
        Check(title.Key(song, VK_RETURN).menu.has_value(), "Enter runs the menu again at once.");
    }
    // A volume slider in the title's options drawer saves where it was let go when the last move and the release come
    // in one Update: the drawer hears both actions, and the release saves.
    void OptionsSliderSavesOnTheTitle()
    {
        // The harness's Option.ini folder, made so the drawer can save; removed again at the end.
        const auto folder = fs::temp_directory_path() / L"youmu-title-player-tests";
        fs::create_directories(folder);
        const auto owner = std::make_unique<TitleHarness>(); // On the heap: tests keep their stack small.
        auto &title = *owner;
        const TitlePlayerDisplay empty;
        static_cast<void>(title.Frame(empty, [](InputState &input, TestPointer &) {
            Access::Key(input, VK_LCONTROL, true);
            Access::Key(input, 'O', true);
        }));
        for (int frame = 0; frame < 20; ++frame)
            static_cast<void>(title.Frame(empty, [](InputState &input, TestPointer &) {
                Access::Key(input, VK_LCONTROL, false);
                Access::Key(input, 'O', false);
            }));
        // The title Canvas is 1280x720 with its origin at the centre and Y up; the window is the same size.
        // The wheel over the drawer scrolls its body until the music volume row is inside it, as a player scrolls.
        auto &track = Find(title.Root(), "Options.Volume.Music");
        const Rect body = Find(title.Root(), "Options.Viewport").BoundsInCanvas();
        const float overX = body.x + body.width * .5F + 640.0F, overY = 360.0F - (body.y + body.height * .5F);
        for (int turn = 0; turn < 60 && track.BoundsInCanvas().y < body.y; ++turn)
            static_cast<void>(title.Frame(empty, [&](InputState &input, TestPointer &pointer) {
                Access::Pointer(input, pointer, overX, overY);
                Access::Wheel(input, pointer, -1.0F);
            }));
        for (int frame = 0; frame < 30; ++frame)
            static_cast<void>(title.Frame(empty, [](InputState &, TestPointer &) {}));
        const Rect row = track.BoundsInCanvas();
        Check(row.y >= body.y && row.y + row.height <= body.y + body.height,
              "The wheel scrolls the title's drawer to the music volume.");
        const auto frame = [&](const float ratio, const std::optional<bool> button) {
            const Point at = options_test::SliderPoint(track, ratio);
            static_cast<void>(title.Frame(empty, [&](InputState &input, TestPointer &pointer) {
                Access::Pointer(input, pointer, at.x + 640.0F, 360.0F - at.y);
                if (button)
                    Access::Button(input, pointer, *button);
            }));
        };
        Check(title.Options().Values().volumes.music == 100, "The music volume starts at 100%.");
        frame(.25F, std::nullopt);
        frame(.25F, true);
        Check(ui_kit::SliderOf(track).IsDragging(), "The press on the title's music track starts a drag.");
        frame(.5F, false);
        // Half of the track's own maximum, within a value: a point on the track lands within one Canvas unit.
        const int music = title.Options().Values().volumes.music;
        const float half = ui_kit::SliderOf(track).Range().maximum * .5F;
        const bool shown = music == static_cast<int>(std::lround(ui_kit::SliderOf(track).Value()));
        Check(shown && std::abs(static_cast<float>(music) - half) <= 2.5F,
              "A drag released in the Update of its last move saves where it was let go on the title.");
        // Short stress: a long drag, timed and printed. A volume changes nothing the title shows.
        frame(.5F, true);
        constexpr int Moves = 100;
        const auto begin = std::chrono::steady_clock::now();
        for (int move = 0; move < Moves; ++move)
            frame(move % 2 == 0 ? .3F : .7F, std::nullopt);
        const std::chrono::duration<double, std::milli> dragged = std::chrono::steady_clock::now() - begin;
        frame(.5F, false);
        std::cout << "perf: title volume drag: " << dragged.count() / Moves << " ms per frame\n";
        Check(ui_kit::SliderOf(track).Value() > 0.0F, "The long drag ends with a saved volume.");
        std::error_code removed;
        fs::remove_all(folder, removed);
    }
    // The resting menu items are centred on the screen at 16:9 and at 21:9; only the chosen one slides 12 to the right.
    void MenuIsCenteredOnTheScreen()
    {
        const auto owner = std::make_unique<TitleHarness>(); // On the heap: tests keep their stack small.
        auto &title = *owner;
        const TitlePlayerDisplay empty;
        const auto centreOf = [&title](const char *name)
        {
            const Rect bounds = Find(title.Root(), name).BoundsInCanvas();
            return bounds.x + bounds.width * .5F;
        };
        for (const auto [width, height] : {std::pair{1280U, 720U}, std::pair{2560U, 1080U}, std::pair{2560U, 1440U}})
        {
            title.Resize(width, height);
            static_cast<void>(title.Frame(empty, [](InputState &, TestPointer &) {}));
            for (const char *resting : {"YOUMU.Editor", "YOUMU.Option", "YOUMU.Exit"})
                Check(std::abs(centreOf(resting)) < .01F, "A resting menu item is centred on the screen.");
            Check(std::abs(centreOf("YOUMU.GameStart") - 12.0F) < .01F, "The chosen menu item sits 12 right of the centre.");
        }
        static_cast<void>(title.Key(empty, VK_DOWN));
        Check(std::abs(centreOf("YOUMU.GameStart")) < .01F && std::abs(centreOf("YOUMU.Editor") - 12.0F) < .01F,
              "Choosing another item moves the 12 shift with it and leaves the first item centred.");
    }
    // The title keeps moving behind an open list: the drawer finishes its slide with the list open.
    void ScreenMovesBehindOpenList()
    {
        const auto owner = std::make_unique<TitleHarness>(); // On the heap: tests keep their stack small.
        auto &title = *owner;
        const TitlePlayerDisplay empty;
        static_cast<void>(title.Frame(empty, [](InputState &input, TestPointer &) {
            Access::Key(input, VK_LCONTROL, true);
            Access::Key(input, 'O', true);
        }));
        auto &panel = Find(title.Root(), "Options.Panel");
        auto &dropdown = ui_kit::DropdownOf(Find(title.Root(), "Options.Language.Combo"));
        const float sliding = panel.Bounds().x;
        Check(sliding < 0.0F, "The drawer is still sliding in.");
        Check(dropdown.Open(title.Visuals().FindCanvas(1)->Overlays()), "A list opens while the drawer slides.");
        for (int frame = 0; frame < 20; ++frame)
            static_cast<void>(title.Frame(empty, [](InputState &input, TestPointer &) {
                Access::Key(input, VK_LCONTROL, false);
                Access::Key(input, 'O', false);
            }));
        Check(dropdown.IsOpen() && panel.Bounds().x == 0.0F, "The drawer finishes its slide behind the open list.");
    }
} // namespace

int wmain()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        EmptyLibraryDisablesThePlayer();
        SongPlayerKeysAndButtons();
        OptionsListKeys();
        OptionsHoldTheTitle();
        MenuIsCenteredOnTheScreen();
        ScreenMovesBehindOpenList();
        OptionsSliderSavesOnTheTitle();
        std::cout << "Title player keys, buttons, seek drag, empty state and Space/Enter split, options list keys and "
                     "options slider saves passed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
