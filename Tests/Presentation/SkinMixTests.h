#pragma once

// The window that chooses a skin for each place (SkinMixDialog), driven through the options drawer with the pointer, the
// wheel and the keys as a player does, with pictures that take a while to read. SkinTests runs it.

#include "App/OptionSettings.h"
#include "App/SkinPlaces.h"
#include "App/SkinSetSelection.h"
#include "App/SkinTree.h"
#include "OptionsTestPoints.h"
#include "Presentation/OptionsPanel.h"
#include "Presentation/OptionsPanel/Submodules/SkinMixChoices.h"
#include "Presentation/UiFonts.h"
#include "Presentation/UiKit.h"
#include "Presentation/UiTheme.h"
#include "TestAssets.h"
#include "TestAudioBackends.h"
#include "Texts/TextCatalog.h"
#include "Utf8/Utf8.h"

#include <Windows.h>
#include <Psapi.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace PhantomCore
{
struct InputStateTestAccess
{
    static void Key(InputState &input, const std::uint16_t key) { input.Reset(); input.SetKey(key, true, 1); }
};
} // namespace PhantomCore

namespace skin_mix_test
{
    namespace fs = std::filesystem;
    using namespace PhantomCore;

    inline void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error("Skin window: " + message);
    }

    // Reads an image over a few Updates, and counts what is held.
    class LateRenderer final : public Visual2DRenderSystem
    {
      public:
        std::variant<ImageHandle, std::string> LoadImageFile(const fs::path &path, ImageFit) override
        {
            if (path.filename() == L"broken.png")
                return std::string("The image does not decode.");
            const ImageHandle image{++last_};
            live_[image.value] = {path.lexically_normal(), delay};
            most = std::max(most, live_.size());
            return image;
        }
        ImagePreparationStatus ImageStatus(const ImageHandle image) const override
        {
            const auto found = live_.find(image.value);
            if (found == live_.end())
                return std::string("The image is gone.");
            return found->second.wait > 0 ? ImagePreparation::Pending : ImagePreparation::Ready;
        }
        std::optional<Size> GetImageSize(const ImageHandle image) const noexcept override
        {
            return live_.contains(image.value) ? std::optional{size} : std::nullopt;
        }
        void ReleaseImage(const ImageHandle image) noexcept override { live_.erase(image.value); }
        void Step()
        {
            for (auto &[id, image] : live_)
                image.wait = std::max(0, image.wait - 1);
        }
        [[nodiscard]] fs::path PathOf(const ImageHandle image) const
        {
            const auto found = live_.find(image.value);
            return found == live_.end() ? fs::path{} : found->second.path;
        }
        [[nodiscard]] std::size_t Live() const noexcept { return live_.size(); }
        // The play pictures held, by name. Of the drawer's own parts only the key columns show some.
        [[nodiscard]] std::multiset<std::string> LivePlayPictures() const
        {
            std::multiset<std::string> names;
            for (const auto &[id, image] : live_)
                if (image.path.wstring().find(L"InGame") != std::wstring::npos)
                    names.insert(utf8::ToUtf8Lossy(image.path.filename().wstring()));
            return names;
        }
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point, std::uint32_t) override {}
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &, Size, const Float4x4 &) override {}
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t, std::uint32_t) override
        {
            return {};
        }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override {}

        int delay{2};
        Size size{40, 80};
        std::size_t most{};

      private:
        struct Image
        {
            fs::path path;
            int wait{};
        };
        std::map<std::uint64_t, Image> live_;
        std::uint64_t last_{};
    };

    // The sounds that started, in order.
    inline std::vector<fs::path> &Played()
    {
        static std::vector<fs::path> played; // style-allow(static): what the test's audio backend writes for its checks.
        return played;
    }
    class HeardClip final : public TestAudioClip
    {
      public:
        explicit HeardClip(fs::path file) : TestAudioClip(100'000), file_(std::move(file)) {}
        std::variant<std::unique_ptr<IAudioVoiceBackend>, std::string> Play(const AudioPlaybackSettings &,
                                                                            IAudioBusBackend *) override
        {
            Played().push_back(file_);
            return std::make_unique<TestAudioVoice>();
        }

      private:
        fs::path file_;
    };

    struct Screen
    {
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings;
        AudioSystem audio;
        TextCatalog texts{assets};
        LateRenderer renderer;
        ScreenVisual2DManager visuals;
        SkinSetSelection skins{assets};
        const UiFonts fonts{assets};
        const UiTheme theme{fonts};
        Visual2DCanvas canvas; // Its nodes' pictures borrow the skins and the image registry.
        std::unique_ptr<OptionsPanel> panel;
        Visual2DInputRouter router;
        Visual2DKeyboardRouter keyboard;

        explicit Screen(const fs::path &file) : settings(file, assets)
        {
            AudioConfig config;
            config.preferredBackend = AudioOutputBackend::NoSound;
            const auto failed = audio.Initialize(config, nullptr,
                                                 [](IAudioBackend &, const fs::path &sound, AudioLoadMode)
                                                     -> std::variant<std::unique_ptr<IAudioClipBackend>, std::string>
                                                 { return std::make_unique<HeardClip>(sound); });
            Check(!failed, "the test audio starts");
            visuals.Initialize(renderer, {1280, 720});
            skins.Initialize();
            panel = std::make_unique<OptionsPanel>(canvas, audio, texts, settings, skins, theme, nullptr, &visuals);
            panel->Toggle();
            panel->Update(.2);
        }
        ~Screen()
        {
            panel.reset();
            visuals.Shutdown();
            audio.Shutdown();
        }
        Screen(const Screen &) = delete;
        Screen &operator=(const Screen &) = delete;

        void Frame(const double seconds = 0, const std::optional<Point> at = {}, const bool down = false,
                   const bool changed = false, const float wheel = 0, const InputState &input = {})
        {
            renderer.Step();
            panel->Update(seconds);
            PointerInput pointer;
            pointer.available = at.has_value();
            pointer.position = at.value_or(Point{});
            pointer.leftButtonDown = down;
            pointer.leftButtonPressed = down && changed;
            pointer.leftButtonReleased = !down && changed;
            // As the Scenes do: over the drawer the wheel is the drawer's own.
            pointer.wheelDelta = panel->TakesWheelAt(at) ? 0.0F : wheel;
            router.InvalidateHitTest();
            router.Process(canvas, pointer);
            const KeyboardCanvas entry{&canvas, &router, {}};
            const auto keys = keyboard.Process({&entry, 1}, {{}, nullptr});
            static_cast<void>(panel->ProcessInput(input, at, router.HoveredNode().value_or(NodeId{}), router, keys));
            for (const PhantomCore::Action &action : canvas.TakeActions())
                static_cast<void>(panel->ProcessAction(action));
            canvas.Update(seconds);
        }
        void Frames(const int count, const double seconds)
        {
            for (int frame = 0; frame < count; ++frame)
                Frame(seconds);
        }
        [[nodiscard]] static Point Middle(const Visual2DNode &node)
        {
            const auto bounds = node.BoundsInCanvas();
            return {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
        }
        void Click(const Visual2DNode &node)
        {
            const auto at = Middle(node);
            Frame(0, at, true, true);
            Frame(0, at, false, true);
        }
        void Key(const std::uint16_t key)
        {
            InputState input;
            InputStateTestAccess::Key(input, key);
            Frame(0, {}, false, false, 0, input);
        }
        static Visual2DNode *Look(Visual2DNode &node, const std::string_view name)
        {
            if (node.Name() == name)
                return &node;
            for (const auto &child : node.Children())
                if (auto *const found = Look(*child, name))
                    return found;
            return nullptr;
        }
        Visual2DNode &Node(const std::string_view name)
        {
            auto *const found = Look(canvas.Root(), name);
            Check(found != nullptr, "no node named " + std::string(name));
            return *found;
        }
        [[nodiscard]] static Visual2DNode &Part(Visual2DNode &row, const std::string_view name)
        {
            auto *const found = Look(row, name);
            Check(found != nullptr, "a row has no " + std::string(name));
            return *found;
        }
        // The rows of a list that show an entry, from top to bottom.
        std::vector<Visual2DNode *> Rows(const std::string &list)
        {
            std::vector<Visual2DNode *> rows;
            const auto collect = [&](auto &&self, Visual2DNode &node) -> void
            {
                if (node.Name() == list + ".Row" && node.IsVisible())
                    rows.push_back(&node);
                for (const auto &child : node.Children())
                    self(self, *child);
            };
            collect(collect, Node(list));
            std::ranges::sort(rows, std::ranges::greater{}, [](const Visual2DNode *row) { return row->Bounds().y; });
            return rows;
        }
        [[nodiscard]] static std::wstring Text(Visual2DNode &row, const std::string_view name)
        {
            return std::wstring(Part(row, name).GetComponent<TextVisualComponent>()->Text());
        }
        Visual2DNode &RowNamed(const std::string &list, const std::wstring &name)
        {
            for (auto *const row : Rows(list))
                if (Text(*row, "Name") == name)
                    return *row;
            throw std::runtime_error("Skin window: no row " + utf8::ToUtf8Lossy(name) + " in " + list);
        }
        // The picture a row's box shows (the one that comes, while it fades).
        fs::path Picture(Visual2DNode &row)
        {
            fs::path shown;
            float strongest = 0;
            for (const auto &child : Part(row, "Pictures").Children())
            {
                const auto &style = child->GetComponent<SpriteVisualComponent>()->Style();
                if (!child->IsVisible() || style.normal.alpha < strongest)
                    continue;
                strongest = style.normal.alpha;
                shown = renderer.PathOf(style.normalImage);
            }
            return shown;
        }
        void Open()
        {
            auto &button = Node("Options.SkinMix.Open");
            options_test::Reveal(canvas, Node("Options.Viewport"), button);
            Click(button);
            Check(IsOpen(), "the button opens it");
        }
        bool IsOpen() { return Look(canvas.Root(), "Options.SkinMix.Overlay") && Node("Options.SkinMix.Overlay").IsVisible(); }
    };

    inline constexpr const char *PlacesList = "Options.SkinMix.Places", *SkinsList = "Options.SkinMix.Skins",
                                *PartsList = "Options.SkinMix.Parts";

    // The places the window lists: every element of the Default Skin once, each place named and not empty.
    inline void PlacesChecks()
    {
        const BuiltInAssets assets = InstallTestAssets();
        const TextCatalog texts{assets};
        SkinSetSelection skins{assets};
        skins.Initialize();
        const SkinPlaces places = skins.Places();
        const auto all = places.All();
        Check(all.front().name == skin_tree::Whole && !all.front().above, "the whole is the first place");
        std::set<std::string> names, elements;
        std::set<std::pair<std::size_t, std::wstring>> captions;
        for (std::size_t index = 0; index < all.size(); ++index)
        {
            const auto &place = all[index];
            Check(names.insert(place.name).second, place.name + " stands once");
            Check(!place.pictures.empty() || !place.sounds.empty(), place.name + " holds something");
            const auto groups = skin_tree::Groups();
            const bool isGroup = std::ranges::find(groups, place.name, &skin_tree::Group::name) != groups.end();
            Check(place.IsLeaf() != isGroup, place.name + " is a leaf or a group");
            const std::wstring caption(texts.Get("SkinPlaces." + place.name));
            Check(!caption.empty(), place.name + " has a name to show (en.ini [SkinPlaces])");
            Check(captions.emplace(place.above.value_or(all.size()), caption).second, place.name + " has a name of its own there");
            Check(!place.IsLeaf() || std::ranges::count(caption, L' ') <= 1, place.name + " is called by one or two words");
            for (const auto below : place.below)
                Check(all[below].above == index && all[below].depth == place.depth + 1, all[below].name + " knows its group");
            if (place.IsLeaf())
                for (const auto *const list : {&place.pictures, &place.sounds})
                    for (const auto &element : *list)
                        Check(elements.insert(element).second && skin_tree::PlaceOf(element) == place.name,
                              element + " is in one leaf, its own");
        }
        const auto held = all.front().pictures.size() + all.front().sounds.size();
        Check(held == elements.size() && all.front().sounds.size() == 8, "the whole holds every picture and sound");
        const auto find = [&](const std::string_view name) -> const SkinPlace & { return all[places.Find(name).value()]; };
        Check(find("Taiko.HitSounds").pictures.empty() && find("Taiko.HitSounds").sounds.size() == 5, "hit sounds are sounds");
        Check(all[find("Taiko.Circle.Highlight.Glow").above.value()].name == "Taiko.Circle" && !places.Find("Taiko.Circle.Highlight"),
              "a leaf stands right below its group");
    }

    inline void WriteSkin(const fs::path &skins, const std::wstring &name, const std::vector<std::string> &files)
    {
        for (const auto &file : files)
        {
            const auto path = skins / name / file;
            fs::create_directories(path.parent_path());
            std::ofstream(path, std::ios::binary) << "picture";
        }
    }

    // Opening, the tree, the skins and the places below, choosing at each of them, following again and closing.
    inline void ChoiceChecks(const fs::path &skins, const fs::path &defaults)
    {
        WriteSkin(skins, L"Window Neon", {"InGame/note.png", "InGame/Highlight/Glow.png", "InGame/JudgementCircle.png"});
        WriteSkin(skins, L"Window White", {"InGame/note.png", "InGame/broken.png", "MusicSelect/Go.png"});
        std::ofstream(skins / "Window White/skin.ini") << "[Taiko]\nHighlight.Glow=broken.png\n";
        const auto owner = std::make_unique<Screen>(skins / "window-options.ini");
        auto &screen = *owner;
        const auto before = screen.renderer.LivePlayPictures();
        screen.Open();
        screen.Frame();
        std::wstring tree;
        for (auto *const row : screen.Rows(PlacesList))
            tree += Screen::Text(*row, "Name") + L"|";
        Check(tree.starts_with(L"All|Menus|Title|Song select|Loading|Result|Options|Editor|Icons & buttons|Play|HUD|"),
              "the tree shows its groups in order");
        Check(!screen.panel->TakesWheelAt(Screen::Middle(*screen.Rows(PlacesList).front())),
              "the wheel over the window is not the drawer's");

        // The whole: no row to follow, and every skin.
        Check(Screen::Text(*screen.Rows(SkinsList).front(), "Name") == L"Default Skin", "the whole has nothing to follow");
        // Scrolled by the wheel over it, the tree shows its end.
        const auto over = Screen::Middle(*screen.Rows(PlacesList)[3]);
        for (int turn = 0; turn < 12; ++turn)
            screen.Frame(0, over, false, false, -1);
        screen.Click(screen.RowNamed(PlacesList, L"Taiko"));
        Check(Screen::Text(*screen.Rows(SkinsList).front(), "Name") == L"Same as All" &&
                  Screen::Text(*screen.Rows(SkinsList).front(), "Follows") == L"Default Skin",
              "a place can follow the one above, whose skin is named");
        Check(screen.Rows(PartsList).size() >= 4 && Screen::Text(*screen.Rows(PartsList).front(), "Name") == L"Notes",
              "the places right below are listed");

        // A choice counts and is saved at once; the places below follow it.
        screen.Click(screen.RowNamed(SkinsList, L"Window Neon"));
        Check(screen.skins.Choices().at("Taiko") == L"Window Neon", "a click chooses the skin");
        Check(Screen::Part(screen.RowNamed(SkinsList, L"Window Neon"), "Check").IsVisible() &&
                  !Screen::Part(screen.RowNamed(SkinsList, L"Default Skin"), "Check").IsVisible(),
              "the chosen skin is marked");
        Check(Screen::Text(screen.RowNamed(PlacesList, L"Circle"), "Skin") == L"Window Neon" &&
                  !Screen::Part(screen.RowNamed(PlacesList, L"Circle"), "Dot").IsVisible() &&
                  Screen::Part(screen.RowNamed(PlacesList, L"Taiko"), "Dot").IsVisible(),
              "the places below follow, and only the chosen one has a dot");

        // One of the places below, by its own list.
        const auto chooseBelow = [&screen](const std::wstring &name, const std::size_t item)
        {
            PhantomCore::Action action;
            action.source = Screen::Part(screen.RowNamed(PartsList, name), "List").Id();
            action.change = PhantomCore::Action::SelectionChanged{item};
            Check(screen.panel->ProcessAction(action), "a list of a place below is answered");
            screen.Frame();
        };
        const auto itemOf = [&screen](const std::wstring &name, const std::wstring &skin)
        {
            const auto &items = ui_kit::DropdownOf(Screen::Part(screen.RowNamed(PartsList, name), "List")).Items();
            return static_cast<std::size_t>(std::ranges::find(items, skin) - items.begin());
        };
        Check(itemOf(L"Circle", L"Same as Taiko") == 0, "its first entry follows");
        chooseBelow(L"Circle", itemOf(L"Circle", L"Window White"));
        Check(screen.skins.Choices().at("Taiko.Circle") == L"Window White" &&
                  Screen::Text(screen.RowNamed(PlacesList, L"Circle"), "Skin") == L"Window White",
              "a place below takes another skin");
        Check(screen.skins.Image("Taiko", "note") == skins / "Window Neon/InGame/note.png", "the others stay");
        // The same skin as above is still a choice of its own.
        chooseBelow(L"Circle", itemOf(L"Circle", L"Window Neon"));
        Check(screen.skins.Choices().at("Taiko.Circle") == L"Window Neon", "the same skin as above can be chosen");
        chooseBelow(L"Circle", 0);
        Check(!screen.skins.Choices().contains("Taiko.Circle"), "a place below follows again");

        // Unfolded, the elements of a group are places too.
        chooseBelow(L"Circle", itemOf(L"Circle", L"Window White"));
        screen.Click(Screen::Part(screen.RowNamed(PlacesList, L"Circle"), "Fold"));
        for (int turn = 0; turn < 12; ++turn)
            screen.Frame(0, over, false, false, -1);
        screen.Click(screen.RowNamed(PlacesList, L"Highlight glow"));
        Check(screen.Node("Options.SkinMix.Place").GetComponent<TextVisualComponent>()->Text() == L"Highlight glow",
              "the title is the element's name in the language file");
        Check(!screen.Node(PartsList).IsVisible(), "a single element has nothing below it");
        // Its picture in a skin whose file does not read is the Default Skin's, as in the game.
        screen.Frames(20, .1);
        Check(screen.Picture(screen.RowNamed(SkinsList, L"Window White")) == defaults / "InGame/Highlight/Glow.png" &&
                  screen.Picture(screen.RowNamed(SkinsList, L"Window Neon")) == skins / "Window Neon/InGame/Highlight/Glow.png",
              "each skin shows its own picture, or the default one");
        screen.Click(screen.RowNamed(SkinsList, L"Default Skin"));
        Check(screen.skins.Choices().at("Taiko.Circle.Highlight.Glow") == L"Default Skin", "an element takes a skin");

        // Reset: the place and what is below it follow again, the ones beside it do not.
        screen.Click(screen.RowNamed(PlacesList, L"Circle"));
        screen.Click(screen.Node("Options.SkinMix.Reset"));
        Check(screen.skins.Choices().size() == 2 && screen.skins.Choices().contains("Taiko"),
              "Reset takes back the place and all below it");
        // The whole skin of the drawer's list and the window's are one.
        SkinSetSelection again{screen.assets};
        again.Initialize();
        Check(again.Choices() == screen.skins.Choices(), "what was chosen is in the file");

        // The window closes by Escape, and the drawer stays.
        screen.Key(VK_ESCAPE);
        Check(!screen.IsOpen() && screen.panel->IsOpen(), "Escape closes the window only");
        std::string held;
        for (const auto &name : screen.renderer.LivePlayPictures())
            held += name + " ";
        Check(screen.renderer.LivePlayPictures() == before, "a closed window holds no picture: " + held);
        screen.Open();
        screen.Click(screen.Node("Options.SkinMix.Apply"));
        Check(!screen.IsOpen(), "Done closes it");
        screen.Open();
        screen.panel->Toggle();
        screen.Frame(.3);
        Check(!screen.IsOpen(), "it closes with the drawer");
    }

    // The pictures: all boxes on the same element, two seconds each, whole in the box, and late ones waited for.
    inline void PictureChecks(const fs::path &skins, const fs::path &defaults)
    {
        const auto owner = std::make_unique<Screen>(skins / "window-options.ini");
        auto &screen = *owner;
        screen.Open();
        for (int turn = 0; turn < 12; ++turn)
            screen.Frame(0, Screen::Middle(*screen.Rows(PlacesList)[3]), false, false, -1);
        screen.Click(screen.RowNamed(PlacesList, L"Circle"));
        const auto &all = screen.skins.Places();
        const auto &circle = all.All()[all.Find("Taiko.Circle").value()];
        Check(circle.pictures.size() == 3, "the circle has three pictures");
        constexpr double Tick = .05;
        const auto expected = [&](const std::optional<std::wstring> &skin, const std::size_t step)
        { return screen.skins.CandidateImage("Taiko.Circle", skin, circle.pictures[step % circle.pictures.size()]).lexically_normal(); };
        for (std::size_t step = 0; step < 5; ++step)
        {
            // Read, faded in and standing at the end of its two seconds.
            screen.Frames(static_cast<int>(SkinMixChoices::StepSeconds / Tick) - (step == 0 ? 1 : 0), Tick);
            Check(screen.Picture(*screen.Rows(SkinsList).front()) == expected(std::nullopt, step), "the place's picture is due");
            for (const auto *const skin : {L"Default Skin", L"Window Neon", L"Window White"})
            {
                const auto shown = screen.Picture(screen.RowNamed(SkinsList, skin));
                const auto due = expected(skin, step);
                const auto usual = due.filename() == L"broken.png" ? defaults / "InGame/Highlight/Glow.png" : due;
                Check(shown == usual, "every skin shows the same element at the same time");
            }
        }
        // Whole in the box: a picture twice as high as wide is as high as the box.
        auto &box = Screen::Part(*screen.Rows(SkinsList).front(), "Pictures");
        const auto room = box.NodeSize();
        Check(std::abs(room.width / room.height - 16.0F / 9.0F) < .01F, "the box is 16:9");
        for (const auto &sprite : box.Children())
            if (sprite->IsVisible())
                Check(std::abs(sprite->Bounds().height - room.height) < .01F &&
                          std::abs(sprite->Bounds().width - room.height / 2) < .01F,
                      "a picture keeps its ratio and touches the box");
        // A 16:9 file read smaller is 228x128, a little wider than 16:9: it still covers the box.
        screen.renderer.size = {228, 128};
        screen.Frames(static_cast<int>(2 * SkinMixChoices::StepSeconds / Tick), Tick);
        for (const auto &sprite : box.Children())
            if (sprite->IsVisible())
                Check(sprite->Bounds().height == room.height && sprite->Bounds().width == room.width,
                      "a picture read smaller leaves no line of the box");
        // Pictures that take longer than their two seconds: what stands stays until the next one is there.
        screen.renderer.delay = 60;
        const auto stood = screen.Picture(*screen.Rows(SkinsList).front());
        screen.Frames(1, SkinMixChoices::StepSeconds * 3);
        screen.Frames(10, Tick);
        Check(!screen.Picture(*screen.Rows(SkinsList).front()).empty(), "a late picture leaves the one before it");
        screen.renderer.delay = 2;
        screen.Frames(200, Tick);
        Check(!stood.empty() && !screen.Picture(*screen.Rows(SkinsList).front()).empty(), "the late picture comes");

        // Sounds have a button, which plays them one after another.
        screen.Click(screen.RowNamed(PlacesList, L"Hit sounds"));
        auto &row = screen.RowNamed(SkinsList, L"Default Skin");
        Check(!Screen::Part(row, "Pictures").IsVisible() && Screen::Part(row, "Play").IsVisible(), "sounds have a button");
        Played().clear();
        screen.Click(Screen::Part(row, "Play"));
        screen.Frames(60, Tick);
        Check(Played().size() == 5 && fs::equivalent(Played().front(), defaults / "HitSounds/TaikoMode/bigdon.wav"),
              "the button plays each of the place's sounds once");
        Check(!screen.skins.Choices().contains("Taiko.HitSounds"), "playing a sound chooses nothing");
        screen.Click(Screen::Part(row, "Play"));
        screen.Frames(3, Tick);
        screen.Key(VK_ESCAPE);
        const auto played = Played().size();
        screen.Frames(60, Tick);
        Check(Played().size() == played, "closing the window ends its sounds");
    }

    [[nodiscard]] inline std::size_t PrivateBytes()
    {
        PROCESS_MEMORY_COUNTERS_EX counters{};
        counters.cb = sizeof(counters);
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters), sizeof(counters));
        return counters.PrivateUsage;
    }

    // Many skins, places changed faster than pictures are read, and the window opened and closed again and again.
    inline void StressChecks(const fs::path &skins)
    {
        constexpr int SkinCount = 200, Openings = 100;
        for (int index = 0; index < SkinCount; ++index)
            WriteSkin(skins, L"Many " + std::to_wstring(index), {"InGame/note.png"});
        const auto owner = std::make_unique<Screen>(skins / "window-options.ini");
        auto &screen = *owner;
        const auto before = screen.renderer.LivePlayPictures();
        const auto start = std::chrono::steady_clock::now();
        const auto sinceStart = [&start]
        { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); };
        screen.Open();
        screen.Frame();
        const double opened = sinceStart();
        const auto nodes = options_test::CountNodes(screen.canvas.Root());
        std::size_t most = 0;
        double slowest = 0;
        // Through all skins by the wheel, with a place change every few turns.
        for (int turn = 0; turn < 600; ++turn)
        {
            const auto begin = std::chrono::steady_clock::now();
            screen.Frame(.05, Screen::Middle(screen.Node(SkinsList)), false, false, turn % 90 < 60 ? -4.0F : 4.0F);
            if (turn % 7 == 0)
            {
                const auto rows = screen.Rows(PlacesList);
                screen.Click(*rows[static_cast<std::size_t>(turn / 7) % (rows.size() - 1)]);
            }
            most = std::max(most, screen.renderer.Live());
            slowest = std::max(slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
        }
        Check(options_test::CountNodes(screen.canvas.Root()) <= nodes + 120, "scrolling and changing places makes no more rows");
        // Every box in view holds two at most; the drawer's own icons and parts are the rest.
        const auto boxes = screen.Rows(SkinsList).size() + screen.Rows(PartsList).size();
        screen.Key(VK_ESCAPE);
        const auto closed = screen.renderer.Live();
        Check(screen.renderer.LivePlayPictures() == before, "closing it lets go of every preview");
        Check(most <= closed + 2 * (boxes + 14), "only the boxes in view hold pictures");
        screen.Open();
        screen.Frames(5, .05);
        screen.Key(VK_ESCAPE);
        const auto memory = PrivateBytes();
        const auto rowNodes = options_test::CountNodes(screen.canvas.Root());
        for (int opening = 0; opening < Openings; ++opening)
        {
            screen.Open();
            screen.Frames(5, .05);
            screen.Key(VK_ESCAPE);
            Check(screen.renderer.Live() == closed, "each closing lets go of every picture");
        }
        Check(options_test::CountNodes(screen.canvas.Root()) == rowNodes, "opening again makes no nodes");
        const auto grown = static_cast<double>(PrivateBytes()) - static_cast<double>(memory);
        constexpr double Megabyte = 1024.0 * 1024.0;
        Check(grown < 8 * Megabyte, "opening and closing does not grow the memory");
        std::cout << "Skin window with " << SkinCount << " skins: opened in " << opened << " ms, slowest frame " << slowest
                  << " ms, most images " << most << " (closed " << closed << "), " << Openings << " openings grew "
                  << grown / Megabyte << " MB\n";
        for (int index = 0; index < SkinCount; ++index)
            fs::remove_all(skins / ("Many " + std::to_string(index)));
    }

    inline void Run(const fs::path &skins, const fs::path &defaults)
    {
        // Only this window's skins, so that all of them stand in the list without scrolling.
        fs::remove_all(skins);
        fs::create_directories(skins);
        PlacesChecks();
        ChoiceChecks(skins, defaults);
        fs::remove(skins / "skin.ini");
        PictureChecks(skins, defaults);
        fs::remove(skins / "skin.ini");
        StressChecks(skins);
        fs::remove(skins / "skin.ini");
    }
} // namespace skin_mix_test
