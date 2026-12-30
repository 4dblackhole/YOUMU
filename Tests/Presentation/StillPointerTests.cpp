// What is under a pointer that does not move while a panel of song select is open: after anything that moves, adds,
// removes, shows, hides, enables or disables a control, the control highlighted is the one a hit test made anew finds.
// The panels report such changes themselves (their Revision), so every Update of these tests also checks that a change
// of any node made the screen look again: a panel that forgets to report one fails here.
// The record filter paints its rows only when what they show changed. After each change it must look as it does once
// every row is painted again.
// A hint of the screen stands where one looked for anew stands, whatever moves its line, and costs no hit test.
#include "MusicSelectTestInput.h"
#include "NodePlaces.h"
#include "CanvasQueries.h"
#include "DrawPacketQueries.h"
#include "Difficulty/SongDifficulties.h"
#include "GameScene/MusicSelectScene/Submodules/EditorOsuImport.h"
#include "GameScene/MusicSelectScene/Submodules/MusicSelectView.h"
#include "Catalog/ChartHash.h"
#include "Parsing/ChartParser.h"
#include "Presentation/UiKit.h"
#include "ScopedTestFolder.h"
#include "TestAssets.h"
#include "../SongSelectionEdits.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

using namespace PhantomCore;

namespace
{
    void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error("Still pointer: " + message);
    }

    // Gives every image a size and draws nothing.
    class Renderer final : public Visual2DRenderSystem
    {
      public:
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &, ImageFit) override
        {
            return ImageHandle{++id_};
        }
        std::optional<Size> GetImageSize(ImageHandle) const noexcept override { return Size{96, 96}; }
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point, std::uint32_t) override {}
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &, Size, const Float4x4 &) override {}
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t, std::uint32_t) override
        {
            return {};
        }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override {}

      private:
        std::uint64_t id_{};
    };

    // Counts the hit tests of its canvas; it takes no pointer.
    class HitTestCount final : public Visual2DComponent
    {
      public:
        [[nodiscard]] bool HitTest(Point) const override
        {
            ++count_;
            return false;
        }
        [[nodiscard]] int Count() const noexcept { return count_; }

      private:
        mutable int count_{};
    };

    constexpr double FrameSeconds = 1.0 / 60;
    constexpr std::size_t FolderCount = 12, ImportCount = 20;

    // Song select as the game runs it, with one pointer that stays until the test moves it.
    class Screen final
    {
      public:
        explicit Screen(const SongSelectPurpose purpose, const std::size_t songs = 1)
        {
            visuals_.Initialize(renderer_, {1280, 720});
            for (std::size_t song = 0; song < songs; ++song)
                AddSong(song, songs);
            SongFavoritesValues values;
            for (std::size_t i = 0; i < FolderCount; ++i)
                static_cast<void>(values.Create(std::format(L"Folder {}", i + 1)));
            Check(!state_.SaveFavorites(std::move(values)), "the collections are kept in memory.");
            difficulties_.Enter({});
            view_ = std::make_unique<MusicSelectView>(visuals_, state_, CreateSongSelectRole(purpose)->Features(), texts_,
                                                      options_, skin_, *theme_, folder_.Path() / "records.sqlite3");
            view_->Initialize({meshes_, textRendering_, renderer_, audio_, window_});
            // Above everything else, so each hit test asks it first.
            auto &top = Canvas().Root().CreateChild("HitTests");
            top.SetZIndex(std::numeric_limits<std::int32_t>::max());
            hitTests_ = &top.AddComponent<HitTestCount>();
            Frame();
        }
        ~Screen()
        {
            difficulties_.Leave();
            view_->Shutdown();
        }
        Screen(const Screen &) = delete;
        Screen &operator=(const Screen &) = delete;

        [[nodiscard]] MusicSelectView &View() noexcept { return *view_; }
        [[nodiscard]] TextCatalog &Texts() noexcept { return texts_; }
        [[nodiscard]] SongDifficulties &Difficulties() noexcept { return difficulties_; }
        [[nodiscard]] Visual2DCanvas &Canvas() { return *visuals_.FindCanvas(1); }
        [[nodiscard]] const Visual2DNode &Node(const std::string_view name)
        {
            const auto *const node = FindNamedNode(Canvas().Root(), name);
            Check(node != nullptr, "no node named " + std::string(name) + ".");
            return *node;
        }
        [[nodiscard]] bool Shows(const std::string_view name)
        {
            const Visual2DNode *node = &Node(name);
            for (; node != nullptr; node = node->Parent())
                if (!node->IsVisible())
                    return false;
            return true;
        }

        // One Update of the screen, then of its nodes, in the game's order.
        void Frame()
        {
            Update();
            visuals_.Update(FrameSeconds);
        }
        void PointAt(const Visual2DNode &node)
        {
            const auto bounds = node.BoundsInCanvas();
            pixel_ = Canvas().MapToScreen({bounds.x + bounds.width / 2, bounds.y + bounds.height / 2});
            Frame();
            Frame();
        }
        void PointAt(const std::string_view name) { PointAt(Node(name)); }
        // A press and release where the pointer is.
        void Click()
        {
            for (const bool down : {true, false})
            {
                InputStateTestAccess::Button(input_, down);
                Frame();
            }
        }
        void Click(const std::string_view name)
        {
            PointAt(name);
            Click();
        }
        void Hold(const bool down)
        {
            InputStateTestAccess::Button(input_, down);
            Frame();
        }
        void Press(const std::uint16_t key)
        {
            for (const bool down : {true, false})
            {
                InputStateTestAccess::Key(input_, key, down);
                Frame();
            }
        }
        void Wheel(const float turn)
        {
            InputStateTestAccess::AddWheel(input_, turn);
            Frame();
        }
        // Replaces what the focused field holds.
        void Type(const std::u32string_view text)
        {
            const auto edit = [this](const std::uint16_t key, const bool control) {
                InputStateTestAccess::Text(input_, TextInputEvent{TextInputEvent::EditKey{key, control, false, false}});
            };
            edit('A', true);
            edit(VK_DELETE, false);
            for (const char32_t code : text)
                InputStateTestAccess::Text(input_, TextInputEvent{TextInputEvent::Character{code}});
            Frame();
        }
        void TypeKey(const std::uint16_t key)
        {
            InputStateTestAccess::Text(input_, TextInputEvent{TextInputEvent::EditKey{key, false, false, false}});
            Frame();
        }
        void Resize(const std::uint32_t width, const std::uint32_t height)
        {
            Check(window_.SetClientSize({width, height}), "the window takes its size.");
            visuals_.OnResize(width, height);
            view_->OnResize(width, height);
            Frame();
        }

        // Runs change with the pointer still. In the Update after it the highlighted control is the one under the
        // pointer, and it stays so in the next, which also finds what the panel changed in the first and did not report.
        std::optional<NodeId> Still(const std::string &what, const std::function<void()> &change)
        {
            change();
            Update();
            const auto shown = Hovered(Canvas().Root());
            visuals_.Update(FrameSeconds);
            Update();
            Check(Hovered(Canvas().Root()) == shown, what + ": the highlight comes an Update late.");
            const auto expected = UnderPointer();
            Check(shown == expected, what + ": " + NameOf(shown) + " is highlighted, " + NameOf(expected) + " is there.");
            visuals_.Update(FrameSeconds);
            // UnderPointer took the highlight away: the next change starts from a pointer the screen has followed.
            const Point still = std::exchange(pixel_, Point{0, 0});
            Frame();
            pixel_ = still;
            Frame();
            return shown;
        }
        // The same for a change that puts another control there.
        void Moves(const std::string &what, const std::function<void()> &change)
        {
            const auto before = Hovered(Canvas().Root());
            Check(Still(what, change) != before, what + ": " + NameOf(before) + " stays under the pointer.");
        }
        // Under an open panel nothing is looked for while nothing changes, and a press held there is told of the pointer in
        // every Update: a text field selects on while it is held past the field's end.
        void Quiet(const std::string &panel)
        {
            pixel_ = {2, 2};
            Frame();
            Frame();
            constexpr int frames = 20;
            const auto during = [&] {
                const int before = hitTests_->Count();
                for (int i = 0; i < frames; ++i)
                    Frame();
                return hitTests_->Count() - before;
            };
            Check(during() == 0, panel + " looks for a still pointer only when something changed.");
            Hold(true);
            Check(during() == frames, panel + " tells a held press of the pointer in every Update.");
            Hold(false);
        }

        // The hint that shows: its text and plate; empty without one.
        struct Hint
        {
            std::wstring text;
            std::array<float, 4> plate{};
            [[nodiscard]] bool operator==(const Hint &) const = default;
        };
        [[nodiscard]] Hint ShownHint()
        {
            const auto *const tooltip = FindNamedNode(Canvas().Root(), "Tooltip");
            if (tooltip == nullptr || !tooltip->IsVisible())
                return {};
            const auto bounds = tooltip->BoundsInCanvas();
            const auto *const label = FindNamedNode(*tooltip, "Tooltip.Label");
            if (label == nullptr)
                throw std::runtime_error("Still pointer: a hint of a title has its names.");
            return {std::wstring(label->GetComponent<TextVisualComponent>()->Text()),
                    {bounds.x, bounds.y, bounds.width, bounds.height}};
        }
        // Lets the pointer rest where it is.
        void Rest(const double seconds)
        {
            const auto frames = static_cast<int>(std::ceil(seconds / FrameSeconds));
            for (int i = 0; i < frames; ++i)
                Frame();
        }
        // Runs change under a pointer at rest, which then stays: a move would make the screen look for a hint by itself.
        // The hint that shows after a while is the one a pointer moved by a pixel finds there once it rested too, and
        // the one right after the change, if any, is that one already.
        Hint HintAfter(const std::string &what, const std::function<void()> &change)
        {
            constexpr double rest = 0.7;
            change();
            Frame();
            const Hint first = ShownHint();
            Rest(rest);
            const Hint shown = ShownHint();
            pixel_.x += 1;
            Rest(rest);
            const Hint expected = ShownHint();
            pixel_.x -= 1;
            Frame();
            Check(shown == expected, what + ": the hint is not the one of what lies under the pointer.");
            Check(first.text.empty() || first == expected, what + ": the hint before the change stays for a while.");
            return shown;
        }
        // The hit tests of a time at rest.
        [[nodiscard]] int HitTestsDuring(const double seconds)
        {
            const int before = hitTests_->Count();
            Rest(seconds);
            return hitTests_->Count() - before;
        }
        void PointAtPixel(const Point pixel)
        {
            pixel_ = pixel;
            Frame();
        }
        [[nodiscard]] Point Pixel() const noexcept { return pixel_; }
        void LeaveWindow(const double seconds)
        {
            InputStateTestAccess::Leave(input_);
            outside_ = true;
            Rest(seconds);
            outside_ = false;
            Frame();
        }

        // Runs change. What the panel then draws is what it draws once everything in it is laid out and painted again.
        void PaintsAll(const std::string &what, const std::function<void()> &change)
        {
            change();
            Frame();
            Frame();
            const auto shown = Drawn();
            Check(!shown.empty(), "the panel draws.");
            const auto size = window_.ClientSize();
            view_->OnResize(size.width, size.height);
            Frame();
            Frame();
            Check(Drawn() == shown, what + ": the panel looks another way when it is painted again.");
        }

      private:
        // One thing the overlays draw, as numbers and its text.
        struct Mark
        {
            std::vector<float> numbers;
            std::wstring text;
            [[nodiscard]] bool operator==(const Mark &) const = default;
        };
        static void Collect(const Visual2DNode &node, std::vector<Mark> &marks)
        {
            if (!node.IsVisible())
                return;
            const auto bounds = node.BoundsInCanvas();
            std::vector<DrawPacket> packets;
            if (const auto *const sprite = node.GetComponent<SpriteVisualComponent>())
                sprite->AppendDrawPackets(packets);
            if (const auto *const text = node.GetComponent<TextVisualComponent>())
                text->AppendDrawPackets(packets);
            for (const auto &packet : packets)
            {
                const auto &colour = packet.color;
                Mark mark{{bounds.x, bounds.y, bounds.width, bounds.height, colour.red, colour.green, colour.blue,
                           colour.alpha, node.IsEnabled() ? 1.0F : 0.0F},
                          {}};
                if (const auto *const content = PacketText(packet))
                {
                    mark.text = content->value;
                    mark.numbers.insert(mark.numbers.end(), {content->fontSize, static_cast<float>(content->fontWeight)});
                }
                marks.push_back(std::move(mark));
            }
            for (const auto &child : node.Children())
                Collect(*child, marks);
        }
        [[nodiscard]] std::vector<Mark> Drawn()
        {
            std::vector<Mark> marks;
            Collect(Node("RecordFilter.Overlay"), marks);
            return marks;
        }
        // Of several songs each has two names, which its title hints.
        void AddSong(const std::size_t index, const std::size_t count)
        {
            std::string text = "Version: 1\nPattern Name: Test\nBase BPM: 170\n[Difficulty]\nMode: Taiko\nJudgeLevel: 50.00\n[Pattern]\n";
            constexpr std::size_t notes = 48;
            for (std::size_t note = 0; note < notes; ++note)
                text += std::format("{}/16,{},0\n{}", note % 16, note / 3 % 2 + 1, note % 16 == 15 ? "--\n" : "");
            const auto file = folder_.Path() / "chart.ymp";
            std::ofstream(file, std::ios::binary) << text;
            SongCatalogPattern pattern;
            pattern.patternPath = file;
            pattern.pattern = ChartParser{}.ParsePattern(text).document;
            pattern.noteCount = notes;
            pattern.chartHash = TryChartFileHash(file).value();
            SongCatalogEntry song;
            song.metadataPath = std::format("song{}.ymm", index);
            song.music.names = {"Song"};
            if (count > 1)
                song.music.names = {std::format("Song {:02}", index), std::format("Alias {:02}", index)};
            song.patterns.push_back(std::move(pattern));
            EditCatalog(state_, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        }
        void Update()
        {
            static_cast<void>(difficulties_.Update({}, FrameSeconds, true));
            view_->FollowDifficulty(difficulties_.Details());
            if (!outside_)
                InputStateTestAccess::Pixel(input_, pixel_);
            const bool changed = places_.TakeChanged(Canvas().Root(), *Node("SongBrowser").Parent());
            const int before = hitTests_->Count();
            static_cast<void>(view_->Update(input_, FrameSeconds));
            const bool looked = hitTests_->Count() > before;
            // A hint, which takes no pointer, shows only while no panel is open.
            const bool panelOpen = Canvas().Overlays().OpenCount() != 0 && ShownHint().text.empty();
            Check(looked || !changed || !panelOpen,
                  "a node of an open panel changed and the panel did not report it: " + places_.ChangedNode() + ".");
            InputStateTestAccess::Begin(input_);
        }
        [[nodiscard]] static std::optional<NodeId> Hovered(const Visual2DNode &node)
        {
            if (node.IsHovered())
                return node.Id();
            for (const auto &child : node.Children())
                if (const auto found = Hovered(*child))
                    return found;
            return std::nullopt;
        }
        // Takes the highlight away from the node it finds.
        [[nodiscard]] std::optional<NodeId> UnderPointer()
        {
            PointerInput pointer{};
            pointer.position = MapScreenPointer(pixel_, {static_cast<float>(window_.ClientSize().width), static_cast<float>(window_.ClientSize().height)}, Canvas()).value();
            Visual2DInputRouter router;
            router.Process(Canvas(), pointer);
            const auto found = router.HoveredNode();
            router.Reset(Canvas());
            static_cast<void>(Canvas().TakeActions());
            return found;
        }
        [[nodiscard]] std::string NameOf(const std::optional<NodeId> id)
        {
            const auto *const node = id ? Canvas().FindNode(*id) : nullptr;
            return node != nullptr ? node->Name() : "nothing";
        }

        const ScopedTestFolder folder_{std::filesystem::absolute("build/still-pointer-tests"), L"view"};
        const BuiltInAssets assets_ = InstallTestAssets();
        Renderer renderer_;
        ScreenVisual2DManager visuals_;
        MeshRenderSystem meshes_;
        TextRenderSystem textRendering_;
        AudioSystem audio_;
        FixedWindowSize window_{{1280, 720}};
        TextCatalog texts_{"Client/Texts/Languages"};
        OptionSettings options_{"build/still-pointer-unused.ini", assets_};
        SkinSetSelection skin_{assets_};
        const UiFonts fonts_{assets_};
        const std::unique_ptr<const UiTheme> theme_ = std::make_unique<const UiTheme>(fonts_);
        SongSelectionState state_;
        ChartDifficulties source_{std::nullopt, DifficultyRules{}};
        SongDifficulties difficulties_{source_, state_};
        std::unique_ptr<MusicSelectView> view_;
        HitTestCount *hitTests_{}; // A component of a node of the view's Canvas, which the view keeps.
        NodePlaces places_; // Of the panels, as the last Update found them.
        InputState input_;
        Point pixel_{640, 360}; // In window pixels.
        bool outside_{}; // The pointer is outside the window.
    };

    // Each change of a node a hit test reads, and none without one.
    void TestNodePlaces()
    {
        Visual2DCanvas canvas;
        auto &board = canvas.CreateNode(Anchor::Center, "Board");
        auto &under = board.CreateChild("Under");
        auto &panel = canvas.CreateNode(Anchor::Center, "Panel");
        auto *button = &panel.CreateChild("Button");
        button->SetBounds({10, 10, 80, 20});
        NodePlaces places;
        const auto changed = [&] { return places.TakeChanged(canvas.Root(), board); };
        const auto notices = [&](const char *const what, const auto &change) {
            change();
            Check(changed(), std::string(what) + " is a change.");
            Check(!changed(), std::string(what) + " is reported once.");
        };
        notices("The first look", [] {});
        notices("A move", [&] { button->SetPosition({11, 10}); });
        notices("A new size", [&] { button->SetSize({81, 20}); });
        notices("A new scale", [&] { panel.Transform().SetScale(0.5F, 0.5F, 1); });
        notices("A turn", [&] { panel.Transform().SetRotationRollPitchYaw(0, 0, 0.1F); });
        notices("A clip", [&] { panel.SetClipRect({0, 0, 50, 50}); });
        notices("No clip", [&] { panel.ClearClipRect(); });
        notices("Another order", [&] { button->SetZIndex(3); });
        notices("A disabled node", [&] { button->SetEnabled(false); });
        notices("An enabled node", [&] { button->SetEnabled(true); });
        notices("A hidden node", [&] { panel.SetVisible(false); });
        button->SetPosition({12, 10});
        panel.SetPosition({3, 3});
        Check(!changed(), "A hidden node and what it holds take no pointer.");
        notices("A shown node", [&] { panel.SetVisible(true); });
        notices("A node made again in the same place", [&] {
            const auto bounds = button->Bounds();
            Check(panel.RemoveChild(button->Id()), "the button goes.");
            button = &panel.CreateChild("Button");
            button->SetBounds(bounds);
        });
        notices("A removed node", [&] { Check(panel.RemoveChild(button->Id()), "the button goes."); });
        under.SetPosition({5, 5});
        board.SetVisible(false);
        Check(!changed(), "The part left out does not matter.");
        panel.SetPosition(panel.Position());
        Check(!changed(), "A node set to where it is did not move.");
    }

    // A language, a window size and back: what every panel must follow.
    void FollowsScreen(Screen &screen, const std::string &panel)
    {
        for (const auto language : {Language::English, Language::Japanese, Language::Korean})
            static_cast<void>(screen.Still(panel + " in another language", [&] { screen.Texts().SetLanguage(language); }));
        for (const auto &[width, height] : {std::pair{1024U, 768U}, {1920U, 1080U}, {2560U, 1080U}, {1280U, 720U}})
            static_cast<void>(screen.Still(panel + " in another window size", [&] { screen.Resize(width, height); }));
    }
    // Opens and closes a panel as fast as the screen takes it.
    void Reopens(Screen &screen, const std::string &panel, const std::function<void()> &open)
    {
        constexpr int times = 100;
        for (int i = 0; i < times; ++i)
        {
            screen.Moves(panel + " opened", open);
            Check(screen.Shows(panel + ".Overlay"), panel + " opens.");
            screen.Moves(panel + " closed", [&] { screen.Press(VK_ESCAPE); });
            Check(!screen.Shows(panel + ".Overlay"), panel + " closes.");
        }
    }

    void TestPlayOptions()
    {
        Screen screen(SongSelectPurpose::Gameplay);
        screen.PointAt("PlayOptions");
        const auto open = [&] { screen.Press(VK_F1); };
        Reopens(screen, "PlayOptions", open);
        open();
        screen.Quiet("PlayOptions");
        screen.PointAt("PlayOptions.HpGauge");
        FollowsScreen(screen, "PlayOptions");
        screen.Moves("The gauge's list opened", [&] { screen.Click(); });
        screen.Moves("Its choice", [&] { screen.TypeKey(VK_RETURN); });
        for (int i = 0; i < 50; ++i)
        {
            screen.Moves("The list opened again", [&] { screen.Click(); });
            screen.Moves("The list closed again", [&] { screen.TypeKey(VK_ESCAPE); });
        }
        Check(screen.Shows("PlayOptions.Overlay"), "Escape closes the list alone.");
        screen.PointAt("PlayOptions.Tab.Mode");
        static_cast<void>(screen.Still("The mode's options", [&] { screen.Click(); }));
        screen.Click("PlayOptions.random");
        screen.PointAt("PlayOptions.seed.Field");
        screen.Moves("The seed turned off by F2", [&] { screen.Press(VK_F2); });
        screen.PointAt("PlayOptions.Tab.General");
        static_cast<void>(screen.Still("The common options", [&] { screen.Click(); }));
        screen.PointAt("PlayOptions.ExportAuto");
        screen.Moves("The export's progress in its button's place", [&] { screen.View().ShowExport(0.25); });
        static_cast<void>(screen.Still("More of it", [&] { screen.View().ShowExport(0.5); }));
        screen.Moves("The button again", [&] { screen.View().ShowExport(std::nullopt); });
        screen.Press(VK_ESCAPE);
    }

    void TestRecordFilter()
    {
        Screen screen(SongSelectPurpose::Gameplay);
        const auto open = [&] { screen.Click(); };
        screen.PointAt("RecordQuery");
        Reopens(screen, "RecordFilter", open);
        open();
        screen.Quiet("RecordFilter");
        screen.PointAt("RecordFilter.Choice.0.Tabs");
        FollowsScreen(screen, "RecordFilter");
        screen.Click("RecordFilter.Field.0");
        screen.Type(U"-");
        // The error's line makes the panel taller: its buttons move down.
        screen.PointAt("RecordFilter.Apply");
        screen.Moves("An error's line", [&] { screen.TypeKey(VK_RETURN); });
        Check(screen.Shows("RecordFilter.Overlay"), "A wrong value keeps the panel open.");
        screen.PointAt("RecordFilter.Reset");
        screen.Moves("The error gone", [&] { screen.Click(); });
        screen.PointAt("RecordFilter.CurrentOptions");
        for (int i = 0; i < 50; ++i)
            static_cast<void>(screen.Still("The rows turned off and on", [&] { screen.Click(); }));
        screen.Press(VK_ESCAPE);
    }

    // Every state its rows can show, one after another without closing the panel.
    void TestRecordFilterLooks()
    {
        Screen screen(SongSelectPurpose::Gameplay);
        const auto pointAt = [&](const char *const name) {
            screen.PaintsAll(std::string("The pointer over ") + name, [&] { screen.PointAt(name); });
        };
        const auto press = [&](const char *const name) {
            pointAt(name);
            screen.PaintsAll(std::string(name) + " held", [&] { screen.Hold(true); });
            screen.PaintsAll(std::string(name) + " let go", [&] { screen.Hold(false); });
        };
        const auto tab = [&](const char *const group, const std::size_t index) {
            screen.PointAt(*ui_kit::TabsOf(*screen.Canvas().FindNode(screen.Node(group).Id())).TabNode(index));
            screen.PaintsAll(std::string(group) + " held", [&] { screen.Hold(true); });
            screen.PaintsAll(std::string(group) + " chosen", [&] { screen.Hold(false); });
        };
        screen.PaintsAll("The panel opened", [&] { screen.Click("RecordQuery"); });
        press("RecordFilter.Switch.0"); // Without a value it takes no press.
        for (const auto *const field : {"RecordFilter.Field.0", "RecordFilter.Field.1", "RecordFilter.Field.8"})
        {
            press(field);
            screen.PaintsAll("A number typed", [&] { screen.Type(U"12"); });
        }
        press("RecordFilter.Switch.0");
        press("RecordFilter.Switch.0");
        screen.PaintsAll("A value cleared", [&] {
            screen.Click("RecordFilter.Field.8");
            screen.Type(U"");
        });
        for (const std::size_t index : {1U, 2U, 0U, 1U})
            tab("RecordFilter.Choice.1.Tabs", index);
        tab("RecordFilter.MaxStrokes.Tabs", 2);
        const auto everyRow = [&](const std::string &when) {
            for (const auto language : {Language::English, Language::Japanese, Language::Korean})
                screen.PaintsAll(when + ", in another language", [&] { screen.Texts().SetLanguage(language); });
            for (const auto &[width, height] : {std::pair{1024U, 768U}, {2560U, 1080U}, {1280U, 720U}})
                screen.PaintsAll(when + ", in another window size", [&] { screen.Resize(width, height); });
        };
        everyRow("The rows usable");
        // A field that is being typed in when the rows turn off, and on again.
        screen.Click("RecordFilter.Field.1");
        press("RecordFilter.CurrentOptions");
        press("RecordFilter.Field.1");
        press("RecordFilter.Switch.0");
        tab("RecordFilter.Choice.1.Tabs", 0);
        everyRow("The rows off");
        press("RecordFilter.CurrentOptions");
        screen.PaintsAll("A wrong value", [&] {
            screen.Click("RecordFilter.Field.0");
            screen.Type(U"-");
            screen.TypeKey(VK_RETURN);
        });
        everyRow("An error shown");
        press("RecordFilter.Reset");
        press("RecordFilter.Field.0");
        press("RecordFilter.Title"); // Elsewhere: the field gives the keyboard up.
    }

    // While nothing changes no row is painted: a colour the test gives one stays, until a change paints it.
    void TestRecordFilterRests()
    {
        Screen screen(SongSelectPurpose::Gameplay);
        screen.Click("RecordQuery");
        screen.PointAt("RecordFilter.CurrentOptions");
        auto &sprite = *screen.Canvas().FindNode(screen.Node("RecordFilter.Field.0").Id())->GetComponent<SpriteVisualComponent>();
        constexpr Color odd{1, 0, 1, 1};
        sprite.SetStyle({odd, odd, odd, odd});
        for (int i = 0; i < 20; ++i)
            screen.Frame();
        Check(sprite.Style().normal.green == odd.green, "a resting record filter paints its rows.");
        screen.Click();
        Check(sprite.Style().normal.green != odd.green, "a change does not paint the record filter's rows.");
    }

    void TestCollections()
    {
        Screen screen(SongSelectPurpose::Gameplay);
        const auto open = [&] { screen.Click(); };
        screen.PointAt("Favorites.Manage");
        Reopens(screen, "Favorites", open);
        open();
        screen.Quiet("Favorites");
        screen.PointAt("Favorites.Folder.3");
        FollowsScreen(screen, "Favorites");
        for (int i = 0; i < 50; ++i)
        {
            screen.Moves("The list down a row", [&] { screen.Wheel(-1); });
            screen.Moves("The list up a row", [&] { screen.Wheel(1); });
        }
        for (int i = 0; i < 40; ++i)
            static_cast<void>(screen.Still("The list to its end and back", [&] { screen.Wheel(i < 20 ? -1.0F : 1.0F); }));
        screen.PointAt("Favorites.Next");
        while (screen.Node("Favorites.Next").IsEnabled())
            static_cast<void>(screen.Still("The button to the list's end", [&] { screen.Click(); }));
        screen.PointAt("Favorites.Delete");
        for (std::size_t left = FolderCount; left > 1; --left)
            static_cast<void>(screen.Still("A collection deleted", [&] { screen.Click(); }));
        screen.Moves("The last collection deleted", [&] { screen.Click(); });
        // Where the first row will be, under the name dialog: what the dialog's Enter adds is there at once.
        const auto rowOf = [&] { return &screen.Node("Favorites.Folders"); };
        for (int i = 0; i < 3; ++i)
        {
            screen.Click("Favorites.Create");
            Check(screen.Shows("Favorites.Name.Overlay"), "Create asks for a name.");
            screen.Type(std::u32string(U"New ") + static_cast<char32_t>(U'0' + i));
            screen.PointAt(*rowOf());
            screen.Moves("A collection added", [&] { screen.TypeKey(VK_RETURN); });
            Check(!screen.Shows("Favorites.Name.Overlay"), "Enter takes the name.");
        }
        screen.Press(VK_ESCAPE);
    }

    [[nodiscard]] std::vector<OsuImportDifficulty> Difficulties(const std::size_t count)
    {
        std::vector<OsuImportDifficulty> rows;
        for (std::size_t i = 0; i < count; ++i)
            rows.push_back({std::format("{}.osu", i), OsuImportDifficulty::Chart{std::format("Oni {}", i), "Author"},
                            OsuImportDifficulty::Ready{}});
        return rows;
    }
    void TestOsuImport()
    {
        Screen screen(SongSelectPurpose::Editor);
        auto &view = screen.View();
        const auto open = [&] { view.OpenOsuImportPanel(L"Folder", Difficulties(ImportCount)); };
        screen.PointAt("SongAddition.ImportOsu");
        Reopens(screen, "OsuImport", [&] {
            open();
            screen.Frame();
            screen.Frame();
        });
        open();
        screen.Frame();
        screen.Quiet("OsuImport");
        screen.PointAt("OsuImport.Difficulty.2");
        FollowsScreen(screen, "OsuImport");
        for (int i = 0; i < 50; ++i)
        {
            screen.Moves("The list down a row", [&] { screen.Wheel(-1); });
            screen.Moves("The list up a row", [&] { screen.Wheel(1); });
        }
        screen.Moves("A row checked, which makes the rows again", [&] { screen.Click(); });
        screen.PointAt("OsuImport.Next");
        while (screen.Node("OsuImport.Next").IsEnabled())
            static_cast<void>(screen.Still("The button to the list's end", [&] { screen.Click(); }));
        screen.PointAt("OsuImport.Previous");
        while (screen.Node("OsuImport.Previous").IsEnabled())
            static_cast<void>(screen.Still("The button to the list's start", [&] { screen.Click(); }));

        screen.PointAt("OsuImport.Difficulty.2");
        const auto progress = [&](const std::size_t done) {
            view.ShowOsuProgress(L"Folder", {done, ImportCount, std::format(L"{}.osu", done)});
        };
        screen.Moves("The progress in the list's place", [&] { progress(0); });
        for (std::size_t done = 1; done <= ImportCount; ++done)
            static_cast<void>(screen.Still("Another file done", [&] { progress(done); }));
        screen.Moves("The list after it", open);
        screen.Moves("A list of one", [&] { view.OpenOsuImportPanel(L"Folder", Difficulties(1)); });
        static_cast<void>(screen.Still("The progress again", [&] { progress(3); }));
        // What it covered is under the pointer again.
        screen.PointAt("SongAddition.ImportOsu");
        screen.Moves("The progress gone by itself", [&] { view.HideOsuProgress(); });
        Check(!screen.Shows("OsuImport.Overlay"), "The import is over.");
    }

    // The names of a card's title, a line that takes no pointer itself.
    void TestTitleHint()
    {
        constexpr std::size_t songs = 40;
        Screen screen(SongSelectPurpose::Gameplay, songs);
        // The focused song's: only its card marks the song that plays.
        const auto title = [&]() -> const Visual2DNode & { return *FindNamedNode(screen.Node("Song.0"), "Title"); };
        const auto away = [&] { screen.PointAtPixel({2, 2}); };
        const auto shows = [&] { return !screen.ShownHint().text.empty(); };
        screen.PointAt(title());
        Check(!shows(), "The hint waits.");
        Check(screen.HitTestsDuring(0.4) == 0 && !shows(), "Waiting for the hint costs no hit test.");
        screen.Rest(0.1);
        Check(shows(), "The title hints its names after half a second.");
        Check(screen.HitTestsDuring(1.0) == 0 && shows(), "A shown hint costs no hit test and stays.");

        // Out of the window and back.
        screen.LeaveWindow(1.0);
        Check(!shows(), "Outside the window no hint shows.");
        screen.Rest(0.3);
        Check(!shows(), "Back in the window the hint waits again.");
        screen.Rest(0.2);
        Check(shows(), "And then it shows.");

        // What moves the line under the pointer, or puts another there.
        for (const bool playing : {true, false, true, false})
            static_cast<void>(screen.HintAfter("The song that plays", [&] { screen.View().SetNowPlaying(playing); }));
        // At the title's left end the mark of the playing song takes the line's place, and gives it back.
        const Point middle = screen.Pixel();
        const auto line = title().BoundsInCanvas();
        screen.PointAtPixel(screen.Canvas().MapToScreen({line.x + 8, line.y + line.height / 2}));
        for (int i = 0; i < 3; ++i)
        {
            Check(screen.HintAfter("The mark in the title's place", [&] { screen.View().SetNowPlaying(true); }).text.empty(),
                  "Over the mark no title is hinted.");
            Check(!screen.HintAfter("The title back", [&] { screen.View().SetNowPlaying(false); }).text.empty(),
                  "The title that comes back under the pointer is hinted.");
        }
        screen.PointAtPixel(middle);
        for (const auto language : {Language::Japanese, Language::Korean, Language::English})
            static_cast<void>(screen.HintAfter("Another language", [&] { screen.Texts().SetLanguage(language); }));
        for (const auto &[width, height] : {std::pair{1024U, 768U}, {1920U, 1080U}, {2560U, 1080U}, {1280U, 720U}})
            static_cast<void>(screen.HintAfter("Another window size", [&] { screen.Resize(width, height); }));
        static_cast<void>(screen.HintAfter("The list made again", [&] { screen.View().RelistInPlace(); }));
        static_cast<void>(screen.HintAfter("New levels", [&] { screen.View().RefreshDifficulties(); }));

        // A turn of the wheel hides the hint; the card that comes under the pointer gives its own.
        std::vector<std::wstring> texts;
        screen.PointAt(*FindNamedNode(screen.Node("Song.1"), "Title"));
        for (int i = 0; i < 60; ++i)
        {
            const auto hint = screen.HintAfter("The list scrolled", [&] { screen.Wheel(i < 30 ? -1.0F : 1.0F); });
            if (!hint.text.empty())
                texts.push_back(hint.text);
        }
        std::ranges::sort(texts);
        texts.erase(std::ranges::unique(texts).begin(), texts.end());
        Check(texts.size() > 2, "Scrolling brings the hints of other songs.");

        // A press and a key hide it until the pointer leaves the line.
        away();
        screen.PointAt(title());
        screen.Rest(0.6);
        Check(shows(), "The hint shows before the key.");
        screen.Press(VK_SHIFT);
        screen.Rest(1.0);
        Check(!shows(), "A key hides the hint until the pointer leaves.");
        away();
        screen.PointAt(title());
        screen.Rest(0.6);
        Check(shows(), "Coming back shows it again.");

        // A panel and the drawer over the screen; closed again the hint waits its time under the pointer at rest.
        const Point over = screen.Pixel();
        screen.Press(VK_F1);
        screen.Rest(1.0);
        Check(!shows(), "A panel over the screen hides the hint.");
        screen.Press(VK_ESCAPE);
        static_cast<void>(screen.HintAfter("The panel closed", [] {}));
        screen.Click("OptionSelect");
        screen.PointAtPixel(over);
        screen.Rest(1.0);
        Check(!shows(), "The options drawer over the screen hides the hint.");
        screen.Press(VK_ESCAPE);
        screen.Rest(1.0);
        static_cast<void>(screen.HintAfter("The drawer closed", [] {}));
    }

    void TestDifficulty()
    {
        Screen screen(SongSelectPurpose::Gameplay);
        const auto open = [&] {
            screen.View().OpenDifficulty(screen.Difficulties());
            screen.Frame();
        };
        screen.PointAt("Difficulty.Open");
        Reopens(screen, "Difficulty", open);
        open();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{60};
        while (screen.Difficulties().Details().Graph() == nullptr)
        {
            Check(std::chrono::steady_clock::now() < deadline, "the chart's graph comes.");
            screen.Frame();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        screen.Frame();
        screen.Quiet("Difficulty");
        screen.PointAt("Difficulty.Style");
        FollowsScreen(screen, "Difficulty");
        const auto pick = [&](const char *const group, const std::size_t index) {
            screen.PointAt(*ui_kit::TabsOf(*screen.Canvas().FindNode(screen.Node(group).Id())).TabNode(index));
            static_cast<void>(screen.Still(std::string("Another choice of ") + group, [&] { screen.Click(); }));
        };
        for (int i = 0; i < 20; ++i)
            for (const auto *const group : {"Difficulty.Tool", "Difficulty.Strokes", "Difficulty.Tabs"})
                pick(group, static_cast<std::size_t>(i % 2 == 0));
        pick("Difficulty.Tabs", 1);
        screen.PointAt("Difficulty.Parameters");
        for (int i = 0; i < 50; ++i)
            static_cast<void>(screen.Still("The parameters scrolled", [&] { screen.Wheel(i < 25 ? -1.0F : 1.0F); }));
        screen.Press(VK_ESCAPE);
    }
} // namespace

void TestStillPointer()
{
    TestNodePlaces();
    TestPlayOptions();
    TestRecordFilter();
    TestRecordFilterLooks();
    TestRecordFilterRests();
    TestCollections();
    TestOsuImport();
    TestDifficulty();
    TestTitleHint();
    std::cout << "Still pointer: Play options, record filter, collections, osu! import and difficulty panels and the title hint passed.\n";
}
