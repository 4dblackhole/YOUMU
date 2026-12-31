#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include "App/AssetPaths.h"
#include "App/GameDataPaths.h"
#include "App/SkinTree.h"
#include "TestAssets.h"
#include "ColorContrast.h"
#include "App/SkinManifest.h"
#include "GameScene/YOUMULogoScene/Submodules/LogoView.h"
#include "GameScene/MusicSelectScene/Submodules/MusicSelectView.h"
#include "Presentation/ModePresentation.h"
#include "GameFlow/Submodules/GameplayAudioSession.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "Taiko/TaikoMode.h"
#include "TestAudioBackends.h"
#include "Presentation/OptionsPanel.h"
#include "Presentation/SkinVisualComponent.h"
#include "Presentation/UiColors.h"
#include "SkinMixTests.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <map>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>
#include "../TestFailureReporting.h"

using namespace PhantomCore;

namespace
{
    namespace fs = std::filesystem;

    void Check(bool value, const char *message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    void Write(const fs::path &path, std::string_view bytes)
    {
        fs::create_directories(path.parent_path());
        std::ofstream out(path, std::ios::binary);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        Check(out.good(), "Could not write an isolated skin fixture.");
    }
    void Copy(const fs::path &source, const fs::path &target)
    {
        fs::create_directories(target.parent_path());
        fs::copy_file(source, target, fs::copy_options::overwrite_existing);
    }
    // A picture's pixels, four bytes each (blue, green, red, alpha), row by row.
    struct Pixels
    {
        UINT width{}, height{};
        std::vector<BYTE> bytes;
    };
    Pixels ReadPixels(const fs::path &file)
    {
        using Microsoft::WRL::ComPtr;
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        Check(SUCCEEDED(initialized) || initialized == RPC_E_CHANGED_MODE, "COM must start to read a picture.");
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        Check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_PPV_ARGS(&factory))) &&
                  SUCCEEDED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                                                               WICDecodeMetadataCacheOnDemand, &decoder)) &&
                  SUCCEEDED(decoder->GetFrame(0, &frame)),
              "A skin picture must decode.");
        Check(SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
                  SUCCEEDED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                                  nullptr, 0, WICBitmapPaletteTypeCustom)),
              "A skin picture must convert to 32-bit pixels.");
        UINT width = 0, height = 0;
        Check(SUCCEEDED(converter->GetSize(&width, &height)), "A skin picture must have a size.");
        std::vector<BYTE> pixels(static_cast<std::size_t>(width) * height * 4);
        Check(SUCCEEDED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data())),
              "A skin picture's pixels must be readable.");
        return {width, height, std::move(pixels)};
    }
    // The most common fully opaque colour of a picture: a balloon's plate, a note's face.
    std::array<int, 3> DominantColor(const fs::path &file)
    {
        const auto pixels = ReadPixels(file).bytes;
        std::map<std::array<int, 3>, std::size_t> counts;
        for (std::size_t i = 0; i + 3 < pixels.size(); i += 4)
            if (pixels[i + 3] == 255)
                ++counts[{pixels[i + 2], pixels[i + 1], pixels[i]}];
        Check(!counts.empty(), "A skin picture must have opaque pixels.");
        return std::ranges::max_element(counts, {}, [](const auto &entry) { return entry.second; })->first;
    }
    // The colour a grey note picture shows once the mode tints it.
    std::array<int, 3> TintedColor(const std::array<int, 3> &grey, const Color tint)
    {
        return {static_cast<int>(std::lround(grey[0] * tint.red)), static_cast<int>(std::lround(grey[1] * tint.green)),
                static_cast<int>(std::lround(grey[2] * tint.blue))};
    }
    bool Near(const std::array<int, 3> &a, const std::array<int, 3> &b)
    {
        return std::abs(a[0] - b[0]) <= 1 && std::abs(a[1] - b[1]) <= 1 && std::abs(a[2] - b[2]) <= 1;
    }
    // The balloon is drawn red, like a Don note, in play (head and processing picture); the DengDeng keeps the roll gold.
    void BalloonArtChecks(const fs::path &defaults)
    {
        const auto folder = defaults / "InGame";
        const auto face = DominantColor(folder / "note.png");
        const auto don = TintedColor(face, NoteColor("Taiko", NoteVisualKind::Don));
        const auto roll = TintedColor(face, NoteColor("Taiko", NoteVisualKind::Roll));
        const auto balloon = DominantColor(folder / "Balloon.png"), balloonProcessing = DominantColor(folder / "BalloonProcessing.png");
        const auto dengDeng = DominantColor(folder / "DengDeng.png"), dengDengProcessing = DominantColor(folder / "DengDengProcessing.png");
        Check(Near(balloon, don) && Near(balloonProcessing, don),
              "The balloon pictures show the colour a Don note shows.");
        Check(balloon[0] > balloon[1] * 2 && balloon[0] > balloon[2] * 2, "The balloon is red.");
        Check(!Near(balloon, dengDeng) && !Near(balloonProcessing, dengDengProcessing) && !Near(balloon, roll),
              "A balloon differs in colour from a DengDeng and from a roll.");
    }
    // A PNG's width and height from its header.
    std::array<unsigned, 2> PngSize(const fs::path &file)
    {
        std::ifstream stream(file, std::ios::binary);
        std::array<unsigned char, 24> header{};
        Check(static_cast<bool>(stream.read(reinterpret_cast<char *>(header.data()), header.size())),
              "A skin picture must have a PNG header.");
        const auto read = [&](const std::size_t at)
        { return (unsigned{header[at]} << 24) | (unsigned{header[at + 1]} << 16) | (unsigned{header[at + 2]} << 8) | header[at + 3]; };
        return {read(16), read(20)};
    }
    // The editor's tool pictures (Editor/ToolBalloon.png, ToolDengDeng.png): square, and the balloon is drawn in the
    // colour a Don note shows, like the balloon in play.
    void ToolIconChecks(const fs::path &defaults)
    {
        const auto folder = defaults / "Editor";
        const auto balloon = folder / "ToolBalloon.png", dengDeng = folder / "ToolDengDeng.png";
        Check(fs::is_regular_file(balloon) && fs::is_regular_file(dengDeng), "The tool pictures must be in the skin.");
        const std::array<unsigned, 2> square{140, 140};
        Check(PngSize(balloon) == square && PngSize(dengDeng) == square, "The tool pictures are 140 x 140.");
        const auto face = DominantColor(defaults / "InGame/note.png");
        const auto don = TintedColor(face, NoteColor("Taiko", NoteVisualKind::Don));
        Check(Near(DominantColor(balloon), don), "The balloon's tool picture shows the colour a Don note shows.");
        Check(!Near(DominantColor(dengDeng), don), "The DengDeng's tool picture is a drum face, not a red balloon.");
        // The tool strip's line icons are white and tinted by the strip (lit or dimmed).
        const std::array<unsigned, 2> lineSize{96, 96};
        for (const auto *name : {"ToolMarquee.png", "ToolDraw.png", "ToolCursor.png"})
        {
            Check(fs::is_regular_file(folder / name) && PngSize(folder / name) == lineSize,
                  "A tool strip icon must be in the skin, 96 x 96.");
            Check(Near(DominantColor(folder / name), {255, 255, 255}), "A tool strip icon is white.");
        }
    }
    void ManifestChecks(const fs::path &root, const fs::path &defaults)
    {
        const auto skin = root / "manifest";
        Write(skin / L"그림 폴더/아이콘 #1.png", "isolated fixture");
        Write(skin / "skin.ini", "\xEF\xBB\xBF[Folders]\r\nLogo=그림 폴더\r\n[Logo]\r\n"
                                 "Background=\"아이콘 #1.png\"\r\nSelectionCursor=missing.png\r\n"
                                 "Menu.Button=../escape.png\r\n[MusicSelect]\r\nBackground=\r\n");
        const auto images = LoadSkinImages(skin, defaults);
        Check(images.paths.at("Logo.Background") == skin / L"그림 폴더/아이콘 #1.png",
              "Both directory and filename must be relative, with UTF-8/BOM/CRLF support.");
        Check(images.paths.at("Logo.SelectionCursor") == defaults / "Logo/Menu/SelectionCursor.png",
              "A missing custom filename must fall back by component, not by custom filename.");
        Check(images.paths.at("Logo.Menu.Button") == defaults / "Logo/Menu/Button.png",
              "Parent traversal must fall back without affecting other components.");
        Check(images.paths.at("Taiko.note") == defaults / "InGame/note.png" &&
                  images.paths.at("MusicSelect.Background") == defaults / "MusicSelect/Background.png" &&
                  images.diagnostics.size() == 2,
              "Unspecified scenes and a key without a file show the default.");
        Write(skin / "skin.ini", "[Folders]\nLogo=C:\\absolute\n[Logo]\nBackground=/rooted.png\n"
                                 "SelectionCursor=../escape.png\nMenu.Button=\\\\server\\share.png\n"
                                 "[Broken\nBackground=wrong.png\n[Logo]\nBackground=\"\n");
        const auto invalid = LoadSkinImages(skin, defaults);
        Check(invalid.paths.at("Logo.Background") == defaults / "Logo/Background.png" && invalid.diagnostics.size() >= 6,
              "Invalid paths and sections must not escape into scene loading.");
        Write(skin / "skin.ini", "[Logo]\nBackground=missing.png\nBackground=other.png\n");
        Check(LoadSkinImages(skin, defaults).diagnostics.size() == 2,
              "Duplicate keys and missing files must be diagnosed.");
        Write(skin / "skin.ini", "[Logo]\nBackground=\xFF\n");
        Check(LoadSkinImages(skin, defaults).paths.at("Logo.Background") == defaults / "Logo/Background.png",
              "Invalid UTF-8 must leave the embedded defaults usable.");
        Write(root / "partial/InGame/note.png", "isolated fixture");
        Check(LoadSkinImages(root / "partial", defaults).paths.at("Taiko.note") ==
                  root / "partial/InGame/note.png",
              "Partial skins may inherit the default manifest mappings.");
    }
    class Renderer final : public Visual2DRenderSystem
    {
      public:
        std::variant<ImageHandle, std::string> LoadImageFile(const fs::path &path, ImageFit) override
        {
            ++attempts;
            // A file named broken.png stands for one that does not decode.
            if (path.filename() == L"broken.png")
                return std::string("The image does not decode.");
            // As the real renderer, a file asked for again is the same image: a skin image that falls back to the
            // Default Skin's file (the fallback of a lease) shows the handle that file already has.
            const auto first = static_cast<std::uint64_t>(std::ranges::find(loaded, path) - loaded.begin());
            loaded.push_back(path);
            return ImageHandle{first + 1};
        }
        std::optional<Size> GetImageSize(ImageHandle) const noexcept override
        {
            return Size{96, 96};
        }
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point,
                          std::uint32_t) override
        {
        }
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &,
                         Size, const Float4x4 &) override
        {
        }
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t,
                                                                                      std::uint32_t) override
        {
            return {};
        }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &,
                             const RenderContext &) override
        {
        }
        std::vector<fs::path> loaded;
        std::size_t attempts{}; // Every read, including the ones that fail.
    };
    Visual2DNode &Find(Visual2DNode &root, std::string_view name)
    {
        const auto search = [&](auto &&self, Visual2DNode &node) -> Visual2DNode *
        {
            if (node.Name() == name)
                return &node;
            for (const auto &child : node.Children())
                if (auto *found = self(self, *child))
                    return found;
            return nullptr;
        };
        auto *node = search(search, root);
        if (!node)
            throw std::runtime_error("Skin view node is missing: " + std::string(name));
        return *node;
    }
    ImageHandle Image(Visual2DNode &node)
    {
        return node.GetComponent<SpriteVisualComponent>()->Style().normalImage;
    }
    void ViewChecks(const fs::path &repo, const fs::path &skin, const fs::path &defaults)
    {
        Copy(defaults / "Result/Background/Sky.png", skin / "Title/sky.png");
        Copy(defaults / "InGame/Progress/Track.png", skin / "Title/button.png");
        Copy(defaults / "InGame/Progress/Fill.png", skin / "Title/hover.png");
        Copy(defaults / "Result/Background/Sky.png", skin / "Select/background.png");
        Copy(defaults / "InGame/Progress/Track.png", skin / "Select/panel.png");
        Copy(defaults / "InGame/note.png", skin / "Play/custom.png");
        Write(skin / "skin.ini", "[Folders]\nLogo=Title\nMusicSelect=Select\nInGame=Play\n"
                                 "[Logo]\nBackground=sky.png\nMenu.Button=button.png\n"
                                 "Menu.Button.Hovered=hover.png\n[MusicSelect]\nBackground=background.png\n"
                                 "Panels.Sheet=panel.png\nBack=panel.png\nSongCardFocused=panel.png\n"
                                 "DifficultySelected=panel.png\n[InGame]\nnote=custom.png\nSkip=custom.png\n");
        // The fixture's own selection, lent to the views below like the game client lends its one.
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection selection{assets};
        selection.Initialize(L"Test Skin");
        Check(selection.CurrentName() == L"Test Skin", "The isolated custom skin must be selected.");
        // The tables are lazy: making and initializing the selection reads none, the first image reads the set's table
        // once, and the Default Skin's table is read once at the first fallback lookup.
        Check(selection.TableReads() == 0, "Making and initializing the selection reads no image table.");
        Check(InGame(selection, "note") == skin / "Play/custom.png",
              "Gameplay and editor must use the manifest's shared image mapping.");
        Check(selection.TableReads() == 1, "The first image reads the set's table once.");
        static_cast<void>(selection.Image("InGame", "Skip"));
        static_cast<void>(selection.DefaultImageFor(skin / "Play/custom.png"));
        static_cast<void>(selection.DefaultImageFor(skin / "Play/custom.png"));
        Check(selection.TableReads() == 2, "Later images read nothing; the Default Skin's table is read once.");
        // A state image counts only from the skin that drew the key: this skin's own Skip has no Hovered of its own, so
        // the Default Skin's (made for its own Skip) is not borrowed, while the skin's own Menu.Button.Hovered and the
        // Default Skin's selected pause names (with their default names) are used.
        Check(!selection.Image("InGame", "Skip.Hovered").empty() && selection.StateImage("InGame", "Skip", "Hovered").empty(),
              "A skin's own key never takes the Default Skin's state image.");
        Check(selection.StateImage("Logo", "Menu.Button", "Hovered") == skin / "Title/hover.png" &&
                  selection.StateImage("InGame", "Pause.Resume", "Selected") ==
                      selection.Image("InGame", "Pause.Resume.Selected"),
              "A state image from the same skin as its key is used.");
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts{assets};
        OptionSettings options(skin / "unused.ini", assets);
        const EngineServices services{meshes, textRendering, renderer, audio, windowSize};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: the test's stack is near its limit.
        const UiTheme &theme = *themeOwner;
        // On the heap like the theme: the views hold their tooltips by value.
        const auto logoOwner = std::make_unique<LogoView>(visuals, texts, options, selection, theme);
        auto &logo = *logoOwner;
        logo.Initialize(services);
        logo.BeginScene();
        auto &logoRoot = visuals.FindCanvas(1)->Root();
        // Game Start is the chosen item and uses the selected bar; Editor shows the plain bar.
        auto &start = Find(logoRoot, "YOUMU.Editor");
        const auto &style = start.GetComponent<SpriteVisualComponent>()->Style();
        const auto customButton = style.normalImage;
        Check(style.normalImage && style.hoveredImage && style.normalImage.value != style.hoveredImage.value,
              "Buttons must use authored states; a state the skin omits falls back to the built-in part.");
        Check(style.pressedImage && style.pressedImage.value != style.hoveredImage.value,
              "Buttons must use authored states; a state the skin omits falls back to the built-in part.");
        Check(Find(logoRoot, "YOUMU.LogoBackground").IsVisible() && Image(Find(logoRoot, "YOUMU.LogoBackground")),
              "The title shows the skin's full-screen sky.");
        const auto &backgroundStyle = Find(logoRoot, "YOUMU.LogoBackground")
                                          .GetComponent<SpriteVisualComponent>()->Style();
        Check(backgroundStyle.normal.red == 1 && backgroundStyle.normal.green == 1 && backgroundStyle.normal.blue == 1,
              "A custom logo background must retain its authored RGB.");
        SongSelectionState songs;
        songs.FinishCatalog(SongCatalog{}.Load(repo / "Client/Assets/Songs"));
        Check(!songs.Catalog().songs.empty(), "The skin integration test needs the real bundled song catalog.");
        // On the heap like the logo view.
        const auto musicOwner = std::make_unique<MusicSelectView>(
            visuals, songs, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts, options, selection, theme,
            PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &music = *musicOwner;
        music.Initialize(services);
        music.SetVisible(true);
        auto &musicRoot = visuals.FindCanvas(2)->Root();
        auto &sheet = Find(musicRoot, "Sheet");
        auto &back = Find(musicRoot, "Back");
        const auto customSheet = Image(sheet);
        Check(customSheet && Image(back).value == customSheet.value &&
                  Image(Find(musicRoot, "SheetExtension")).value == customSheet.value,
              "A selected skin replaces the sheet, its wide-screen extension and button images.");
        Check(back.GetComponent<SpriteVisualComponent>()->Style().normal.alpha==1,
              "Skinned controls retain their authored opacity.");
        Check(sheet.GetComponent<SpriteVisualComponent>()->Style().normal.alpha==1,
              "A part image is drawn at its own opacity; the translucent fallback colour does not thin it again.");
        auto &card = Find(musicRoot, "Song.0");
        Check(Image(card).value == customSheet.value, "Virtualized song cards must accept skin images.");
        const auto loads = renderer.loaded.size();
        for (int i = 0; i < 100; ++i)
            visuals.Update(.016);
        Check(renderer.loaded.size() == loads, "Steady frames must reuse registered images.");
        // Editing a manifest does not perform I/O during a frame. Re-selecting
        // another skin and returning explicitly invalidates the snapshot.
        Write(skin / "skin.ini", "[Folders]\nInGame=Play\n[InGame]\nnote=missing.png\n");
        Check(selection.Image("InGame", "note") == skin / "Play/custom.png", "The manifest must be cached.");
        const std::wstring before = selection.CurrentName();
        const auto unknown = selection.Select(L"No Such Skin");
        Check(unknown.has_value() && selection.CurrentName() == before,
              "An unknown skin set returns why it was not selected and the current one stays.");
        std::string error;
        error = selection.Select(L"Default Skin").value_or(std::string{});
        Check(error.empty(), error.c_str());
        visuals.Update(0);
        static_cast<void>(logo.Update(InputState{}, 0));
        static_cast<void>(logo.Update(InputState{}, 0));
        Check(static_cast<bool>(Image(Find(Find(logoRoot, "Options.Rail.General"), "Icon"))),
              "Options rail icons keep their skin image while their colour follows hover and the lit section.");
        Check(Image(start) && Image(start).value != customButton.value && Image(sheet),
              "Returning to the default skin must restore the built-in title and song-select parts.");
        Check(Image(sheet).value != customSheet.value &&
              Image(sheet).value == RequireImageLease(visuals, selection.Image("MusicSelect", "Panels.Sheet")).Get().value &&
              Image(back), "Returning to the default skin must restore the built-in title and song-select parts.");
        Check(Image(back).value != customSheet.value && Image(Find(logoRoot, "YOUMU.LogoBackground")),
              "Returning to the default skin must restore the built-in title and song-select parts.");
        error = selection.Select(L"Test Skin").value_or(std::string{});
        Check(error.empty(), error.c_str());
        Check(selection.Image("InGame", "note") == defaults / "InGame/note.png",
              "Re-selecting must reload edited configuration and use per-element fallback.");
        // 50 skin switches: the skin parts lease the selected skin's images and let the other skin's go, so the live
        // leases and registered images are the same after every pair of switches.
        std::size_t leasesAfterPair{}, imagesAfterPair{};
        for (int round = 0; round < 50; ++round)
        {
            error = selection.Select(round % 2 == 0 ? L"Default Skin" : L"Test Skin").value_or(std::string{});
            Check(error.empty(), error.c_str());
            visuals.Update(0);
            static_cast<void>(logo.Update(InputState{}, 0));
            if (round == 1)
            {
                leasesAfterPair = visuals.LiveLeases();
                imagesAfterPair = visuals.ImageCount();
            }
        }
        Check(leasesAfterPair != 0 && visuals.LiveLeases() == leasesAfterPair,
              "Skin switches keep the number of live skin image leases.");
        Check(visuals.ImageCount() == imagesAfterPair, "Skin switches keep the number of registered images.");
        // The image table changes only at Select, never while a frame asks for an image: an edit on disk shows once
        // the set is selected again, selecting the set in use keeps its table and revision, and each of 200 switches
        // takes the selected set's table.
        {
            Write(skin / "skin.ini", "[Folders]\nInGame=Play\n[InGame]\nnote=custom.png\n");
            const auto edited = skin / "Play/custom.png";
            const auto fallback = defaults / "InGame/note.png";
            Check(selection.Image("InGame", "note") == fallback, "An edit on disk waits for Select.");
            const auto revision = selection.Revision();
            error = selection.Select(L"Test Skin").value_or(std::string{});
            Check(error.empty() && selection.Revision() == revision, "Selecting the set in use keeps its revision.");
            Check(selection.Image("InGame", "note") == fallback, "Selecting the set in use keeps its table.");
            const auto readsBefore = selection.TableReads();
            const auto started = std::chrono::steady_clock::now();
            for (int round = 0; round < 200; ++round)
            {
                const bool toDefault = round % 2 == 0;
                const auto counted = selection.Revision();
                error = selection.Select(toDefault ? L"Default Skin" : L"Test Skin").value_or(std::string{});
                Check(error.empty() && selection.Revision() == counted + 1, "Each switch counts one revision.");
                const auto readsAtSelect = selection.TableReads();
                Check(readsAtSelect == readsBefore + static_cast<std::uint64_t>(round), "Select reads no table.");
                Check(selection.Image("InGame", "note") == (toDefault ? fallback : edited),
                      "Each switch takes the selected set's table.");
                static_cast<void>(selection.StateImage("Logo", "Menu.Button", "Hovered"));
                static_cast<void>(selection.DefaultImageFor(defaults / "InGame/note.png"));
                Check(selection.TableReads() == readsAtSelect + 1, "The first read after Select reads the table once.");
            }
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            std::cout << "Skin table stress: 200 switches " << ms << " ms" << std::endl;
            Write(skin / "skin.ini", "[Folders]\nInGame=Play\n[InGame]\nnote=missing.png\n");
            error = selection.Select(L"Default Skin").value_or(std::string{});
            Check(error.empty(), error.c_str());
            error = selection.Select(L"Test Skin").value_or(std::string{});
            Check(error.empty(), error.c_str());
        }
        // The song select jacket frame switches between two keys on every selection: the node keeps both keys' images
        // leased, so switching reads nothing and leases nothing more.
        Visual2DCanvas jacketCanvas{{1280, 720}};
        auto &jacket = CreateSprite(jacketCanvas.Root(), {0, 0, 100, 100}, {}, "JacketFrame");
        BindSkinImage(jacket, visuals, selection, "MusicSelect", "Detail.JacketEmpty");
        BindSkinImage(jacket, visuals, selection, "MusicSelect", "Detail.Jacket");
        const auto jacketLoads = renderer.loaded.size();
        const auto jacketImages = visuals.ImageCount();
        const auto jacketLeases = visuals.LiveLeases();
        for (int toggle = 0; toggle < 100; ++toggle)
            BindSkinImage(jacket, visuals, selection, "MusicSelect", toggle % 2 == 0 ? "Detail.JacketEmpty" : "Detail.Jacket");
        Check(renderer.loaded.size() == jacketLoads && visuals.ImageCount() == jacketImages &&
                  visuals.LiveLeases() == jacketLeases,
              "Switching the jacket frame's key reads, registers and leases nothing more.");
        // Leaving the test skin ends the leases of its own images. Its manifest was edited above, so it gets its own
        // sheet again and is read anew by selecting it again.
        Write(skin / "skin.ini", "[Folders]\nMusicSelect=Select\n[MusicSelect]\nPanels.Sheet=panel.png\n");
        error = selection.Select(L"Default Skin").value_or(std::string{});
        Check(error.empty(), error.c_str());
        const ImageHandle defaultSheet = Image(sheet);
        error = selection.Select(L"Test Skin").value_or(std::string{});
        Check(error.empty(), error.c_str());
        visuals.Update(0);
        const ImageHandle testSheet = Image(sheet);
        Check(testSheet && testSheet.value != defaultSheet.value && visuals.LeaseCount(testSheet) > 0,
              "The test skin's own sheet is leased while it is shown.");
        error = selection.Select(L"Default Skin").value_or(std::string{});
        Check(error.empty(), error.c_str());
        visuals.Update(0);
        static_cast<void>(logo.Update(InputState{}, 0));
        // A hidden part (the wide-screen sheet extension) skips Update, so it keeps the test skin's image until it is shown.
        auto &extension = Find(musicRoot, "SheetExtension");
        Check(!extension.IsVisible() && visuals.LeaseCount(testSheet) == 1,
              "Only the hidden part still leases the test skin's image.");
        extension.SetVisible(true);
        visuals.Update(0);
        Check(visuals.LeaseCount(testSheet) == 0, "Once every part has refreshed no lease of the test skin's image is left.");
        extension.SetVisible(false);
        music.Shutdown();
        logo.Shutdown();
        Check(visuals.CanvasCount() == 0, "View shutdown must destroy owned skin bindings.");
    }

    // The Default Skin's plain pictures are the colours the game draws when no picture can be read, at the size it
    // draws them: a picture that differs would change the screen.
    void PlainPictureChecks(const fs::path &defaults, const UiTheme &coloured)
    {
        const auto isPlain = [&defaults](const char *const name, const Color color, const Size size) {
            const auto pixels = ReadPixels(defaults / name);
            const auto byte = [](const float part) { return static_cast<BYTE>(std::lround(part * 255)); };
            const std::array<BYTE, 4> wanted{byte(color.blue), byte(color.green), byte(color.red), byte(color.alpha)};
            bool same = true;
            for (std::size_t at = 0; at + 3 < pixels.bytes.size(); at += 4)
                same = same && std::equal(wanted.begin(), wanted.end(), pixels.bytes.begin() + static_cast<std::ptrdiff_t>(at));
            Check(same, (std::string(name) + " is the colour drawn without it.").c_str());
            const bool sized = static_cast<float>(pixels.width) == size.width && static_cast<float>(pixels.height) == size.height;
            Check(sized, (std::string(name) + " has the size it is drawn from.").c_str());
        };
        isPlain("MusicSelect/Background.png", ui_colors::sky::Background, {32, 18});
        isPlain("MusicSelect/PlayOptions.png", {1, 1, 1, 0}, {16, 16});
        // A bar's picture is twice its height, a thumb's twice its size.
        const auto isSlider = [&](const std::string &folder, const SliderStyle &style, const bool thumb) {
            const Size bar{style.railHeight * 4, style.railHeight * 2};
            isPlain((folder + "/Track.png").c_str(), style.rail.states.normal, bar);
            isPlain((folder + "/Fill.png").c_str(), style.fill.states.normal, bar);
            if (thumb)
                isPlain((folder + "/Thumb.png").c_str(), style.knob.states.normal,
                        {style.knobSize.width * 2, style.knobSize.height * 2});
            for (const auto *const part : {&style.rail, &style.fill, &style.knob})
                for (const auto state : {ControlState::Hovered, ControlState::Pressed})
                    Check(part->states.ColorFor(state).alpha == part->states.normal.alpha &&
                              part->states.ColorFor(state).red == part->states.normal.red,
                          "A slider looks the same in every state, so it needs no pictures of its states.");
        };
        isSlider("Options/Slider", coloured.PercentSlider(), true);
        isSlider("Editor/Division", coloured.Editor().division, true);
        isSlider("Editor/Timeline", coloured.Transport().timeline, false); // Its thumb is the sun bar.
    }

    // The control styles take their skin parts: the primary button's slanted shape and the options drawer's slider
    // pictures; without a part they keep their colours. A drawer that lives through the skin change shows the new
    // slider.
    void ThemeChecks(const fs::path &skin, const fs::path &defaults)
    {
        Copy(defaults / "InGame/Progress/Track.png", skin / "Opt/track.png");
        Copy(defaults / "InGame/Progress/Track.png", skin / "Opt/fill.png");
        Copy(defaults / "InGame/Progress/Track.png", skin / "Opt/fill-off.png");
        Copy(defaults / "Editor/Timeline/Thumb.png", skin / "Opt/thumb.png");
        Write(skin / "Com/broken.png", "not a picture");
        Write(skin / "skin.ini", "[Folders]\nOptions=Opt\nCommon=Com\nInGame=Com\n[Options]\nSlider.Track=track.png\n"
                                 "Slider.Fill=fill.png\nSlider.Fill.Disabled=fill-off.png\nSlider.Thumb=thumb.png\n"
                                 "[Common]\nButtons.Slant=broken.png\n[InGame]\nKeyButtonLeftDon=broken.png\n");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection selection{assets};
        selection.Initialize(L"Default Skin");
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<UiTheme>(fonts); // On the heap: the test's stack is near its limit.
        UiTheme &theme = *themeOwner;
        Check(!theme.PrimaryButton().frame.states.normalImage && theme.Revision() == 0,
              "Without a skin the primary button is a coloured box.");
        // Off, a brand button is a pale brand plate whose white caption still reads: not grey on grey. With the skin's
        // shape the same colours tint the picture.
        const auto checkOffButtons = [&theme] {
            const Color panel = ColorOver(ui_colors::theme::NoticePlate, ui_colors::White);
            for (const ButtonStyle *style : {&theme.PrimaryButton(), &theme.Editor().save})
            {
                const Color plate = ColorOver(style->frame.states.ColorFor(ControlState::Disabled), panel);
                Check(ColorContrast(plate, ColorOver(style->disabledText, plate)) >= 2,
                      "The caption of a brand button that is off stands out from its plate.");
                Check(plate.blue > plate.red && ColorContrast(plate, panel) > 1.5F,
                      "A brand button that is off is still a brand plate on its panel.");
                Check(ColorContrast(plate, ColorOver(style->frame.states.normal, panel)) > 2,
                      "A brand button that is off does not look like one that is on.");
            }
        };
        checkOffButtons();
        PlainPictureChecks(defaults, theme);
        // On the menu's dark plate a key and a disabled item are light; a disabled tab is the faint caption.
        const auto &menu = theme.ContextMenu().list;
        Check(menu.detail.color.red == 1.0F && menu.detail.color.alpha < 1.0F && menu.disabledItem.red == 1.0F,
              "The context menu's keys and disabled items are drawn light on its dark plate.");
        Check(menu.detail.size == menu.item.size && menu.disabledItem.alpha < menu.detail.color.alpha,
              "A key is as large as its item; a disabled item is fainter than a key.");
        Check(theme.FormTabs().disabledText.alpha < 1.0F && theme.FormTabs().disabledText.blue != 0.0F,
              "A disabled tab takes the theme's faint caption.");
        theme.Refresh(selection, visuals);
        const auto &frame = theme.PrimaryButton().frame;
        // The test renderer reports 96x96 for every image: the slanted ends are 3/8 of its height.
        const bool ends = frame.slices.left == 36.0F && frame.slices.right == 36.0F;
        Check(frame.states.normalImage && ends && frame.slices.source.height == 96.0F,
              "The default skin gives the primary button its slanted shape in slices.");
        Check(theme.Revision() == 1, "A refresh counts the theme's revision.");
        Check(frame.states.normal.alpha == 1.0F && frame.states.hovered.red != frame.states.normal.red,
              "The white shape is tinted by the button's own colours in each state.");
        const ImageHandle defaultTrack = theme.PercentSlider().rail.states.normalImage;
        Check(static_cast<bool>(defaultTrack), "The default skin gives the drawer's sliders their pictures.");
        const ImageHandle defaultShape = frame.states.normalImage;
        Check(frame.ImageFor(ControlState::Disabled).value == defaultShape.value,
              "The off button keeps the slanted shape.");
        checkOffButtons();

        // A drawer made before the skin change.
        Visual2DCanvas canvas;
        AudioSystem audio;
        TextCatalog texts{assets};
        OptionSettings options(skin / "unused.ini", assets);
        const auto panelOwner = std::make_unique<OptionsPanel>(canvas, audio, texts, options, selection, theme, nullptr,
                                                               &visuals);
        auto &panel = *panelOwner;
        const auto railOf = [&canvas]() -> const Visual2DNode * {
            const Visual2DNode *found = nullptr;
            for (std::vector<const Visual2DNode *> stack{&canvas.Root()}; !stack.empty() && found == nullptr;)
            {
                const Visual2DNode *node = stack.back();
                stack.pop_back();
                if (node->Name() == "Slider.Rail")
                    found = node;
                for (const auto &child : node->Children())
                    stack.push_back(child.get());
            }
            return found;
        };
        panel.Update(0);
        const auto shows = [&railOf](const ImageHandle image) {
            const auto *const rail = railOf();
            return rail != nullptr && rail->GetComponent<SpriteVisualComponent>()->Style().normalImage.value == image.value;
        };
        Check(shows(defaultTrack), "The drawer's sliders start with the default skin's pictures.");

        std::string error;
        error = selection.Select(L"Theme Skin").value_or(std::string{});
        Check(error.empty(), error.c_str());
        theme.Refresh(selection, visuals);
        const auto &slider = theme.PercentSlider();
        Check(slider.rail.states.normalImage && slider.rail.slices.left == 48.0F && slider.knobSize.width == 48.0F,
              "A skin's slider pictures are drawn in slices (the track) and at half their size (the thumb).");
        Check(slider.rail.states.normal.red == 1.0F && slider.rail.states.disabled.alpha < 1.0F,
              "A skin's slider pictures show as authored and fade while disabled.");
        Check(slider.fill.states.disabledImage && slider.fill.states.disabled.alpha == 1.0F,
              "A part with its own disabled picture shows it as drawn, without the fade.");
        Check(theme.PrimaryButton().frame.states.normalImage.value == defaultShape.value &&
                  theme.PrimaryButton().frame.slices.left == 36.0F,
              "A button shape that does not decode falls back to the default skin's picture.");
        panel.Update(0);
        Check(slider.rail.states.normalImage.value != defaultTrack.value && shows(slider.rail.states.normalImage),
              "A drawer living through the skin change shows the new slider at once.");

        // Short stress: fifty skin changes register no new images after the first of each skin.
        const auto loaded = renderer.loaded.size();
        for (int round = 0; round < 50; ++round)
        {
            error = selection.Select(round % 2 == 0 ? L"Default Skin" : L"Theme Skin").value_or(std::string{});
            Check(error.empty(), error.c_str());
            theme.Refresh(selection, visuals);
            panel.Update(0);
        }
        Check(renderer.loaded.size() == loaded && theme.Revision() == 52,
              "Skin changes reuse the registered parts and count the theme's revision.");

        // A key face that does not decode in the selected skin: the options drawer's key overlay shows the Default
        // Skin's face instead of failing (no play screen's fallback alias is needed for it).
        const auto brokenFace = selection.Image("InGame", "KeyButtonLeftDon");
        Check(brokenFace.filename() == L"broken.png", "The theme skin's key face is the broken file.");
        Visual2DCanvas faceCanvas;
        try
        {
            const auto facesOwner = std::make_unique<OptionsPanel>(faceCanvas, audio, texts, options, selection, theme,
                                                                   nullptr, &visuals);
            // A lease of the default face finds the image the panel leased for the broken one.
            const ImageLease defaultFace = RequireImageLease(visuals, selection.DefaultImageFor(brokenFace));
            bool shown = false;
            for (std::vector<const Visual2DNode *> stack{&faceCanvas.Root()}; !stack.empty() && !shown;)
            {
                const Visual2DNode *node = stack.back();
                stack.pop_back();
                const auto *sprite = node->GetComponent<SpriteVisualComponent>();
                shown = sprite != nullptr && sprite->Style().normalImage.value == defaultFace.Get().value;
                for (const auto &child : node->Children())
                    stack.push_back(child.get());
            }
            Check(shown, "A key face that does not decode shows the Default Skin's face.");
        }
        catch (const std::exception &failure)
        {
            std::cerr << failure.what() << '\n';
            Check(false, "A key face that does not decode must not stop the options drawer.");
        }
    }
    // A list that makes its rows again and again takes the image of an unchanged path once: a path that decodes
    // neither in the skin nor in the Default Skin is not read again for every row.
    void CacheChecks(const fs::path &skin, const fs::path &defaults)
    {
        Write(skin / "Common/broken.png", "not a picture");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection selection{assets};
        selection.Initialize(L"Default Skin");
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        {
            SkinImageCache cache;
            const fs::path broken = skin / "Common/broken.png";
            cache.Refresh(visuals, selection, broken);
            const std::size_t triedOnce = renderer.attempts;
            for (int row = 0; row < 100; ++row)
                cache.Refresh(visuals, selection, broken);
            Check(triedOnce > 0 && !cache.Image() && renderer.attempts == triedOnce,
                  "A path that does not decode stays empty and is not read again while it is the path asked for.");
            const fs::path good = defaults / "InGame/Progress/Track.png";
            cache.Refresh(visuals, selection, good);
            const auto image = cache.Image();
            for (int row = 0; row < 100; ++row)
                cache.Refresh(visuals, selection, good);
            Check(image && cache.Image().value == image.value, "Another path keeps its image while it is asked for.");
            Check(renderer.loaded.size() == 1 && visuals.LeaseCount(image) == 1,
                  "Another path is read once and held by one lease.");
            cache.Refresh(visuals, selection, broken);
            Check(!cache.Image() && visuals.LeaseCount(image) == 0 && renderer.attempts > triedOnce + 1,
                  "Going back to the broken path tries it again and ends the previous image.");
            cache.Reset();
            cache.Refresh(visuals, selection, good);
            Check(static_cast<bool>(cache.Image()) && visuals.LiveLeases() == 1, "After Reset the path is leased again.");
        }
        Check(visuals.LiveLeases() == 0, "The cache's end ends its image.");
        visuals.Shutdown();
    }
    std::string ReadBytes(const fs::path &file)
    {
        std::ifstream in(file, std::ios::binary);
        std::ostringstream bytes;
        bytes << in.rdbuf();
        return bytes.str();
    }

    // Every element of the Default Skin has a place in the tree, and no place holds both elements and other places.
    void TreeChecks(const fs::path &defaults)
    {
        const auto images = LoadSkinImages(defaults, defaults);
        Check(images.diagnostics.empty(), "The Default Skin's skin.ini has no line the game cannot use.");
        const std::set<std::string_view> tops{"Title",  "MusicSelect", "Loading", "Result", "Options",
                                              "Editor", "Common",      "Play",    "Taiko"};
        std::set<std::string> leaves;
        for (const auto &[element, file] : images.paths)
        {
            const auto place = skin_tree::PlaceOf(element);
            const auto known = tops.contains(place.substr(0, place.find('.'))) && place.find('.') != place.npos;
            Check(known, ("No place in the skin tree: " + element).c_str());
            leaves.insert(place);
            // The Default Skin answers for every element, so a new element comes with its default picture.
            Check(fs::is_regular_file(file), ("The Default Skin has no file for " + element).c_str());
        }
        for (const auto &leaf : leaves)
            for (auto above = skin_tree::Above(leaf); !above.empty(); above = skin_tree::Above(above))
                Check(!leaves.contains(std::string(above)), ("A leaf with places below it: " + std::string(above)).c_str());
        const auto isPlace = [](const std::string_view element, const std::string_view place) {
            return skin_tree::PlaceOf(element) == place;
        };
        Check(isPlace("Taiko.noteoverlay", skin_tree::PlaceOf("Taiko.note")) &&
                  isPlace("Taiko.LNTailOverlay", skin_tree::PlaceOf("Taiko.LNBody")) &&
                  isPlace("Taiko.Judgements.Recovery.MAX", "Taiko.Judgements.MAX"),
              "A note and its overlay, a long note's parts and both forms of a word share a leaf.");
        Check(isPlace("MusicSelect.Go.Disabled", "MusicSelect.Go") && isPlace("MusicSelect.GoError", "MusicSelect.GoError") &&
                  isPlace("HitSounds.Taiko.Don", "Taiko.HitSounds.Don"),
              "A state belongs to its picture, and a mode's hit sound to the mode.");
        Check(skin_tree::ElementOf("InGame", "Highlight.Glow") == "Taiko.Highlight.Glow" &&
                  skin_tree::ElementOf("Taiko", "note") == skin_tree::ElementOf("InGame", "note") &&
                  skin_tree::ElementOf("InGame", "Hud.HpGauge.Frame") == "InGame.Hud.HpGauge.Frame",
              "A Taiko key under its former section is the same element.");
        Check(skin_tree::Above("Taiko.Circle.Highlight") == "Taiko.Circle" && skin_tree::Above("MusicSelect") == "Menus",
              "The place above is the name without its last part, or the table's.");
        Check(skin_tree::Above("Taiko") == skin_tree::Whole && skin_tree::Above(skin_tree::Whole).empty(),
              "The whole skin is above all.");
        Check(skin_tree::IsWithin("Title.Menu.Button", "Menus") && !skin_tree::IsWithin("Taiko.Circle", "Play") &&
                  !skin_tree::IsWithin("Taiko.CircleX", "Taiko.Circle"),
              "A place is below the ones above it and below no other.");
        std::cout << "Skin tree: " << images.paths.size() << " elements in " << leaves.size() << " leaves\n";
    }

    // Asset/Skins/skin.ini: what a change writes, and what of a hand-edited file stays.
    void ChoiceFileChecks(const fs::path &file)
    {
        const auto change = [](SkinChoiceFile &choices, const std::vector<SkinChoiceChange> &changes) {
            const auto problem = choices.Change(changes);
            Check(!problem, problem ? problem->c_str() : "");
        };
        SkinChoiceFile choices{file};
        Check(!choices.Load() && choices.Choices().empty(), "No file is no choice.");
        change(choices, {{"Taiko", std::nullopt}});
        Check(!fs::exists(file), "Following the place above without a file writes none.");
        change(choices, {{"All", L"White"}, {"Taiko.Circle", L"네온 Skin"}});
        Check(ReadBytes(file) == "[Skin]\r\nAll=White\r\nTaiko.Circle=네온 Skin\r\n" &&
                  choices.Choices().at("Taiko.Circle") == L"네온 Skin",
              "The first choices make the file.");

        // A file written by hand: a byte-order mark, comments, an unknown section, a place given twice, plain line ends.
        const std::string head = "\xEF\xBB\xBF; mine\n[Other]\nAll=NotAChoice\n\n[Skin]\n  # whole\n";
        Write(file, head + "All = White  \nnot a line\nTaiko=Neon\nTaiko=Arcade\nMusicSelect=a/b\nResult=\n\n; the end");
        Check(!choices.Load() && choices.Choices() == SkinChoices{{"All", L"White"}, {"Taiko", L"Neon"}},
              "The first usable line of a place counts; other sections do not.");
        Check(choices.Diagnostics().size() == 2, "A name that is no folder and a second line are told.");
        change(choices, {{"All", L"Arcade"}, {"Taiko", std::nullopt}, {"Taiko.Keys", L"Neon"}});
        Check(ReadBytes(file) == head + "All = Arcade\nnot a line\nMusicSelect=a/b\nResult=\nTaiko.Keys=Neon\n\n; the end",
              "A change keeps every other line, the comments and the file's line ends.");
        Check(choices.Choices() == SkinChoices{{"All", L"Arcade"}, {"Taiko.Keys", L"Neon"}},
              "A place that follows again has no line left, also not its second one.");

        // An edit by hand between two changes stays and counts.
        Write(file, "[Skin]\r\nAll=White\r\nResult=Neon");
        change(choices, {{"All", L"Neon"}, {"Title", L"White"}});
        Check(ReadBytes(file) == "[Skin]\r\nAll=Neon\r\nResult=Neon\r\nTitle=White\r\n" &&
                  choices.Choices().contains("Result"),
              "A change starts from the file as it is now.");
        Write(file, "; only a note");
        change(choices, {{"All", L"Neon"}});
        Check(ReadBytes(file) == "; only a note\r\n\r\n[Skin]\r\nAll=Neon\r\n", "A file without the section gets one.");

        // A file the game cannot read is never written.
        for (const std::string &bytes : {std::string("[Skin]\nAll=\xFF\n"), std::string("[\0S\0k\0", 6)})
        {
            Write(file, bytes);
            const std::vector<SkinChoiceChange> one{{"All", L"White"}};
            Check(choices.Load().has_value() && choices.Choices().empty(), "A file that is not UTF-8 gives no choice.");
            Check(choices.Change(one).has_value() && ReadBytes(file) == bytes, "A file that is not UTF-8 stays as it is.");
        }
        Write(file, "[Skin]\nAll=White\n");
        Check(!choices.Load(), "The file reads again.");
        fs::permissions(file, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                        fs::perm_options::remove);
        const std::vector<SkinChoiceChange> refused{{"All", L"Neon"}};
        Check(choices.Change(refused).has_value() && choices.Choices().at("All") == L"White",
              "A file that cannot be replaced keeps the choices.");
        fs::permissions(file, fs::perms::owner_write, fs::perm_options::add);
        const std::vector<SkinChoiceChange> path{{"All", L"..\\Neon"}};
        Check(choices.Change(path).has_value() && ReadBytes(file) == "[Skin]\nAll=White\n", "A path is not a skin.");
    }

    // Skins mixed by place: the chosen place's skin, then the ones above it, then the Default Skin.
    void MixChecks(const fs::path &skins, const fs::path &defaults)
    {
        const auto white = skins / "Mix White", neon = skins / "Mix Neon", arcade = skins / "Mix Arcade";
        for (const auto *name : {"note.png", "noteoverlay.png", "bignote.png", "JudgementCircle.png",
                                 "Highlight/Glow.png", "Highlight/Ring.png", "Hud/ScorePanel.png"})
            Write(white / "InGame" / name, "white");
        for (const auto *name : {"note.png", "Highlight/Ring.png"})
            Write(neon / "InGame" / name, "neon");
        for (const auto *name : {"Back.png", "Sky.png", "Go.png"})
            Write(arcade / "MusicSelect" / name, "arcade");
        Write(arcade / "skin.ini", "[MusicSelect]\nBackground=Sky.png\n");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection selection{assets};
        selection.Initialize();
        const auto choose = [&selection](const std::vector<SkinChoiceChange> &changes) {
            const auto problem = selection.Choose(changes);
            Check(!problem, problem ? problem->c_str() : "");
        };
        const auto shows = [&selection](const std::string_view scene, const std::string_view key, const fs::path &file) {
            return selection.Image(scene, key) == file.lexically_normal();
        };

        // One skin alone: what it has, else the default, as before the tree.
        choose({{"All", L"Mix White"}});
        for (const auto &[element, file] : LoadSkinImages(white, defaults).paths)
        {
            const auto dot = element.find('.');
            Check(selection.Image(element.substr(0, dot), element.substr(dot + 1)) == file,
                  ("One skin for everything shows its own table: " + element).c_str());
        }

        choose({{"Taiko", L"Mix Neon"}, {"MusicSelect", L"Mix Arcade"}});
        Check(shows("InGame", "note", neon / "InGame/note.png"), "A place takes the skin chosen above it.");
        Check(shows("InGame", "noteoverlay", defaults / "InGame/noteoverlay.png"),
              "The overlay comes with its note: never from another skin than the note's or the default.");
        Check(shows("InGame", "bignote", white / "InGame/bignote.png"), "A leaf the skin lacks comes from the place above.");
        Check(shows("InGame", "LNBody", defaults / "InGame/LNBody.png"), "A leaf no chosen skin has is the default's.");
        Check(shows("InGame", "Highlight.Glow", white / "InGame/Highlight/Glow.png") &&
                  shows("InGame", "Highlight.Ring", neon / "InGame/Highlight/Ring.png"),
              "Leaves are looked for one by one.");
        Check(shows("InGame", "Hud.ScorePanel", white / "InGame/Hud/ScorePanel.png"), "Taiko's skin leaves Play alone.");
        Check(shows("MusicSelect", "Background", arcade / "MusicSelect/Sky.png"), "A key only the skin's ini gives.");

        // The whole skin changes; the places with their own keep it.
        Check(!selection.Select(L"Default Skin"), "The whole skin can be chosen.");
        Check(selection.CurrentName() == L"Default Skin" && shows("InGame", "note", neon / "InGame/note.png") &&
                  shows("InGame", "bignote", defaults / "InGame/bignote.png"),
              "Another whole skin keeps the places chosen apart.");

        // The Default Skin chosen for a place ends the search there.
        choose({{"All", L"Mix Arcade"}, {"MusicSelect", L"Default Skin"}, {"Taiko", std::nullopt}});
        Check(shows("MusicSelect", "Background", defaults / "MusicSelect/Background.png") &&
                  shows("MusicSelect", "Back", defaults / "MusicSelect/Back.png"),
              "The Default Skin for a place is the Default Skin there.");
        // A state never comes from another skin than its picture: the skin's own GO has no pressed picture.
        choose({{"MusicSelect", std::nullopt}});
        Check(shows("MusicSelect", "Go", arcade / "MusicSelect/Go.png") &&
                  selection.StateImage("MusicSelect", "Go", "Pressed").empty(),
              "A state is not borrowed from the default.");

        // The skin in use for a place is the nearest one chosen above it, also between a group and its elements.
        choose({{"All", L"Mix White"}, {"Taiko", L"Mix Arcade"}, {"Taiko.Circle.Highlight", L"Mix Neon"}});
        const auto uses = [&selection](const std::string_view place, const std::wstring_view skin, const bool own) {
            const auto chosen = selection.ChosenFor(place);
            return selection.InUseFor(place) == skin && chosen.has_value() == own && chosen.value_or(std::wstring(skin)) == skin;
        };
        Check(uses("All", L"Mix White", true) && uses("Play.Hud", L"Mix White", false), "The whole skin is used where none is chosen.");
        Check(uses("Taiko", L"Mix Arcade", true) && uses("Taiko.Circle", L"Mix Arcade", false), "A place follows the one above.");
        Check(uses("Taiko.Circle.Highlight.Glow", L"Mix Neon", false), "The nearest choice above counts.");
        choose({{"Taiko.Circle.Highlight", std::nullopt}});
        Check(uses("Taiko.Circle.Highlight.Glow", L"Mix Arcade", false), "Without it the next one above counts.");
        choose({{"Taiko", std::nullopt}});
        Check(uses("Taiko.Circle.Highlight.Glow", L"Mix White", false), "And last the whole skin.");
        Check(SkinSetSelection(assets).InUseFor("Taiko") == L"Default Skin", "Before the choices are read it is the Default Skin.");

        // What a candidate would show, without choosing it; a choice below the place does not count.
        choose({{"All", L"Mix White"}, {"Taiko.Circle", L"Mix Neon"}});
        const auto revision = selection.Revision();
        const auto candidate = [&](const std::string_view place, const std::optional<std::wstring> &skin,
                                   const std::string_view element) {
            return selection.CandidateImage(place, skin, element);
        };
        Check(candidate("Taiko", L"Mix Neon", "Taiko.note") == neon / "InGame/note.png" &&
                  candidate("Taiko", L"Mix Neon", "Taiko.bignote") == white / "InGame/bignote.png" &&
                  candidate("Taiko", L"Default Skin", "Taiko.note") == defaults / "InGame/note.png",
              "A candidate shows its own files, then the ones of the places above.");
        Check(candidate("Taiko", std::nullopt, "Taiko.Highlight.Ring") == white / "InGame/Highlight/Ring.png" &&
                  candidate("Taiko.Circle", std::nullopt, "Taiko.Highlight.Ring") == white / "InGame/Highlight/Ring.png",
              "Following the place above shows that place's skin.");
        Check(selection.Revision() == revision && shows("InGame", "Highlight.Ring", neon / "InGame/Highlight/Ring.png"),
              "Asking for a candidate changes nothing.");
        // A picture of any skin asked for falls back to the default one of the same element.
        Check(selection.DefaultImageFor(neon / "InGame/note.png") == defaults / "InGame/note.png",
              "A candidate that does not decode has its default.");

        // A skin that is gone is not used and its line stays; a missing folder cannot be chosen.
        fs::rename(neon, skins / "Mix Moved");
        selection.Initialize();
        Check(!selection.Choices().contains("Taiko.Circle") &&
                  shows("InGame", "Highlight.Ring", white / "InGame/Highlight/Ring.png"),
              "A place whose skin is gone follows the one above.");
        const std::vector<SkinChoiceChange> gone{{"Taiko", L"Mix Neon"}};
        Check(selection.Choose(gone).has_value() && ReadBytes(skins / "skin.ini").find("Taiko.Circle=Mix Neon") != std::string::npos,
              "A missing skin cannot be chosen, and its older choice stays in the file.");
        fs::rename(skins / "Mix Moved", neon);
        selection.Initialize();
        Check(selection.Choices().contains("Taiko.Circle"), "The choice counts again once the folder is back.");

        // Stress: many skins, every place chosen in turn, and all of them asked for as candidates.
        constexpr int SkinCount = 200;
        for (int index = 0; index < SkinCount; ++index)
            Write(skins / ("Many " + std::to_string(index)) / "InGame/note.png", "many");
        const auto start = std::chrono::steady_clock::now();
        for (int index = 0; index < SkinCount; ++index)
        {
            const auto name = L"Many " + std::to_wstring(index);
            Check(candidate("Taiko", name, "Taiko.note") == skins / name / "InGame/note.png", "Each candidate has its own.");
        }
        const std::chrono::duration<double, std::milli> candidates = std::chrono::steady_clock::now() - start;
        const auto begin = std::chrono::steady_clock::now();
        for (int index = 0; index < SkinCount; ++index)
        {
            const auto name = L"Many " + std::to_wstring(index);
            choose({{"Taiko.Notes", name}});
            Check(shows("InGame", "note", skins / name / "InGame/note.png"), "Each choice is used at once.");
        }
        const std::chrono::duration<double, std::milli> choices = std::chrono::steady_clock::now() - begin;
        std::cout << "perf: " << SkinCount << " candidate skins " << candidates.count() << " ms, " << SkinCount
                  << " choices " << choices.count() << " ms\n";
        for (int index = 0; index < SkinCount; ++index)
            fs::remove_all(skins / ("Many " + std::to_string(index)));
    }

    // The name a former version saved in Option.ini moves into the file once, and only where the file has none.
    void SavedNameChecks(const fs::path &skins)
    {
        const auto file = skins / "skin.ini";
        const BuiltInAssets assets = InstallTestAssets();
        const auto start = [&](const std::string_view bytes, const std::wstring &saved, const std::wstring_view used,
                               const bool moves) {
            fs::remove(file);
            if (!bytes.empty())
                Write(file, bytes);
            SkinSetSelection selection{assets};
            selection.Initialize(saved);
            Check(selection.CurrentName() == used, "The skin at start.");
            Check(selection.KeepSavedName().has_value() != moves, "Whether Option.ini may forget the name.");
            return fs::exists(file) ? ReadBytes(file) : std::string{};
        };
        Check(start({}, L"Mix White", L"Mix White", true) == "[Skin]\r\nAll=Mix White\r\n", "The saved name moves.");
        Check(start({}, L"Default Skin", L"Default Skin", true).empty(), "The default needs no file.");
        Check(start({}, L"Mix Gone", L"Default Skin", true) == "[Skin]\r\nAll=Mix Gone\r\n",
              "A skin that is away for now keeps its place.");
        const std::string chosen = "[Skin]\nAll=Mix Neon\n", part = "[Skin]\nTaiko=Mix Neon\n", broken = "[Skin]\nAll=\xFF\n";
        Check(start(chosen, L"Mix White", L"Mix Neon", true) == chosen, "The file's own whole skin wins.");
        Check(start(part, L"Mix White", L"Mix White", true) == part + "All=Mix White\n", "A file of places gets the whole one.");
        Check(start(broken, L"Mix White", L"Mix White", false) == broken,
              "A file that cannot be read stays, the saved name is used and Option.ini keeps it.");
    }

    // The files a skin gives by their usual names, without a skin.ini: the chosen skin's own file, the default skin's for
    // a file it lacks, and the other skin's again after another skin is chosen and back. The editor asks for its tool
    // pictures each frame: timed and printed.
    void FileNameChecks(const fs::path &skins, const fs::path &defaults)
    {
        const auto skin = skins / "Resolve Skin";
        Write(skin / "Editor/ToolDraw.png", "own picture");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection selection{assets};
        selection.Initialize(L"Resolve Skin");
        const auto draw = [&selection] { return selection.Image("Editor", "Tool.Draw"); };
        const auto marquee = [&selection] { return selection.Image("Editor", "Tool.Marquee"); };
        const auto own = skin / "Editor/ToolDraw.png", later = skin / "Editor/ToolMarquee.png";
        const auto defaultDraw = defaults / "Editor/ToolDraw.png", defaultMarquee = defaults / "Editor/ToolMarquee.png";
        Check(draw() == own, "A skin's own file is its path.");
        Check(fs::equivalent(marquee(), defaultMarquee), "A file the skin lacks is the default's.");
        // A file put into the chosen skin's folder later shows once the skin is chosen again.
        Write(later, "own picture");
        Check(fs::equivalent(marquee(), defaultMarquee), "The chosen skin's paths stay as found.");
        Check(!selection.Select(L"Default Skin") && !selection.Select(L"Resolve Skin"), "Both skins can be chosen.");
        Check(marquee() == later, "Choosing the skin again finds its new file.");
        std::filesystem::remove(later);
        Check(!selection.Select(L"Default Skin") && !selection.Select(L"Resolve Skin"), "Both skins can be chosen.");
        for (int round = 0; round < 50; ++round)
        {
            Check(!selection.Select(round % 2 == 0 ? L"Default Skin" : L"Resolve Skin"), "Both skins can be chosen.");
            Check(round % 2 != 0 ? draw() == own : fs::equivalent(draw(), defaultDraw),
                  "Another skin's choice gives that skin's paths.");
        }
        constexpr int Reads = 20'000;
        const auto begin = std::chrono::steady_clock::now();
        for (int read = 0; read < Reads; ++read)
            Check(!(read % 2 == 0 ? draw() : marquee()).empty(), "Every read gives a path.");
        const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;
        std::cout << "perf: " << Reads << " skin path reads: " << spent.count() << " ms\n";
    }

    // Sounds of the skin tree: the failure sound and the metronome have keys like the hit sounds, a skin that only has
    // the usual file names keeps them, and a place's sound comes from the skin chosen for it.
    void SoundPlaceChecks(const fs::path &skins, const fs::path &defaults)
    {
        const auto beats = skins / "Beat Sounds", hits = skins / "Hit Sounds";
        const auto kat = defaults / "HitSounds/TaikoMode/kat.wav";
        Copy(kat, beats / "Editor/MetronomeBeat.wav");
        Copy(kat, beats / "InGame/Sounds/Fail.wav");
        Copy(kat, beats / "HitSounds/TaikoMode/don.wav");
        Copy(kat, hits / "HitSounds/TaikoMode/pop.wav");
        Copy(kat, hits / "Own/end.wav");
        Write(hits / "Own/broken.wav", "not a sound");
        Write(hits / "skin.ini", "[Folders]\nInGame=Own\nEditor=Own\n[InGame]\nFail.Sound=end.wav\n"
                                 "[Editor]\nMetronome.Beat=broken.wav\n");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection selection{assets};
        selection.Initialize(L"Beat Sounds");
        const auto sounds = [&selection](const std::string_view section, const std::string_view key, const fs::path &file) {
            return selection.Sound(section, key) == file.lexically_normal();
        };
        Check(sounds("InGame", "Fail.Sound", beats / "InGame/Sounds/Fail.wav") &&
                  sounds("Editor", "Metronome.Beat", beats / "Editor/MetronomeBeat.wav"),
              "The usual file names count without a skin.ini.");
        Check(sounds("Editor", "Metronome.Accent", defaults / "Editor/MetronomeAccent.wav"), "A missing sound is the default's.");
        const std::vector<SkinChoiceChange> mixed{
            {"Taiko.HitSounds.Pop", L"Hit Sounds"}, {"Play.Fail", L"Hit Sounds"}, {"Editor", L"Hit Sounds"}};
        Check(!selection.Choose(mixed), "The sounds' places can be chosen.");
        Check(sounds("HitSounds", "Taiko.BalloonPop", hits / "HitSounds/TaikoMode/pop.wav") &&
                  sounds("HitSounds", "Taiko.Don", beats / "HitSounds/TaikoMode/don.wav"),
              "One hit sound can come from another skin.");
        Check(sounds("InGame", "Fail.Sound", hits / "Own/end.wav"), "The failure sound follows its key and its place.");
        Check(sounds("Editor", "Metronome.Beat", defaults / "Editor/MetronomeBeat.wav"),
              "A sound that does not decode takes the default's.");
    }

    // skin.ini [HitSounds] (Assets.md): a mode's hit sounds by key, with the rules of the pictures for a missing or wrong
    // entry, and the Default Skin's sound for a file that does not decode.
    void HitSoundChecks(const fs::path &repo, const fs::path &skins, const fs::path &defaults)
    {
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection selection{assets};
        const auto shipped = defaults / "HitSounds/TaikoMode";
        constexpr std::array<std::pair<std::string_view, const wchar_t *>, 5> Sounds{
            {{"Taiko.Don", L"don.wav"},
             {"Taiko.Kat", L"kat.wav"},
             {"Taiko.BigDon", L"bigdon.wav"},
             {"Taiko.BigKat", L"bigkat.wav"},
             {"Taiko.BalloonPop", L"pop.wav"}}};
        const auto same = [](const fs::path &left, const fs::path &right)
        {
            std::error_code error;
            return fs::equivalent(left, right, error);
        };
        const auto isDefault = [&](const std::string_view key)
        {
            const auto found = std::ranges::find(Sounds, key, &std::pair<std::string_view, const wchar_t *>::first);
            return same(selection.Sound("HitSounds", key), shipped / found->second);
        };
        selection.Initialize(L"Default Skin");
        for (const auto &[key, file] : Sounds)
            Check(isDefault(key), "The Default Skin names every Taiko hit sound.");
        for (const ModePresentation *mode : ModePresentations())
            for (const ModeHitSoundFile &sound : mode->hitSounds)
                Check(fs::is_regular_file(selection.Sound("HitSounds", sound.skinSound)),
                      "Every hit sound a mode registers has a key and a file in the Default Skin.");

        // A skin without the section: a file at the usual place is used, the rest are the default's.
        const auto plain = skins / "Plain Sounds";
        Copy(shipped / "don.wav", plain / "HitSounds/TaikoMode/pop.wav");
        selection.Initialize(L"Plain Sounds");
        Check(selection.Sound("HitSounds", "Taiko.BalloonPop") == plain / "HitSounds/TaikoMode/pop.wav",
              "A skin with no [HitSounds] section keeps its file at the usual place.");
        Check(isDefault("Taiko.Don") && isDefault("Taiko.BigKat"), "Sounds the skin lacks are the default's.");

        // Keys name other files, another folder and another format. A missing file, a file that does not decode, a path
        // out of the skin and an empty entry each take the default's sound; of two entries of a key the first counts.
        const auto custom = skins / "Sound Skin";
        const auto own = custom / L"내 소리";
        Copy(shipped / "kat.wav", own / L"풍선 소리.wav");
        Copy(repo / "Tests/Rhythm/Fixtures/Audio/OppositePhase.ogg", own / "don.ogg");
        Copy(shipped / "kat.wav", custom / "outside.wav");
        Write(own / "broken.wav", "not a sound");
        Write(own / "empty.wav", "");
        Write(custom / "skin.ini",
              "[Folders]\nHitSounds=내 소리\n[HitSounds]\nTaiko.Don=don.ogg\nTaiko.Kat=broken.wav\n"
              "Taiko.BigDon=missing.wav\nTaiko.BigKat=../outside.wav\nTaiko.BalloonPop=\"풍선 소리.wav\"\n"
              "Taiko.BalloonPop=don.ogg\n");
        selection.Initialize(L"Sound Skin");
        Check(selection.Sound("HitSounds", "Taiko.Don") == own / "don.ogg", "A key names a file of another name and format.");
        Check(selection.Sound("HitSounds", "Taiko.BalloonPop") == own / L"풍선 소리.wav",
              "The balloon's sound follows its key, a quoted name with spaces, and the first of two entries.");
        Check(isDefault("Taiko.Kat"), "A file that does not decode takes the default's sound.");
        Check(isDefault("Taiko.BigDon"), "A missing file takes the default's sound.");
        Check(isDefault("Taiko.BigKat"), "A path out of the folder takes the default's sound.");
        Write(custom / "skin.ini", "[HitSounds]\nTaiko.Don=C:\\Windows\\Media\\ding.wav\nTaiko.Kat=\n"
                                   "Taiko.BigDon=\\rooted.wav\n");
        Copy(shipped / "don.wav", custom / "HitSounds/TaikoMode/kat.wav");
        Check(!selection.Select(L"Default Skin") && !selection.Select(L"Sound Skin"), "Both skins can be chosen.");
        Check(isDefault("Taiko.Don") && isDefault("Taiko.BigDon"), "Absolute and rooted paths are refused.");
        Check(selection.Sound("HitSounds", "Taiko.Kat") == custom / "HitSounds/TaikoMode/kat.wav",
              "An empty entry is like no entry.");
        Write(own / "empty.wav", "");
        Write(custom / "skin.ini", "[Folders]\nHitSounds=내 소리\n[HitSounds]\nTaiko.Don=empty.wav\n");
        Check(selection.Sound("HitSounds", "Taiko.Kat") == custom / "HitSounds/TaikoMode/kat.wav",
              "An edit on disk waits for the skin to be chosen again.");
        Check(!selection.Select(L"Default Skin") && !selection.Select(L"Sound Skin"), "Both skins can be chosen.");
        Check(isDefault("Taiko.Don"), "A file without any sound in it takes the default's.");
        // Only the folder changed: the usual names are looked for in it.
        Copy(shipped / "kat.wav", custom / "Own/TaikoMode/don.wav");
        Write(custom / "skin.ini", "[Folders]\nHitSounds=Own\n");
        Check(!selection.Select(L"Default Skin") && !selection.Select(L"Sound Skin"), "Both skins can be chosen.");
        Check(selection.Sound("HitSounds", "Taiko.Don") == custom / "Own/TaikoMode/don.wav",
              "[Folders] HitSounds moves the usual names with it.");

        // 200 skin switches: every key of the selected skin each time, checked again after each switch.
        Write(custom / "skin.ini",
              "[Folders]\nHitSounds=내 소리\n[HitSounds]\nTaiko.Don=don.ogg\nTaiko.Kat=broken.wav\n"
              "Taiko.BalloonPop=\"풍선 소리.wav\"\n");
        const auto started = std::chrono::steady_clock::now();
        for (int round = 0; round < 200; ++round)
        {
            const bool chosen = round % 2 != 0; // The default first: the edited file is read anew.
            Check(!selection.Select(chosen ? L"Sound Skin" : L"Default Skin"), "Both skins can be chosen.");
            for (const auto &[key, file] : Sounds)
                static_cast<void>(selection.Sound("HitSounds", key));
            Check(chosen ? selection.Sound("HitSounds", "Taiko.Don") == own / "don.ogg" : isDefault("Taiko.Don"),
                  "Each switch takes the selected skin's sounds.");
        }
        const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - started;
        std::cout << "perf: 200 skin switches with five hit sounds: " << spent.count() << " ms\n";
    }

    // The files the play's voices started from, in order.
    std::vector<fs::path> playedSounds;
    class PathClip final : public TestAudioClip
    {
      public:
        explicit PathClip(fs::path file) : TestAudioClip(1'000'000), file_(std::move(file)) {}
        std::variant<std::unique_ptr<IAudioVoiceBackend>, std::string> Play(const AudioPlaybackSettings &,
                                                                            IAudioBusBackend *) override
        {
            playedSounds.push_back(file_);
            return std::make_unique<TestAudioVoice>();
        }

      private:
        fs::path file_;
    };
    std::variant<std::unique_ptr<IAudioClipBackend>, std::string> CreatePathClip(IAudioBackend &, const fs::path &file,
                                                                                 AudioLoadMode)
    {
        return std::make_unique<PathClip>(file);
    }

    // A play registers the chosen skin's sounds: bursting a balloon plays the file [HitSounds] names for it.
    void BalloonSoundCheck(const fs::path &skins, const fs::path &defaults)
    {
        const auto skin = skins / "Balloon Skin";
        Copy(defaults / "HitSounds/TaikoMode/kat.wav", skin / "HitSounds/burst.wav");
        Write(skin / "skin.ini", "[HitSounds]\nTaiko.BalloonPop=burst.wav\n");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection selection{assets};
        selection.Initialize(L"Balloon Skin");
        // A balloon of three hits over half a measure.
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120.0;
        const auto note = [&pattern](const Rational at, const TaikoPatternAction action, const std::size_t order)
        {
            pattern.notes.push_back(PatternNote{.position = {0, at},
                                                .keyType = static_cast<int>(TaikoNoteType::Balloon),
                                                .actionType = static_cast<int>(action),
                                                .extraData = action == TaikoPatternAction::LongNoteStart ? std::vector<std::string>{"3"}
                                                                                        : std::vector<std::string>{},
                                                .sourceOrder = order});
        };
        note(Rational{0, 1}, TaikoPatternAction::LongNoteStart, 0);
        note(Rational{1, 2}, TaikoPatternAction::LongNoteEnd, 1);
        auto loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "The balloon chart loads.");
        AudioSystem audio;
        AudioConfig config;
        config.preferredBackend = AudioOutputBackend::NoSound;
        Check(!audio.Initialize(config, nullptr, &CreatePathClip), "The test audio starts.");
        {
            AudioPlaybackManager playback;
            GameplayAudioSession sounds(playback, selection);
            sounds.Register(audio, *loaded.session, GameplayLaunchRequest{});
            Check(sounds.PollResourcesNow() == AudioResourceState::Ready, "The play's sounds are ready.");
            RhythmTime at{10'000};
            for (const auto key : {'C', 'M', 'C'})
            {
                playedSounds.clear();
                const auto result = loaded.session->ProcessInput(key, InputEdge::Pressed, at);
                sounds.PlayNow(result.audioCues);
                at += RhythmDuration{20'000};
            }
            Check(std::ranges::count(playedSounds, skin / "HitSounds/burst.wav") == 1,
                  "The hit that bursts the balloon plays the skin's burst sound.");
            sounds.Shutdown();
        }
        audio.Shutdown();
    }
} // namespace
int wmain(int argc, wchar_t **argv)
{
    ReportTestFailuresWithoutWindows();
    try
    {
        Check(argc == 2, "Expected repository root.");
        const BuiltInAssets assets = InstallTestAssets();
        const auto root = assets.UserAssetRoot();
        Check(root == assets.ExecutableDirectory() / "Asset",
              "Skin fixtures must run in an isolated deployment directory.");
        const auto defaults = assets.Root() / "assets/skins/Default Skin";
        // The checks that choose skins leave their choice in the file; the next ones start without any.
        const auto withoutChoices = [&root] { fs::remove(root / "Skins/skin.ini"); };
        TreeChecks(defaults);
        ChoiceFileChecks(root / "choices/skin.ini");
        MixChecks(root / "Skins", defaults);
        SavedNameChecks(root / "Skins");
        BalloonArtChecks(defaults);
        ToolIconChecks(defaults);
        ManifestChecks(root / "fixtures", defaults);
        withoutChoices();
        ViewChecks(fs::path(argv[1]), root / "Skins/Test Skin", defaults);
        withoutChoices();
        ThemeChecks(root / "Skins/Theme Skin", defaults);
        withoutChoices();
        CacheChecks(root / "Skins/Cache Skin", defaults);
        withoutChoices();
        FileNameChecks(root / "Skins", defaults);
        withoutChoices();
        SoundPlaceChecks(root / "Skins", defaults);
        withoutChoices();
        HitSoundChecks(fs::path(argv[1]), root / "Skins", defaults);
        withoutChoices();
        BalloonSoundCheck(root / "Skins", defaults);
        withoutChoices();
        skin_mix_test::Run(root / "Skins", defaults);
        std::cout
            << "Skin tree, choice file, mixed skins, the window that mixes them, manifest paths, fallback, cache, skin image cache, logo, button states, theme parts and song-selection integration passed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
