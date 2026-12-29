#include "../ChartFixtures.h"
#include "../RecordStoreResults.h"
#include "../TestFailureReporting.h"
#include "App/AssetPaths.h"
#include "AudioResults.h"
#include "Automation/InterpolationExpression.h"
#include "Catalog/SongCatalog.h"
#include "ColorContrast.h"
#include "DrawPacketQueries.h"
#include "Catalog/ChartHash.h"
#include "Editing/ChartEditor.h"
#include "EditorAudioAnalysisIntegrationTests.h"
#include "EditorEditStressTests.h"
#include "EditorBackgroundDragTests.h"
#include "EditorReloadTests.h"
#include "EditorFoundationTests.h"
#include "EditorListTests.h"
#include "EditorMenuTests.h"
#include "EditorMetronomeTests.h"
#include "EditorModeTests.h"
#include "EditorPlaybackTests.h"
#include "EditorSavedBandTests.h"
#include "EditorScene/EditorLayoutSetting.h"
#include "EditorScene/Submodules/ComposeAutomationTrack.h"
#include "EditorScene/Submodules/EditorNodes.h"
#include "EditorScene/Submodules/EditorTime.h"
#include "EditorScene/Submodules/EditorTimeAxis.h"
#include "EditorScene/Submodules/EditorView.h"
#include "EditorScene/Submodules/Modes/EditorModeFactory.h"
#include "EditorScene/Submodules/Modes/Taiko/TaikoEditorMode.h"
#include "EditorScene/Submodules/Tabs/EditorComposeTab.h"
#include "EditorTestInput.h"
#include "GameScene/MusicSelectScene/Submodules/SongPreviewController.h"
#include "Parsing/ChartParser.h"
#include "Presentation/DisplayText.h"
#include "Presentation/UiKit.h"
#include "QuietTextHost.h"
#include "ScopedTestFolder.h"
#include "Taiko/Submodules/TaikoNoteDefinition.h"
#include "TestAssets.h"
#include "Texts/EditorScene/Taiko/TaikoEditorTexts.h"
#include "Utf8/Utf8.h"
#include "TestAudioMiddleware.h"
#include <Windows.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <variant>

using namespace PhantomCore;

namespace
{

    std::size_t previewLoadCalls{};
    std::variant<std::unique_ptr<IAudioClipBackend>, std::string> CountClipLoads(IAudioBackend &backend,
                                                                                 const std::filesystem::path &path,
                                                                                 AudioLoadMode mode)
    {
        ++previewLoadCalls;
        return TestAudioMiddleware().clips(backend, path, mode);
    }
    void Check(bool condition, const char *message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }
    // An edit the test expects the workspace to take; a refusal fails the test with its reason.
    void Accept(std::optional<EditError> refused)
    {
        if (refused)
            throw std::runtime_error(refused->message);
    }
    void Accept(const std::optional<EditorMessage> &refused)
    {
        if (refused)
            throw std::runtime_error(std::string(refused->Describe()));
    }
    void AcceptSave(const std::optional<EditorWorkspace::SaveRefusal> &refused)
    {
        if (refused)
            throw std::runtime_error("Save was refused.");
    }
    class RecordingRenderer final : public Visual2DRenderSystem
    {
      public:
        std::vector<DrawPacket> packets;
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &, ImageFit) override
        {
            return ImageHandle{++imageId};
        }
        std::uint64_t imageId{};
        std::optional<Size> GetImageSize(ImageHandle) const noexcept override
        {
            return std::nullopt;
        }
        void SubmitScreen(const Visual2DCanvas &canvas, const RenderContext &, Point,
                          std::uint32_t) override
        {
            packets.clear();
            const auto batches = canvas.BuildDrawList();
            ForEachDrawPrimitive(batches, [this](const DrawPacket &packet) { packets.push_back(packet); });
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
    };
    // Keeps the pixels of every live pixel image and refuses new ones past its capacity.
    class PixelRecordingRenderer final : public Visual2DRenderSystem
    {
      public:
        struct Pixels
        {
            std::uint32_t width{}, height{};
            std::vector<std::uint8_t> rgba;
        };
        std::map<std::uint64_t, Pixels> alive;
        std::size_t capacity{1024};
        std::uint64_t nextId{1};
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &, ImageFit) override
        {
            return ImageHandle{nextId++};
        }
        std::optional<Size> GetImageSize(ImageHandle) const noexcept override
        {
            return std::nullopt;
        }
        std::variant<ImageHandle, std::string> CreatePixelImage(std::uint32_t width, std::uint32_t height,
                                                                std::span<const std::uint8_t> rgba8) override
        {
            Check(rgba8.size() == static_cast<std::size_t>(width) * height * 4,
                  "Pixel images need width * height * 4 bytes.");
            if (alive.size() >= capacity)
                return std::string("No pixel image slot is free.");
            const auto id = nextId++;
            alive.emplace(id, Pixels{width, height, {rgba8.begin(), rgba8.end()}});
            return ImageHandle{id};
        }
        void ReleaseImage(ImageHandle image) noexcept override
        {
            alive.erase(image.value);
        }
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point, std::uint32_t) override {}
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &, Size,
                         const Float4x4 &) override
        {
        }
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t,
                                                                                      std::uint32_t) override
        {
            return {};
        }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override {}
    };
    Visual2DNode *FindNode(Visual2DNode &node, const std::string_view name)
    {
        if (node.Name() == name)
            return &node;
        for (const auto &child : node.Children())
            if (auto *found = FindNode(*child, name))
                return found;
        return nullptr;
    }
    std::vector<DrawPacket> SpectrumGeometry(Visual2DNode &root)
    {
        std::vector<DrawPacket> result;
        for (const auto name : {"Audio.MusicSpectrum", "Audio.HitSpectrum"})
            if (auto *track = FindNode(root, name))
                for (const auto &tile : track->Children())
                    if (tile->Name() == "Spectrum.Tile")
                        if (auto *geometry = tile->GetComponent<EditorVisual>()) geometry->AppendDrawPackets(result);
        return result;
    }

    // Presses the pointer at a Canvas point and releases it there, then a quiet frame, as a user does (1280x720 shown
    // in 1920x1080).
    void PressAt(const Visual2DCanvas &canvas, EditorView &view, InputState &input, AudioSystem &audio, const Point at)
    {
        const auto frame = [&] { static_cast<void>(view.Update({0, 0, 1, input, audio, {}})); };
        const auto logical = canvas.LogicalSize();
        const int x = static_cast<int>((at.x + logical.width * .5F) * 1.5F);
        const int y = static_cast<int>((logical.height * .5F - at.y) * 1.5F);
        InputStateTestAccess::Click(input, x, y);
        frame();
        InputStateTestAccess::Release(input, x, y);
        frame();
        InputStateTestAccess::Reset(input);
        frame();
    }

    // Presses the middle of target.
    void PressNode(const Visual2DCanvas &canvas, EditorView &view, InputState &input, AudioSystem &audio,
                   const Visual2DNode &target)
    {
        const auto bounds = target.BoundsInCanvas();
        PressAt(canvas, view, input, audio, {bounds.x + bounds.width * .5F, bounds.y + bounds.height * .5F});
    }

    // Every node under root, root included (a short stress checks the controls make no nodes).
    std::size_t NodeCount(const Visual2DNode &root)
    {
        std::size_t count = 1;
        for (const auto &child : root.Children())
            count += NodeCount(*child);
        return count;
    }

    // The first node under root named name whose label reads text (a form's button or label by its caption).
    Visual2DNode *NodeWithText(Visual2DNode &root, const std::string_view name, const std::wstring_view text)
    {
        for (std::vector<Visual2DNode *> stack{&root}; !stack.empty();)
        {
            Visual2DNode *node = stack.back();
            stack.pop_back();
            const auto *label = node->Name() == name ? node->GetComponent<TextVisualComponent>() : nullptr;
            if (label != nullptr && label->Text() == text)
                return node;
            for (const auto &child : node->Children())
                stack.push_back(child.get());
        }
        return nullptr;
    }

    // The Audio offset field (A-2, A-22) in a view with a text input host, so a press puts the keyboard in it (anywhere
    // in its box): Enter commits the typed offset as one edit, an offset out of the clock is refused with its reason,
    // Escape brings the document's value back and Undo the old offset. The Music panel shows the offset in the same
    // digits, and a skin change declares the Audio and Metadata forms again in the new looks.
    void TestAudioOffsetField(EditorWorkspace &state, MeshRenderSystem &meshes, TextRenderSystem &textRendering,
                              AudioSystem &audio, TextCatalog &texts)
    {
        PixelRecordingRenderer renderer;
        ScreenVisual2DManager visuals;
        FixedWindowSize windowSize{{1920, 1080}};
        visuals.Initialize(renderer, {1920, 1080});
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<UiTheme>(fonts); // On the heap: tests keep their stack small.
        QuietTextHost host;
        ChartLoadWorkers previewWorkers; // Before the view, which borrows them.
        const auto viewOwner = std::make_unique<EditorView>(visuals, state, texts, skin, *themeOwner, previewWorkers);
        EditorView &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize, nullptr, nullptr, &host});
        state.SelectTab(EditorTab::Audio);
        view.Build();
        auto *canvas = visuals.FindCanvas(1);
        auto *tools = canvas != nullptr ? FindNode(canvas->Root(), "Audio.Tools") : nullptr;
        if (tools == nullptr)
            throw std::runtime_error("The Audio tool row is missing.");
        const Visual2DNode &box = *tools->Children()[6];
        Visual2DNode &offsetField = *box.Children().back();
        auto &field = *offsetField.GetComponent<TextFieldComponent>();
        InputState input;
        const auto frame = [&] { static_cast<void>(view.Update({0, 0, 1, input, audio, {}})); };
        const auto key = [&](const std::uint16_t pressed) {
            InputStateTestAccess::EditKey(input, pressed);
            frame();
            InputStateTestAccess::Reset(input);
            frame();
        };
        const double offset = state.Document().Header().PatternOffsetMilliseconds();
        const auto offsetNow = [&] { return state.Document().Header().PatternOffsetMilliseconds(); };
        const auto revision = state.Document().Revision();
        // Near the box's top-left corner, inside the text's inset: the whole box is the field.
        const Rect boxBounds = box.BoundsInCanvas();
        PressAt(*canvas, view, input, audio, {boxBounds.x + 2, boxBounds.y + boxBounds.height - 2});
        Check(field.HasKeyboardFocus(), "A press anywhere in the offset box puts the keyboard in the field.");
        field.SetText(L"12.5");
        key(VK_RETURN);
        Check(offsetNow() == 12.5 && state.Document().Revision() == revision + 1, "Enter commits the typed offset.");
        field.SetText(L"99999999999999999999");
        key(VK_RETURN);
        Check(offsetNow() == 12.5 && !state.Status().Empty(), "An offset out of the clock is refused with its reason.");
        key(VK_ESCAPE);
        Check(field.Text() == L"12.5", "Escape brings the document's offset back.");
        state.Undo();
        view.Build();
        Check(offsetNow() == offset && field.Text() == editor_nodes::NumberText(offset), "Undo brings the offset back.");

        // A long offset shows in fixed point, not {:g}.
        Accept(state.SetPatternOffset(1234567.5));
        view.Build();
        Check(field.Text() == L"1234567.5", "The field shows the offset as 1234567.5.");
        state.Undo();
        view.Build();

        // The Compose Beat field (C-14, C-15): a division past 1/1024 is refused with its reason and changes nothing;
        // 1/24 goes in and the division shows it.
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        view.Build();
        auto *compose = FindNode(canvas->Root(), "Compose.Form");
        Visual2DNode *divisionBox = nullptr;
        for (const auto &child : compose->Children())
            divisionBox = divisionBox == nullptr && child->Name() == "Field.Box" ? child.get() : divisionBox;
        if (divisionBox == nullptr)
            throw std::runtime_error("The Beat field is missing.");
        auto &divisionField = *divisionBox->Children().back()->GetComponent<TextFieldComponent>();
        const int division = state.Score().division;
        PressNode(*canvas, view, input, audio, *divisionBox);
        Check(divisionField.HasKeyboardFocus(), "A press puts the keyboard in the Beat field.");
        divisionField.SetText(L"1025");
        key(VK_RETURN);
        Check(state.Score().division == division &&
                  state.Status() == EditorMessage::Keyed("Editor.errors.divisionRange"),
              "1/1025 is refused with its reason.");
        divisionField.SetText(L"24");
        key(VK_RETURN);
        Check(state.Score().division == 24 && NodeWithText(*compose, "Label", L"1/24") != nullptr,
              "1/24 goes in and shows.");
        Accept(state.SetDivision(division));
        view.Build();

        // A skin change: the Audio tool row and the Metadata form are declared again (new nodes) and show the
        // document's values.
        SkinSetSelection selection{assets};
        selection.Initialize(L"Default Skin");
        state.SelectTab(EditorTab::Audio);
        view.Build();
        const NodeId toolsBefore = tools->Children().front()->Id();
        state.SelectTab(EditorTab::Metadata);
        view.Build();
        auto *metadata = FindNode(canvas->Root(), "Editor.Metadata");
        const NodeId metadataBefore = metadata->Children().front()->Id();
        themeOwner->Refresh(selection, visuals);
        view.Build();
        Check(metadata->Children().front()->Id() != metadataBefore && !metadata->Children().empty(),
              "After a skin change the Metadata form is declared again.");
        state.SelectTab(EditorTab::Audio);
        view.Build();
        const auto *window = tools->Children()[2]->GetComponent<TextVisualComponent>();
        Check(tools->Children().size() == 8 && tools->Children().front()->Id() != toolsBefore,
              "After a skin change the Audio tool row is declared again.");
        Check(window->Text() == std::format(L"{:.1f} s", state.AudioWindow()), "The tool row shows the range again.");
        view.Shutdown();
        std::cout
            << "Editor audio offset field: press anywhere in the box, Enter, refusal, Escape, Undo, a long offset "
               "and skin change passed."
            << std::endl;
    }

    // With pixel images each spectrum tile is one texture; rectangles remain when slots run out.
    void TestSpectrumTextures(EditorWorkspace &state, MeshRenderSystem &meshes, TextRenderSystem &textRendering,
                              AudioSystem &audio, TextCatalog &texts,
                              const std::function<std::shared_ptr<const SpectrumTile>()> &visibleDetail)
    {
        PixelRecordingRenderer renderer;
        ScreenVisual2DManager visuals;
        FixedWindowSize windowSize{{1920, 1080}};
        visuals.Initialize(renderer, {1920, 1080});
        state.SelectTab(EditorTab::Audio);
        Accept(state.Seek(state.Document().Notes().front().timing.count() / 1000.0 + 1000));
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        ChartLoadWorkers previewWorkers; // Before the view, which borrows them.
        const auto viewOwner = std::make_unique<EditorView>(visuals, state, texts, skin, theme, previewWorkers);
        EditorView &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        const auto build = [&] {
            view.Build();
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds{90};
            while (state.Analysis().SpectrumRunning() && std::chrono::steady_clock::now() < until)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds{5});
                state.UpdateAnalysis();
            }
            view.Build();
        };
        build();
        auto *canvas = visuals.FindCanvas(1);
        Check(canvas != nullptr, "Editor Canvas missing");
        const auto countImages = [&] {
            return std::ranges::count_if(SpectrumGeometry(canvas->Root()), [](const auto &packet) {
                return std::holds_alternative<ImagePacket>(packet.content);
            });
        };
        const auto countBatches = [&] {
            return std::ranges::count_if(SpectrumGeometry(canvas->Root()), [](const auto &packet) {
                return std::holds_alternative<RectangleBatchPacket>(packet.content);
            });
        };
        const auto images = static_cast<std::size_t>(countImages());
        Check(images >= 8 && countBatches() == 0,
              "Every spectrum tile must draw one texture instead of rectangles.");
        Check(renderer.alive.size() == images, "Each texture must belong to a tile on screen.");

        // Rows run top down, so the first row is the highest band; quiet levels stay transparent.
        const auto shown = visibleDetail();
        Check(shown != nullptr, "The first visible music tile must have finished its detail analysis.");
        const auto &detail = *shown;
        Check(std::ranges::any_of(detail.levels,
                                  [](auto level) { return level * 15 + SpectrumLevelMaximum / 2 >= SpectrumLevelMaximum; }),
              "The first visible music tile must have audible levels.");
        const auto matches = [&](const PixelRecordingRenderer::Pixels &pixels) {
            if (pixels.width != detail.columns || pixels.height != detail.bands)
                return false;
            for (std::size_t row = 0; row < detail.bands; ++row)
                for (std::size_t column = 0; column < detail.columns; ++column)
                {
                    const auto level = detail.levels[column * detail.bands + detail.bands - 1 - row];
                    const bool quiet = level * 15 + SpectrumLevelMaximum / 2 < SpectrumLevelMaximum;
                    if (quiet != (pixels.rgba[(row * detail.columns + column) * 4 + 3] == 0))
                        return false;
                }
            return true;
        };
        Check(std::ranges::any_of(renderer.alive, [&](const auto &entry) { return matches(entry.second); }),
              "A detail tile texture must hold its levels with the highest band in the first row.");

        // A zoom rebuilds every tile and must give back the old textures.
        const auto before = renderer.alive;
        state.ZoomAudioIn();
        view.Build();
        Check(std::ranges::none_of(before, [&](const auto &entry) { return renderer.alive.contains(entry.first); }),
              "Changing audio zoom must release the previous tile textures.");
        state.ZoomAudioOut();
        build();

        // Out of slots, the remaining tiles draw rectangles and turn into textures once slots return.
        renderer.capacity = renderer.alive.size() / 2;
        state.ZoomAudioIn();
        view.Build();
        Check(renderer.alive.size() == renderer.capacity && countBatches() > 0,
              "Tiles without a free slot must fall back to rectangles.");
        renderer.capacity = 1024;
        view.Build();
        Check(countBatches() == 0 && renderer.alive.size() == static_cast<std::size_t>(countImages()),
              "Fallback tiles must retry a texture when slots are free again.");
        state.ZoomAudioOut();
        build();

        // Short stress: the tool row's − and + pressed 100 times each, then 50 trips to Metadata and back. Every
        // texture still belongs to a tile on screen; a hidden tab keeps its tiles and makes none.
        auto *tools = FindNode(canvas->Root(), "Audio.Tools");
        if (tools == nullptr)
            throw std::runtime_error("The Audio tool row is missing.");
        Visual2DNode &zoomOut = *tools->Children()[1], &zoomIn = *tools->Children()[3];
        InputState input;
        const double range = state.AudioWindow();
        const std::size_t toolNodes = tools->Children().size();
        const auto began = std::chrono::steady_clock::now();
        for (int round = 0; round < 100; ++round)
        {
            PressNode(*canvas, view, input, audio, zoomIn);
            PressNode(*canvas, view, input, audio, zoomOut);
            Check(renderer.alive.size() == static_cast<std::size_t>(countImages()),
                  "Each range step keeps one texture per tile on screen.");
        }
        const auto zoomed = std::chrono::steady_clock::now();
        Check(state.AudioWindow() == range && tools->Children().size() == toolNodes,
              "The range is back and the tool row made no nodes.");
        for (int round = 0; round < 50; ++round)
        {
            const auto textures = renderer.alive.size();
            state.SelectTab(EditorTab::Metadata);
            view.Build();
            Check(renderer.alive.size() == textures, "A hidden Audio tab makes no textures.");
            state.SelectTab(EditorTab::Audio);
            view.Build();
            Check(renderer.alive.size() == static_cast<std::size_t>(countImages()),
                  "Back on Audio every texture belongs to a tile on screen.");
        }
        const auto milliseconds = [](const auto from, const auto to) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count();
        };
        std::cout << "Audio tools stress: 200 range presses " << milliseconds(began, zoomed) << " ms, 50 tab trips "
                  << milliseconds(zoomed, std::chrono::steady_clock::now()) << " ms, " << renderer.alive.size()
                  << " textures." << std::endl;
        view.Shutdown();
        Check(renderer.alive.empty(), "Shutting the editor view down must release every tile texture.");
    }

    // Save publishes the YME it actually wrote, so the session keeps opening that file.
    void TestSavePublishesEffectPath()
    {
        const ScopedTestFolder fixture(std::filesystem::absolute("build/fixtures"), L"EditorSaveEffectPath");
        const auto &root = fixture.Path();
        const auto music = root / "Song/Music", set = root / "Song/Chart/Set";
        std::filesystem::create_directories(music);
        std::filesystem::create_directories(set);
        std::ofstream(music / "Song.ymm") << "Version: 1\nFile: Music.wav\nMusic Name 1: Editor Test\n";
        std::ofstream(set / "Pattern.ymp") <<
            "Version: 1\nPattern Name: Editor Test\nMode: Taiko\n"
            "Base BPM: 120\nJudgeLevel: 50\n[Pattern]\n0/1,1,0\n1/2,2,0\n";
        GameplayLaunchRequest request{set / "Pattern.ymp", {}, music / "Music.wav", "Taiko"};
        request.songsRoot = root;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        auto workspace = std::make_unique<EditorWorkspace>(skin, request);
        workspace->Initialize();
        Accept(workspace->AddNote({2, {}}, 1));
        AcceptSave(workspace->Save());
        Check(!workspace->Document().Dirty() && workspace->Request().effectPath.has_value() &&
                  *workspace->Request().effectPath == workspace->Document().Effects().sourcePath,
              "A successful save must publish the actual YME selected by Save.");
    }

    // Makes the call of the named contract case (RunEditorPresentationTests.ps1 checks that it ends the process);
    // returns false for an unknown name. Song select enters the editor only with a supported mode and a document.
    bool BreakEditorContract(const SkinSetSelection &skin, const std::string_view name)
    {
        GameplayLaunchRequest request{std::filesystem::temp_directory_path() / "youmu-no-such-chart.ymp", {}, {}, "Taiko"};
        if (name == "editor-unsupported-mode")
            request.mode = "NoSuchMode";
        else if (name != "editor-no-document")
            return false;
        // On the heap: main's stack is near its limit.
        std::make_unique<EditorWorkspace>(skin, request)->Initialize();
        return true;
    }

    // A song without a background sound: X, the timeline and the cursor follow the notes alone.
    void TestEditorWithoutMusic(const SkinSetSelection &skin)
    {
        constexpr double MeasureMilliseconds = 2000; // 4/4 at 120 BPM.
        PatternDocument pattern;
        pattern.baseBpm = 120;
        EditorWorkspace state(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        Check(!state.HasMusic() && state.TimelineRangeMilliseconds().second == MeasureMilliseconds,
              "A chart without notes or music offers its first measure.");
        const auto endAfterNote = [&](const MusicalPosition position) {
            Accept(state.AddNote(position, 1));
            return state.TimelineRangeMilliseconds().second;
        };
        Check(endAfterNote({0, Rational{3, 4}}) == MeasureMilliseconds,
              "A note inside a measure ends the timeline where the next measure starts.");
        Check(endAfterNote({1, {}}) == 2 * MeasureMilliseconds,
              "A note on a barline belongs to the measure that starts there.");
        Check(endAfterNote({4, Rational{1, 2}}) == 5 * MeasureMilliseconds, "A later note moves the end on.");

        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == 4.5 * MeasureMilliseconds, "The first X goes to the last note.");
        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == 5 * MeasureMilliseconds,
              "Without music the second X goes to the end of the timeline and never waits for an analysis.");
        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == 4.5 * MeasureMilliseconds, "The third X goes back to the last note.");

        // The grid goes on past the end: at least four measures (user decision 12-03).
        constexpr int MeasuresPastEnd = 4;
        const double beyond = (5 + MeasuresPastEnd) * MeasureMilliseconds;
        Accept(state.Seek(beyond));
        Check(state.TimeMilliseconds() == beyond, "The cursor reaches four measures past the last note's measure.");
        Check(endAfterNote({5 + MeasuresPastEnd, {}}) == (6 + MeasuresPastEnd) * MeasureMilliseconds,
              "A note placed past the end is accepted and moves the end.");
    }

    // Finished tiles stay until the byte limit; then the ones shown longest ago leave first.
    void TestSpectrumCache()
    {
        const auto request = [](std::size_t track, double begin) {
            return EditorSpectrumRequest{track, {begin, 1, 128, 64, 20, 20'000}};
        };
        const auto tile = [] {
            auto result = std::make_shared<SpectrumTile>();
            result->columns = 128;
            result->bands = 64;
            result->levels.resize(128 * 64);
            return result;
        };
        EditorSpectrumCache one;
        one.Store(request(0, 0), tile());
        const auto tileBytes = one.Bytes();
        static_assert(EditorSpectrumCache::DefaultByteLimit == 32 * 1024 * 1024, "The spectrum cache limit is 32 MiB.");
        Check(tileBytes >= 128 * 64, "A stored tile must count at least its levels against the 32 MiB limit.");

        EditorSpectrumCache cache(tileBytes * 3);
        const auto first = tile();
        cache.Store(request(0, 0), first);
        cache.Store(request(0, 1), tile());
        cache.Store(request(1, 0), tile());
        Check(cache.Find(request(0, 0)) == first, "A stored tile must be found by its request.");
        cache.Store(request(1, 1), tile());
        Check(cache.Count() == 3 && cache.Bytes() <= tileBytes * 3, "The cache must stay within its byte limit.");
        Check(cache.Contains(request(0, 0)) && !cache.Contains(request(0, 1)),
              "The tile shown longest ago must leave first; a tile just shown must stay.");
        cache.ClearTrack(1);
        Check(cache.Count() == 1 && cache.Contains(request(0, 0)) && cache.Bytes() == tileBytes,
              "Clearing the expected-hit track must keep the music tiles.");
        cache.Clear();
        Check(cache.Count() == 0 && cache.Bytes() == 0 && !cache.Find(request(0, 0)),
              "A cleared cache must hold nothing.");
    }

    void TestAudioRangeSelection(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state,
                                 RecordingRenderer &renderer, const TextCatalog &texts)
    {
        auto *track = FindNode(canvas.Root(), "Audio.Selection.0");
        if (!track)
            throw std::runtime_error("Waveform selection input missing.");
        Check(track->IsVisible(), "Waveform selection input must be visible in the audio tab.");
        const auto bounds = track->BoundsInCanvas();
        const auto revision = state.Document().Revision();
        const double firstMs = state.TimeMilliseconds();
        const double lastMs = firstMs + state.AudioWindow() * 500;
        const auto oldGeometry = SpectrumGeometry(canvas.Root());
        Visual2DInputRouter router;
        PointerInput pointer;
        pointer.position = {bounds.x + bounds.width * .75F, bounds.y + bounds.height * .5F};
        pointer.leftButtonDown = pointer.leftButtonPressed = true;
        router.Process(canvas, pointer);
        pointer.leftButtonPressed = false;
        pointer.position.x = bounds.x + bounds.width * .25F;
        router.Process(canvas, pointer);
        pointer.leftButtonDown = false;
        pointer.leftButtonReleased = true;
        router.Process(canvas, pointer);
        const auto selected = state.SelectedAudioRange();
        if (!selected)
            throw std::runtime_error("Dragging did not create an audio range.");
        Check(std::abs(selected->begin.count() / 1000.0 - firstMs) <= .005 &&
                  std::abs(selected->end.count() / 1000.0 - lastMs) <= .005,
              "Reverse dragging must produce ordered source times through the transformed track bounds.");
        view.Build();
        renderer.packets.clear();
        // Expand the same draw packets as the recording renderer without a physical window.
        ForEachDrawPrimitive(canvas.BuildDrawList(), [&](const auto &packet) { renderer.packets.push_back(packet); });
        const double begin = selected->begin.count() / 1000.0, end = selected->end.count() / 1000.0;
        const auto label = texts.Format("Editor.audioSelectionFormat", begin, end, end - begin);
        Check(std::ranges::any_of(renderer.packets, [&](const auto &packet) {
                  return PacketText(packet) && PacketText(packet)->value == label;
              }), "Selection start/end/duration must be displayed with localized millisecond formatting.");
        Check(std::ranges::count_if(renderer.packets, [](const auto &packet) {
                  return std::holds_alternative<RectanglePacket>(packet.content) &&
                         std::abs(packet.color.alpha - .24F) < .001F;
              }) == 3, "The same selected interval must shade all three audio tracks.");
        const auto newGeometry = SpectrumGeometry(canvas.Root());
        Check(std::ranges::all_of(newGeometry, [&](const auto &packet) {
                  return std::ranges::any_of(oldGeometry, [&](const auto &old) { return PacketBatch(old) == PacketBatch(packet); });
              }), "Dragging a selection must reuse FFT tiles instead of rebuilding analysis geometry.");

        // Captured drags keep updating outside the hit rectangle and clamp to the viewport.
        pointer.leftButtonReleased = false;
        pointer.leftButtonDown = pointer.leftButtonPressed = true;
        pointer.position.x = bounds.x + bounds.width * .75F;
        router.Process(canvas, pointer);
        pointer.leftButtonPressed = false;
        pointer.position.x = bounds.x - 200;
        router.Process(canvas, pointer);
        pointer.leftButtonDown = false;
        pointer.leftButtonReleased = true;
        router.Process(canvas, pointer);
        Check(std::abs(state.SelectedAudioRange()->begin.count() / 1000.0 -
                       (state.TimeMilliseconds() - state.AudioWindow() * 250)) <= .005 &&
                  state.Document().Revision() == revision,
              "Selection must clamp outside drags and leave chart content and revision unchanged.");
    }
} // namespace

// While a field holds the keys the field edits with Ctrl+C/V/X/Z itself; only Ctrl+S stays the editor's.
namespace
{
    // Alt+E opens Edit; a right press closes a menu and erases nothing; a Ctrl shortcut with a menu open closes it and
    // runs (Undo here).
    void TestMenuKeys(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                      AudioSystem &audio)
    {
        const auto frame = [&] { return view.Update({0, 0, 1, input, audio, {}}); };
        InputStateTestAccess::Chord(input, VK_LMENU, 'E');
        static_cast<void>(frame());
        Check(canvas.Overlays().OpenCount() == 1, "Alt+E opens the Edit menu.");
        const auto notes = state.Document().Notes().size();
        InputStateTestAccess::RightClick(input, 900, 600);
        static_cast<void>(frame());
        InputStateTestAccess::Reset(input);
        static_cast<void>(frame());
        Check(canvas.Overlays().OpenCount() == 0 && state.Document().Notes().size() == notes,
              "A right press closes the menu and erases nothing.");
        Accept(state.AddNote({9, {}}, 1));
        InputStateTestAccess::Key(input, VK_F10);
        static_cast<void>(frame());
        Check(canvas.Overlays().OpenCount() == 1, "F10 opens the File menu.");
        InputStateTestAccess::Chord(input, VK_LCONTROL, 'Z');
        static_cast<void>(frame());
        InputStateTestAccess::Reset(input);
        static_cast<void>(frame());
        Check(canvas.Overlays().OpenCount() == 0 && state.Document().Notes().size() == notes,
              "Ctrl+Z with a menu open closes it and undoes.");
        std::cout << "Editor menu keys: Alt+E, right press, shortcut over an open menu passed." << std::endl;
    }

    // The Beat slider covers 1/4..1/32 (EditorScoreState's slider range). At its ends it stands at 4 and 32; a division
    // typed past it (3, 48) stays as typed, the slider stands at the nearer end and the field shows the division, and a
    // press at that end sets the end's division when released. A drag past either end stays within 4..32.
    void TestDivisionEnd(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                         AudioSystem &audio)
    {
        constexpr int Low = EditorScoreState::MinimumSliderDivision, High = EditorScoreState::MaximumSliderDivision;
        static_assert(Low == 4 && High == 32, "The slider covers 1/4..1/32.");
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        view.Build();
        auto *slider = FindNode(canvas.Root(), "Beat division");
        auto *form = FindNode(canvas.Root(), "Compose.Form");
        if (slider == nullptr || form == nullptr)
            throw std::runtime_error("The division slider and the Compose form are missing.");
        Visual2DNode *box = nullptr;
        for (const auto &child : form->Children())
            box = box == nullptr && child->Name() == "Field.Box" ? child.get() : box;
        if (box == nullptr)
            throw std::runtime_error("The Beat field is missing.");
        Check(slider->IsVisible(), "Compose shows the division slider.");
        const auto &field = *box->Children().back()->GetComponent<TextFieldComponent>();
        const auto value = [&] { return static_cast<int>(std::lround(ui_kit::SliderOf(*slider).Value())); };
        const auto shows = [&](const int division) {
            Accept(state.SetDivision(division));
            view.Build();
            return value();
        };
        Check(shows(Low) == Low && field.Text().empty(), "At 1/4 the slider stands at its left end, the field empty.");
        Check(shows(High) == High && field.Text().empty(), "At 1/32 it stands at its right end.");
        Check(shows(16) == 16 && field.Text().empty(), "1/16 (the default) is on the slider.");
        Check(shows(48) == High && state.Score().division == 48 && field.Text() == L"48",
              "A typed 1/48 stays; the slider stands at its right end and the field shows 48.");
        Check(shows(3) == Low && state.Score().division == 3 && field.Text() == L"3",
              "A typed 1/3 stays; the slider stands at its left end and the field shows 3.");

        const auto bounds = slider->BoundsInCanvas();
        const auto logical = canvas.LogicalSize();
        const auto windowX = [&](const float canvasX) { return static_cast<int>((canvasX + logical.width * .5F) * 1.5F); };
        const int y = static_cast<int>((logical.height * .5F - bounds.y - bounds.height * .5F) * 1.5F);
        const int left = windowX(bounds.x + 2), right = windowX(bounds.x + bounds.width - 2);
        const auto press = [&](const int x) {
            InputStateTestAccess::Click(input, x, y);
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
            InputStateTestAccess::Release(input, x, y);
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
            InputStateTestAccess::Reset(input);
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        };
        press(left);
        Check(state.Score().division == Low, "A press at the left end over 1/3 sets 1/4.");
        Accept(state.SetDivision(48));
        view.Build();
        press(right);
        Check(state.Score().division == High, "A press at the right end over 1/48 sets 1/32.");

        // A drag from the left end far past the right end and back past the left to the window's edge: every division
        // it sets is on the slider, and it ends at each end.
        bool inside = true;
        const auto follow = [&](const int x) {
            InputStateTestAccess::Hold(input, x, y);
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
            inside = inside && EditorScoreState::OnSlider(state.Score().division);
        };
        InputStateTestAccess::Click(input, left, y);
        static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        for (int x = left; x <= right + 600; x += 12)
            follow(x);
        Check(state.Score().division == High, "A drag past the right end stops at 1/32.");
        for (int x = right + 600; x >= 0; x -= 12)
            follow(x);
        Check(state.Score().division == Low, "A drag past the left end stops at 1/4.");
        InputStateTestAccess::Release(input, 0, y);
        static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        InputStateTestAccess::Reset(input);
        static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        Check(inside, "Every division a drag sets is on the slider (1/4..1/32).");
        Accept(state.SetDivision(16)); // Back to the default, sixteenth notes.
        state.SelectTab(EditorTab::Audio);
        view.Build();
        std::cout << "Editor division slider: ends 1/4 and 1/32, typed 1/3 and 1/48 off it, end presses, drag passed."
                  << std::endl;
    }

    // Find puts the dialog scrim over the shell and the tabs' controls: Back and the time field take no press.
    void TestDialogCoversShell(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                               AudioSystem &audio)
    {
        const auto frame = [&] { return view.Update({0, 0, 1, input, audio, {}}); };
        auto *cover = FindNode(canvas.Root(), "Editor.DialogScrim");
        if (cover == nullptr)
            throw std::runtime_error("The dialog scrim is missing.");
        InputStateTestAccess::Chord(input, VK_LCONTROL, 'F');
        static_cast<void>(frame());
        InputStateTestAccess::Reset(input);
        static_cast<void>(frame());
        Check(cover->IsVisible(), "Find shows the scrim over the shell.");
        const auto tab = state.Tab();
        // Both the tabs on the menu bar and Back lie under the scrim.
        auto *tabs = FindNode(canvas.Root(), "Editor.Tabs");
        if (tabs == nullptr)
            throw std::runtime_error("The tabs are missing.");
        const std::size_t other = tab == EditorTab::Metadata ? 0 : 2;
        PressNode(canvas, view, input, audio, *ui_kit::TabsOf(*tabs).TabNode(other));
        Check(state.Tab() == tab && cover->IsVisible(), "A tab under Find takes no press.");
        PressNode(canvas, view, input, audio, *FindNode(canvas.Root(), "Editor.Menu.File"));
        Check(canvas.Overlays().OpenCount() == 0, "File under Find opens no menu.");
        const int backX = static_cast<int>(80 * 1.5F), backY = static_cast<int>(698 * 1.5F);
        InputStateTestAccess::Click(input, backX, backY);
        bool left = frame();
        InputStateTestAccess::Release(input, backX, backY);
        left = frame() || left;
        InputStateTestAccess::Reset(input);
        left = frame() || left;
        Check(!left && state.Tab() == tab, "Back under Find takes no press.");
        // The time field under the scrim takes no focus either.
        auto *transport = FindNode(canvas.Root(), "Editor.Transport");
        auto *timeField = transport != nullptr ? FindNode(*transport, "Field") : nullptr;
        if (timeField == nullptr)
            throw std::runtime_error("The time field is missing.");
        PressNode(canvas, view, input, audio, *timeField);
        Check(!timeField->GetComponent<TextFieldComponent>()->HasKeyboardFocus(), "The time field under Find takes no focus.");
        InputStateTestAccess::Key(input, VK_ESCAPE);
        static_cast<void>(frame());
        InputStateTestAccess::Reset(input);
        static_cast<void>(frame());
        Check(!cover->IsVisible(), "Closing Find takes the scrim away.");
        std::cout << "Editor dialog over the shell passed." << std::endl;
    }

    // The Audio tool row (A-1..A-3, A-21, A-22): engine controls that run when released, show the state again only
    // when the transport, the document or the language changed, hide with the tab and lie under the dialog scrim.
    void TestAudioTools(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                        AudioSystem &audio, const TextCatalog &texts)
    {
        const auto frame = [&] { static_cast<void>(view.Update({0, 0, 1, input, audio, {}})); };
        const auto press = [&](const Visual2DNode &target) { PressNode(canvas, view, input, audio, target); };
        state.SelectTab(EditorTab::Audio);
        view.Build();
        auto *tools = FindNode(canvas.Root(), "Audio.Tools");
        if (tools == nullptr)
            throw std::runtime_error("The Audio tool row is missing.");
        // In declaration order: the switch (its whole row), −, the range, +, Offset, −1, the field's box, +1.
        std::vector<Visual2DNode *> parts;
        for (const auto &child : tools->Children())
            parts.push_back(child.get());
        if (parts.size() != 8)
            throw std::runtime_error("The Audio tool row has its eight parts.");
        Visual2DNode &metronome = *parts[0], &zoomOut = *parts[1], &window = *parts[2], &zoomIn = *parts[3];
        Visual2DNode &decrease = *parts[5], &increase = *parts[7];
        const auto &field = *parts[6]->Children().back()->GetComponent<TextFieldComponent>();
        const auto textOf = [](const Visual2DNode &node) {
            return std::wstring(node.GetComponent<TextVisualComponent>()->Text());
        };
        const auto seconds = [](const double value) { return std::format(L"{:.1f} s", value); };
        Check(tools->IsVisible() && metronome.IsVisible(), "The Audio tab shows its tool row.");
        const auto revision = state.Document().Revision();
        const bool dirty = state.Document().Dirty();

        // Range: two + presses quarter it (8 s to 2 s), two − presses bring it back.
        const double range = state.AudioWindow();
        Check(textOf(window) == seconds(range), "The range shows its seconds.");
        press(zoomIn);
        press(zoomIn);
        Check(state.AudioWindow() == range / 4 && textOf(window) == seconds(range / 4), "+ twice quarters the range.");
        press(zoomOut);
        press(zoomOut);
        Check(state.AudioWindow() == range && textOf(window) == seconds(range), "− twice brings the range back.");

        // Metronome: off by default; a press on its caption (the row's left end) turns it on, one on the track off,
        // without editing the chart.
        Check(!state.Metronome().Enabled() && !ui_kit::SwitchOf(metronome).IsOn(), "The metronome starts off.");
        Check(ui_kit::SwitchOf(metronome).Caption() == std::wstring(texts.Get("Editor.metronome")),
              "The switch names the metronome.");
        const Rect row = metronome.BoundsInCanvas();
        PressAt(canvas, view, input, audio, {row.x + 8, row.y + row.height * .5F});
        Check(state.Metronome().Enabled() && ui_kit::SwitchOf(metronome).IsOn(), "A press on the caption turns it on.");
        PressAt(canvas, view, input, audio, {row.x + row.width - 10, row.y + row.height * .5F});
        Check(!state.Metronome().Enabled() && !ui_kit::SwitchOf(metronome).IsOn(), "The switch turns it off again.");
        Check(state.Document().Revision() == revision, "The range and the metronome leave the chart as it was.");

        // Offset: the ±1 ms steps are document edits (typing: TestAudioOffsetField).
        const double offset = state.Document().Header().PatternOffsetMilliseconds();
        const auto offsetNow = [&] { return state.Document().Header().PatternOffsetMilliseconds(); };
        press(increase);
        Check(offsetNow() == offset + 1 && field.Text() == editor_nodes::NumberText(offset + 1),
              "+1 moves the offset one millisecond later.");
        press(decrease);
        Check(offsetNow() == offset && state.Document().Revision() == revision + 2, "−1 moves it back; each is an edit.");
        // Both steps undo, leaving the chart as saved for the tests after this one.
        state.Undo();
        state.Undo();
        view.Build();
        Check(offsetNow() == offset && field.Text() == editor_nodes::NumberText(offset), "The steps undo one by one.");
        Check(state.Document().Dirty() == dirty, "Undoing both steps leaves the chart as it was saved.");

        // Own numbers only: a seek leaves the row as it is; the transport shows it again.
        const std::wstring shown = textOf(window);
        window.GetComponent<TextVisualComponent>()->SetText(L"probe");
        Accept(state.Seek(state.TimeMilliseconds() + 250));
        view.Build();
        Check(textOf(window) == L"probe", "A seek does not show the tool row again.");
        state.ToggleMetronome();
        view.Build();
        Check(textOf(window) == shown && ui_kit::SwitchOf(metronome).IsOn(), "The transport shows the tool row again.");
        state.ToggleMetronome();
        view.Build();

        // Another tab hides the row; under Curves its controls take no press.
        state.SelectTab(EditorTab::Metadata);
        view.Build();
        Check(!tools->IsVisible(), "Metadata hides the Audio tool row.");
        state.SelectTab(EditorTab::Audio);
        view.Build();
        Check(tools->IsVisible(), "Audio shows its tool row again.");
        view.OpenCurves();
        frame();
        press(zoomIn);
        Check(state.AudioWindow() == range, "+ under Curves takes no press.");
        InputStateTestAccess::Key(input, VK_ESCAPE);
        frame();
        InputStateTestAccess::Reset(input);
        frame();
    }

    // The tool bar in the editor view (L8): presses on the sides, the tools and the variant row pick as the keys do;
    // the tool keys wait while the Beat field is typed in; Ctrl+wheel on the ruler and lane steps the Beat division by
    // one within 1..1024 and moves neither the cursor nor the spacing; Ctrl+click on the lane picks a note and again
    // takes it out; a note tool's Ctrl+click places; the dragged range is written under Line break.
    void TestToolBar(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                     AudioSystem &audio)
    {
        namespace layout = editor_layout;
        const auto frame = [&] { static_cast<void>(view.Update({0, 0, 1, input, audio, {}})); };
        const auto quiet = [&] {
            InputStateTestAccess::Reset(input);
            frame();
        };
        const auto window = [](const float design) { return static_cast<int>(design * 1.5F); };
        // A press and its release, with Ctrl held or not.
        const auto click = [&](const Point at, const bool control) {
            InputStateTestAccess::Click(input, window(at.x), window(at.y));
            if (control)
                InputStateTestAccess::Hold(input, VK_LCONTROL);
            frame();
            InputStateTestAccess::Release(input, window(at.x), window(at.y));
            frame();
            quiet();
        };
        const auto key = [&](const std::uint16_t code) {
            InputStateTestAccess::Key(input, code);
            frame();
            quiet();
        };
        auto &mode = static_cast<TaikoEditorMode &>(state.Mode());
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        state.ClosePanel();
        state.SelectTool(SelectToolId);
        view.Build();
        const Rect tools = view.Places().tools;
        const float sideX = tools.x + layout::StageStripWidth * .5F;
        const float toolX = tools.x + layout::StageStripWidth + layout::ToolStripWidth * .5F;
        const auto row = [&tools](const std::size_t index) {
            return tools.y + layout::ToolButtonHeight * (static_cast<float>(index) + .5F);
        };
        click({sideX, row(1)}, false);
        Check(mode.CurrentTool() == 1, "The W button picks the note side.");
        click({toolX, row(2)}, false);
        Check(mode.CurrentTool() == 11, "The third tool button picks the roll.");
        click({toolX, row(2)}, false);
        Check(mode.CurrentTool() == 13, "Pressed again, it cycles to Big Roll.");
        const float cell = (layout::ToolOptionsWidth - 4 * 3) / 4;
        click({tools.x + layout::ToolOptionsX + (cell + 4) * 3 + cell * .5F,
               tools.y + layout::ToolVariantTop + layout::ToolVariantHeight * .5F},
              false);
        Check(mode.CurrentTool() == 14, "The fourth variant cell picks Big Tick Roll.");
        click({sideX, row(0)}, false);
        Check(mode.CurrentTool() == SelectToolId, "The Q button returns to Select.");
        click({toolX, row(1)}, false);
        Check(mode.CurrentTool() == InspectToolId, "The Q side's second tool is Inspect.");

        // While the Beat field has the keyboard the tool keys type; after Escape they pick again.
        auto *form = FindNode(canvas.Root(), "Compose.Form");
        auto *field = form != nullptr ? FindNode(*form, "Field.Box") : nullptr;
        if (field == nullptr)
            throw std::runtime_error("The Beat field is missing.");
        PressNode(canvas, view, input, audio, *field);
        for (const std::uint16_t code : {'W', '3', 'Q'})
            key(code);
        Check(mode.CurrentTool() == InspectToolId, "Tool keys wait while a field is typed in.");
        InputStateTestAccess::EditKey(input, VK_ESCAPE);
        frame();
        quiet();
        key('W');
        Check(mode.CurrentTool() == 14, "After the field, W comes back with Big Tick Roll.");
        key('Q');

        // Ctrl+wheel on the ruler and lane: the division by one, bounded; elsewhere it neither steps it nor the
        // spacing.
        const auto division = state.Score().division;
        const double spacing = state.Score().realtimeZoom, time = state.TimeMilliseconds();
        const auto &places = view.Places();
        const Point onLane{places.centre.x + 300, places.centre.y + 40}, onRuler{places.ruler.x + 300, places.ruler.y + 10};
        const Point onGraph{places.graph.x + 300, places.graph.y + 10};
        const auto controlWheel = [&](const float delta, const Point at) {
            InputStateTestAccess::WheelAt(input, delta, window(at.x), window(at.y));
            InputStateTestAccess::Hold(input, VK_LCONTROL);
            frame();
            quiet();
        };
        Accept(state.SetDivision(16));
        controlWheel(1, onLane);
        Check(state.Score().division == 17 && state.TimeMilliseconds() == time, "Ctrl+wheel up on the lane: 1/17.");
        controlWheel(-1, onRuler);
        Check(state.Score().division == 16, "Ctrl+wheel down on the ruler: 1/16.");
        Accept(state.SetDivision(1));
        controlWheel(-1, onLane);
        Check(state.Score().division == 1, "The division stops at 1/1.");
        Accept(state.SetDivision(1024));
        controlWheel(1, onLane);
        Check(state.Score().division == 1024, "The division stops at 1/1024.");
        Accept(state.SetDivision(16));
        controlWheel(1, onGraph);
        Check(state.Score().division == 16 && state.Score().realtimeZoom == spacing,
              "Ctrl+wheel on the graph changes neither the division nor the spacing.");
        Accept(state.Seek(time));
        // Stress: 2000 turns up and down end where they began.
        for (int turn = 0; turn < 2000; ++turn)
            controlWheel(turn < 1000 ? 1.0F : -1.0F, onLane);
        Check(state.Score().division == 16, "2000 turns end at the division they began from.");

        // Ctrl+click on the lane picks the note at the judgement line and takes it out again.
        const auto &first = state.Document().Notes().front();
        const std::size_t head = first.note.sourceOrder;
        Accept(state.Seek(static_cast<double>(first.timing.count()) / 1000.0));
        state.SelectNotes({});
        view.Build();
        const auto lane = taiko_editor_layout::RealtimeLaneIn(view.Places().centre);
        const Point judge{lane.judgeX, lane.centerY};
        click(judge, true);
        Check(state.SelectedNoteIds().contains(head), "Ctrl+click on the lane adds the note.");
        click(judge, true);
        Check(!state.SelectedNoteIds().contains(head), "Ctrl+click again takes it out.");
        state.SelectTool(1);
        const auto revision = state.Document().Revision();
        click(judge, true);
        Check(state.Document().Revision() != revision && state.SelectedNoteIds().empty(),
              "With a note tool Ctrl+click places.");
        state.Undo();
        state.SelectTool(SelectToolId);

        // The dragged range under Line break, gone with the selection.
        state.SelectNoteRange({1, {}}, {2, {}});
        view.Build();
        std::size_t heads = 0;
        for (const auto id : state.SelectedNoteIds())
            if (const auto note = state.Document().FindNote(id); note && note->head.note.sourceOrder == id)
                ++heads;
        const std::wstring range = std::format(L"2 · 0/1 → 3 · 0/1 · {} notes", heads);
        Check(NodeWithText(*form, "Label", range) != nullptr, "The tools write the dragged range and its notes.");
        state.SelectNotes({});
        view.Build();
        Check(NodeWithText(*form, "Label", range) == nullptr, "The range's text goes with the selection.");

        // Stress: 200 side changes by presses make no nodes.
        const std::size_t nodes = NodeCount(*form);
        for (int round = 0; round < 200; ++round)
            click({sideX, row(static_cast<std::size_t>(round % 2))}, false);
        Check(NodeCount(*form) == nodes, "200 side changes make no nodes.");
        Check(mode.CurrentTool() == 1, "The last press, W, comes back with Don, the note tool used last.");
        state.SelectTool(SelectToolId);
        Accept(state.SetDivision(division));
        std::cout << "Editor tool bar: buttons, variant row, keys while typing, Ctrl+wheel division and bounds, "
                     "Ctrl+click on the lane, note-tool Ctrl+click, range text, 200 side changes passed."
                  << std::endl;
    }

    void TestComposeToolRow(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                            AudioSystem &audio)
    {
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        state.ClosePanel();
        view.Build();
        auto *form = FindNode(canvas.Root(), "Compose.Form");
        auto *heads = FindNode(canvas.Root(), "Compose.Heads");
        auto *slider = FindNode(canvas.Root(), "Beat division");
        if (form == nullptr || heads == nullptr || slider == nullptr)
            throw std::runtime_error("The Compose controls are missing.");
        // The views are on the transport row; the Beat field is the tool row's.
        auto *transport = FindNode(canvas.Root(), "Editor.Transport");
        auto *tabsNode = transport != nullptr ? FindNode(*transport, "Tabs") : nullptr;
        auto *field = FindNode(*form, "Field.Box");
        if (tabsNode == nullptr || field == nullptr)
            throw std::runtime_error("The transport has the view tabs and the Compose tool row its Beat field.");
        auto &tabs = ui_kit::TabsOf(*tabsNode);
        const auto pressView = [&](const ComposeView target) {
            PressNode(canvas, view, input, audio, *tabs.TabNode(static_cast<std::size_t>(target)));
        };
        Check(tabs.Chosen() == std::size_t{0} && heads->IsVisible(), "Compose opens on Realtime with the heads shown.");
        pressView(ComposeView::Score);
        Check(state.Score().View() == ComposeView::Score && !heads->IsVisible() && field->IsVisible(),
              "The Score tab shows the score with the Beat row and no heads.");
        auto *picture = FindNode(canvas.Root(), "Compose.Preview");
        if (picture == nullptr)
            throw std::runtime_error("The Preview column is missing.");
        Check(!picture->IsVisible() && slider->IsVisible(), "Score folds Preview and keeps the division slider.");

        // Line break (Score): the cursor's measure 2 starts a row and the button lights; again removes it.
        pressView(ComposeView::Score);
        Accept(state.Seek(state.Document().Timeline().Compile({2, {}}).count() / 1000.0));
        view.Build();
        auto *lineBreak = NodeWithText(*form, "Button", L"---  Line break");
        if (lineBreak == nullptr)
            throw std::runtime_error("The Line break button is missing.");
        const auto lit = [&] {
            const auto colour = lineBreak->GetComponent<ButtonStyleComponent>()->Style().frame.states.normal;
            return colour.blue > .5F && colour.red < .3F;
        };
        Check(lineBreak->IsEnabled() && !lit(), "Score turns Line break on, unlit.");
        PressNode(canvas, view, input, audio, *lineBreak);
        Check(std::get<bool>(state.HasSystemBreakAtCursor()) && lit(),
              "Line break starts a row at the cursor and lights.");
        PressNode(canvas, view, input, audio, *lineBreak);
        Check(!std::get<bool>(state.HasSystemBreakAtCursor()) && !lit(), "Line break again removes it.");
        state.Undo();
        state.Undo();

        // Stress: 200 view changes by presses keep the controls' nodes.
        const std::size_t nodes = NodeCount(*form);
        const auto began = std::chrono::steady_clock::now();
        for (int round = 0; round < 200; ++round)
            pressView(static_cast<ComposeView>(round % static_cast<int>(ComposeViewCount)));
        const auto switched = std::chrono::steady_clock::now();
        Check(NodeCount(*form) == nodes, "200 view changes make no nodes.");

        // The spacing steps to its widest and narrowest and stops there; the label follows.
        pressView(ComposeView::Preview);
        view.Build();
        Check(picture->IsVisible() && heads->IsVisible() && !lineBreak->IsEnabled(),
              "The Preview view shows Preview over the heads and turns Line break off.");
        pressView(ComposeView::Realtime);
        view.Build();
        Check(!picture->IsVisible() && !lineBreak->IsEnabled(), "Realtime shows no Preview and turns Line break off.");
        auto *wider = NodeWithText(*heads, "Button", L"+");
        auto *narrower = NodeWithText(*heads, "Button", L"−");
        if (wider == nullptr || narrower == nullptr)
            throw std::runtime_error("The lane head's spacing steps are missing.");
        const double spacing = state.Score().realtimeZoom;
        for (int step = 0; step < 12; ++step)
            PressNode(canvas, view, input, audio, *wider);
        Check(state.Score().realtimeZoom == EditorScoreState::SpacingLevels.back() &&
                  NodeWithText(*heads, "Label", L"400%") != nullptr,
              "+ stops at 400% and shows it.");
        for (int step = 0; step < 12; ++step)
            PressNode(canvas, view, input, audio, *narrower);
        Check(state.Score().realtimeZoom == EditorScoreState::SpacingLevels.front() &&
                  NodeWithText(*heads, "Label", L"25%") != nullptr,
              "− stops at 25% and shows it.");
        Check(NodeCount(*form) == nodes, "The spacing steps make no nodes.");
        Accept(state.SetRealtimeZoom(spacing));
        const auto milliseconds = [](const auto from, const auto to) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count();
        };
        std::cout << "Compose tool row stress: 200 view changes " << milliseconds(began, switched) << " ms, spacing 24 "
                  << "steps " << milliseconds(switched, std::chrono::steady_clock::now()) << " ms." << std::endl;
        std::cout << "Compose tools: view tabs, Preview folded, Line break, heads and spacing ends passed."
                  << std::endl;
    }

    // The effect rows (C-18..C-25): a head chooses its row, whose graph, list and Inspector form show. At the default
    // divider the list shows five rows; a press selects one and loads it, Add, Apply and Delete run from the Inspector,
    // the clock buttons type the cursor's position, the curve button steps and wraps. A press on the lane gives the
    // Inspector back to the notes. Only the parts whose numbers moved are drawn again. Short stress: 300 row changes.
    void TestEffectRows(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                        AudioSystem &audio, const TextCatalog &texts)
    {
        namespace layout = editor_layout;
        using Part = EditorComposeTab::Part;
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        state.ClosePanel();
        Accept(state.Seek(0));
        view.Build();
        const auto &places = view.Places();
        const auto pressAt = [&](const float x, const float y)
        { PressAt(canvas, view, input, audio, {x - 640, 360 - y}); };
        const auto pressHead = [&](const EditorPanel row) {
            // On the head's first line (a bundle row's first kind).
            const Rect head = places.EffectHead(state.RowOrder(), state.RowIndex(row));
            pressAt(head.x + 40, head.y + places.HeadLineHeight() * .5F);
        };
        auto *inspector = FindNode(canvas.Root(), "Compose.Inspector");
        if (inspector == nullptr)
            throw std::runtime_error("The Inspector is missing.");
        const auto pressButton = [&](const std::wstring_view caption) {
            auto *button = NodeWithText(*inspector, "Button", caption);
            if (button == nullptr)
                throw std::runtime_error("The Inspector has the button " + utf8::ToUtf8Lossy(caption) +
                                         ".");
            PressNode(canvas, view, input, audio, *button);
        };
        const std::wstring notesCaption(texts.Get("Editor.channelNotes"));
        Check(NodeWithText(*inspector, "Label", notesCaption) != nullptr && state.Row() == EditorPanel::Timing,
              "Compose opens on the notes, counted in the Inspector, with Timing chosen.");
        pressHead(EditorPanel::Volume);
        Check(state.Row() == EditorPanel::Volume && !state.InspectedRow() &&
                  NodeWithText(*inspector, "Label", notesCaption) != nullptr,
              "A press on a head chooses the row; the Inspector stays on the notes.");
        pressHead(EditorPanel::Volume);
        Check(state.Row() == EditorPanel::Volume, "Another press keeps the chosen row.");
        const auto seek = [&](const MusicalPosition position) {
            Accept(state.Seek(state.Document().Timeline().Compile(position).count() / 1000.0));
        };

        // Eleven changes by the list's +, a measure apart: each starts from the value playing there and is the one
        // selected, whose form the Inspector shows. The list shows nine, and the wheel stops at its last ones.
        const std::wstring apply(texts.Get("Editor.applyRow")), revert(texts.Get("Editor.revert"));
        const auto commands = [&] { return state.Document().Effects().commands.size(); };
        const std::size_t start = commands();
        const Rect &list = places.list;
        const float headY = list.y + layout::ListHeaderHeight * .5F, removeX = list.x + list.width - 4 - 28;
        const auto pressAdd = [&] { pressAt(list.x + list.width - 4 - 56 - 12, headY); };
        const auto pressRemove = [&] { pressAt(removeX, headY); };
        constexpr std::int64_t Added = 11;
        constexpr std::size_t Shown = 9;
        for (std::int64_t measure = 0; measure < Added; ++measure)
        {
            seek({measure, {}});
            view.Build();
            pressAdd();
            Check(commands() == start + static_cast<std::size_t>(measure) + 1 && state.ListAnchor() == commands() - 1,
                  "+ adds a change at the cursor and selects it.");
        }
        Check(state.EffectForm().startMeasure == std::to_string(Added) && state.EffectForm().beginValue == "1" &&
                  NodeWithText(*inspector, "Label", notesCaption) == nullptr,
              "The added change starts from the value playing there, and the Inspector shows it.");
        Check(layout::VisibleListRows(list.height) == Shown, "The list shows nine rows at the default divider.");
        const float rowX = list.x + 60;
        const auto rowY = [&](const std::size_t index) {
            return list.y + layout::ListHeaderHeight + layout::ListRowHeight * (static_cast<float>(index) + .5F);
        };
        for (int notch = 0; notch < 20; ++notch)
        {
            InputStateTestAccess::WheelAt(input, -1, static_cast<int>(rowX * 1.5F), static_cast<int>(rowY(0) * 1.5F));
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        }
        InputStateTestAccess::Reset(input);
        static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        Check(state.ListOffset() == start + Added - Shown, "The wheel stops where the last row is the ninth.");

        // The fourth shown row is measure 6 (the list is in time order): a press selects it, loads it into the form
        // and moves the cursor to it.
        seek({0, {}});
        view.Build();
        pressAt(rowX, rowY(3));
        const auto atMeasure = [&](const std::int64_t measure) -> const EffectCommand * {
            const auto &all = state.Document().Effects().commands;
            const auto found = std::ranges::find_if(all, [&](const EffectCommand &command) {
                return command.position.measure == measure && command.Type() == EffectCommandType::BusVolume;
            });
            return found == all.end() ? nullptr : &*found;
        };
        const double sixth = state.Document().Timeline().Compile({5, {}}).count() / 1000.0;
        Check(state.EffectForm().startMeasure == "6" && state.TimeMilliseconds() == sixth,
              "A press on a row selects and loads it, and moves the cursor to it.");
        // Apply writes the form over it; Revert puts its own values back in the form.
        state.EditEffectForm([](auto &form) { form.beginValue = "0.75"; });
        view.Build();
        pressButton(apply);
        Check(commands() == start + Added && atMeasure(5) != nullptr && atMeasure(5)->beginValue == .75,
              "Apply writes the form over the selected row.");
        state.EditEffectForm([](auto &form) { form.beginValue = "0.1"; });
        view.Build();
        pressButton(revert);
        Check(state.EffectForm().beginValue == "0.75", "Revert puts the change's own values back.");
        // The list's Delete removes it; with nothing selected the Inspector is the notes' again and Delete does
        // nothing.
        pressRemove();
        Check(commands() == start + Added - 1 && atMeasure(5) == nullptr && atMeasure(4) != nullptr,
              "Delete removes the selected row.");
        Check(!state.InspectedRow() && NodeWithText(*inspector, "Label", notesCaption) != nullptr,
              "With nothing selected the Inspector is the notes'.");
        pressRemove();
        Check(commands() == start + Added - 1, "Delete is off while no row is selected.");
        // A tick on the strip chooses its row and selects the change, without moving the cursor.
        const auto axis = EditorTimeAxis::Realtime(state.Document().Timeline(), state.Score().realtimeZoom,
                                                   view.Places().ruler.x + layout::TimeAxisNowOffset, state.TimeMilliseconds());
        const float tickX = axis.X(state.Document().Timeline().Compile({6, {}}));
        const double cursor = state.TimeMilliseconds();
        pressAt(tickX, places.strip.y + places.strip.height * .5F);
        Check(atMeasure(6) != nullptr &&
                  state.ListAnchor() ==
                      static_cast<std::size_t>(atMeasure(6) - state.Document().Effects().commands.data()) &&
                  state.TimeMilliseconds() == cursor,
              "A tick on the strip selects its change and keeps the cursor.");

        // Shift takes the changes between two in the list's time order, not the file's: three added out of order.
        const std::size_t before3 = commands();
        for (const std::int64_t measure : {14, 12, 13})
        {
            seek({measure, {}});
            view.Build();
            pressAdd();
        }
        const auto rowAt = [&](const std::int64_t measure) {
            return static_cast<std::size_t>(atMeasure(measure) - state.Document().Effects().commands.data());
        };
        Accept(state.SelectListRow(rowAt(12), false, false));
        Accept(state.SelectListRow(rowAt(14), false, true));
        const auto selected = [&](const std::int64_t measure) { return state.IsListRowSelected(rowAt(measure)); };
        Check(std::array{selected(12), selected(13), selected(14), selected(6)} == std::array{true, true, true, false},
              "Shift selects the changes between in time order.");
        Check(commands() == before3 + 3, "Three added.");
        // A chip on the Timing graph selects its change and scrolls the list to it.
        pressHead(EditorPanel::Timing);
        seek({40, {}});
        view.Build();
        pressAdd();
        const std::size_t timed = *state.ListAnchor();
        state.ScrollList(-1, 0);
        seek({39, {}});
        view.Build();
        const auto chipAxis = EditorTimeAxis::Realtime(state.Document().Timeline(), state.Score().realtimeZoom,
                                                       view.Places().ruler.x + layout::TimeAxisNowOffset, state.TimeMilliseconds());
        Accept(state.SelectListRow(0, false, false));
        view.Build();
        pressAt(chipAxis.X(state.Document().Timeline().Compile({40, {}})) + 12,
                places.graph.y + places.graph.height * .5F);
        Check(state.ListAnchor() == timed &&
                  state.TimeMilliseconds() == state.Document().Timeline().Compile({39, {}}).count() / 1000.0,
              "A chip selects its change without moving the cursor.");
        pressHead(EditorPanel::Volume);
        view.Build();

        // Redraws: a list selection leaves the tools; a seek leaves the tools. Preview is not a drawn part: it follows
        // the time every frame (EditorPreviewPane).
        const auto &compose = static_cast<const EditorComposeTab &>(view.TabOf(EditorTab::Compose));
        const auto redraws = [&compose] {
            return std::array{compose.Redraws(Part::Tools), compose.Redraws(Part::Chart), compose.Redraws(Part::List)};
        };
        auto before = redraws();
        Accept(state.SelectListRow(start, false, false));
        view.Build();
        auto after = redraws();
        Check(after == std::array{before[0], before[1] + 1, before[2] + 1},
              "A row selection draws the graph and the list again, nothing else.");
        before = after;
        Accept(state.Seek(500));
        view.Build();
        after = redraws();
        Check(after == std::array{before[0], before[1] + 1, before[2] + 1},
              "A seek draws the chart and the list (its cursor rows) again, not the tools.");

        // The clock buttons (captionless) type the Beat tick nearest the cursor: the start's, then the Area end's.
        const auto clocks = [&] {
            std::vector<Visual2DNode *> found;
            for (const auto &child : inspector->Children())
            {
                const auto *label = child->Name() == "Button" ? child->GetComponent<TextVisualComponent>() : nullptr;
                if (label != nullptr && label->Text().empty())
                    found.push_back(child.get());
            }
            return found;
        };
        Accept(state.SelectListRow(start, false, false));
        state.EditEffectForm([&](auto &form) {
            Check(!form.Load(state.Document().Effects(), start), "The row loads.");
        });
        state.EditEffectForm([](auto &form) { form.endMeasure = "9"; form.endFraction = "0/1"; });
        seek({3, {1, 8}});
        view.Build();
        Check(clocks().size() == 2, "An Area has two clock buttons.");
        PressNode(canvas, view, input, audio, *clocks().front());
        Check(state.EffectForm().startMeasure == "4" && state.EffectForm().startFraction == "1/8",
              "The start's clock button types the cursor's measure and beat.");
        seek({5, {3, 4}});
        view.Build();
        PressNode(canvas, view, input, audio, *clocks().back());
        Check(state.EffectForm().endMeasure == "6" && state.EffectForm().endFraction == "3/4",
              "The end's clock button types the cursor's measure and beat.");

        // The curve button steps through the built-in curves and wraps; the change keeps the one chosen.
        state.EditEffectForm([](auto &form) { form.curve = AutomationCurve::Linear; });
        view.Build();
        const auto &names = Editor(texts).curves;
        constexpr std::array steps{AutomationCurve::Linear, AutomationCurve::Exponential, AutomationCurve::Harmonic};
        for (const std::size_t next : {1U, 2U, 0U, 1U})
        {
            pressButton(names[(next + 2) % 3]);
            Check(SameCurve(state.EffectForm().curve, steps[next]),
                  "The curve button steps to the next built-in curve and wraps.");
        }
        state.EditEffectForm([](auto &form) {
            form.startMeasure = "20";
            form.startFraction = "0/1";
            form.endMeasure = "21";
            form.endFraction = "0/1";
            form.beginValue = "0.25";
            form.endValue = "1";
        });
        view.Build();
        pressButton(apply);
        const EffectCommand *const area = atMeasure(19);
        if (area == nullptr)
            throw std::runtime_error("Apply writes the Area.");
        Check(SameCurve(area->curve, AutomationCurve::Exponential) &&
                  std::abs(std::get<double>(TryEvaluateInterpolation(*area, .5)) - .5) < 1e-9,
              "The Area keeps and follows its curve (Exponential .25 to 1 is .5 halfway).");

        // The Timing row: + adds the BPM playing at the cursor; its clock types the cursor's measure and beat.
        pressHead(EditorPanel::Timing);
        state.EditTimingForm([](auto &form) { form.kind = EditorTimingKind::Bpm; });
        seek({30, {}});
        view.Build();
        const std::size_t timing = state.Document().Timing().size();
        pressAdd();
        Check(state.Document().Timing().size() == timing + 1 && state.InspectedRow() == EditorPanel::Timing,
              "+ adds a timing change at the cursor and selects it.");
        seek({2, {1, 4}});
        view.Build();
        PressNode(canvas, view, input, audio, *clocks().front());
        Check(state.TimingForm().measure == "3" && state.TimingForm().fraction == "1/4",
              "The Timing clock button types the cursor's measure and beat.");

        // A press on the lane gives the Inspector to the notes and keeps the chosen row; Delete then acts on notes.
        pressAt(places.centre.x + places.centre.width - 40, places.centre.y + 50);
        Check(!state.InspectedRow() && state.Row() == EditorPanel::Timing &&
                  NodeWithText(*inspector, "Label", notesCaption) != nullptr,
              "A press on the lane goes back to the notes and keeps the row.");

        // The timeline over the transport shows the marks in the timeline's own place.
        const auto *marks = FindNode(canvas.Root(), "Editor.Timeline.Marks");
        Check(marks != nullptr && marks->BoundsInCanvas().width > 0, "The timeline has its marks.");

        // Stress: a thousand Volume changes; the cursor moving through them redraws the list's cursor rows and the
        // strip, and the time it takes stays small.
        EffectDocument crowded = state.Document().Effects();
        for (std::int64_t i = 0; i < 1000; ++i)
        {
            EffectCommand command;
            command.position = {100 + i / 4, {i % 4, 4}};
            command.kind = MakeEffectKind(EffectCommandType::BusVolume);
            SetEffectBus(command.kind, "HitSound");
            command.beginValue = command.endValue = static_cast<double>(i % 10) / 10;
            command.curve = AutomationCurve::Step;
            crowded.commands.push_back(std::move(command));
        }
        Accept(state.Replace(state.Document().Pattern(), std::move(crowded)));
        pressHead(EditorPanel::Volume);
        const auto crowdedBegan = std::chrono::steady_clock::now();
        for (int step = 0; step < 100; ++step)
        {
            seek({100 + step * 2, {}});
            view.Build();
        }
        const auto crowdedMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - crowdedBegan).count() / 100;
        Check(crowdedMs < 50, "A thousand changes keep a build under 50 ms.");
        std::cout << "Effect rows: 1000 changes, a seek's build " << crowdedMs << " ms." << std::endl;
        state.Undo();

        // Every row's form at once, three hundred times: the nodes come back to the same count.
        for (const EditorPanel row : layout::EffectRows)
            pressHead(row);
        pressHead(EditorPanel::Timing);
        const std::size_t nodes = NodeCount(canvas.Root());
        const auto began = std::chrono::steady_clock::now();
        for (int round = 0; round < 50; ++round)
            for (const EditorPanel row : layout::EffectRows)
                pressHead(row);
        pressHead(EditorPanel::Timing);
        const auto elapsed =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        Check(NodeCount(canvas.Root()) == nodes, "Changing rows leaves no nodes behind.");
        while (state.Document().Dirty())
            state.Undo();
        state.ClosePanel();
        Accept(state.Seek(0));
        state.SelectTab(EditorTab::Audio);
        view.Build();
        std::cout << "Effect rows: heads, +, five list rows, select and seek, Apply, Revert, Delete, strip, wheel end, "
                     "clocks, "
                     "curve, notes, own redraws passed; 300 row changes "
                  << elapsed << " ms." << std::endl;
    }

    // The note Inspector's engine controls: typing in the hits field turns Apply on at once, ↑ steps the count
    // typed, Enter applies it and Apply goes off again; Escape puts the note's value back.
    void TestNoteInspector(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                           AudioSystem &audio, const TextCatalog &texts)
    {
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        state.ClosePanel();
        Accept(state.AddNote({40, {}}, 11, MusicalPosition{40, {1, 2}}));
        const auto roll = [&]
        { return *state.Document().FindNote(state.Document().Pattern().notes.back().sourceOrder); };
        const std::array ids{roll().head.note.sourceOrder};
        state.SelectNotes(ids);
        view.Build();
        const auto frame = [&] { static_cast<void>(view.Update({0, 0, 1, input, audio, {}})); };
        const auto key = [&](const std::uint16_t pressed) {
            InputStateTestAccess::EditKey(input, pressed);
            frame();
            InputStateTestAccess::Reset(input);
            frame();
        };
        auto *inspector = FindNode(canvas.Root(), "Compose.Inspector");
        if (inspector == nullptr)
            throw std::runtime_error("The Inspector is missing.");
        std::vector<Visual2DNode *> boxes;
        for (const auto &child : inspector->Children())
            if (child->Name() == "Field.Box")
                boxes.push_back(child.get());
        Check(boxes.size() == 6, "A roll has six fields: two positions, the hits and the hit sound.");
        auto *apply = NodeWithText(*inspector, "Button", texts.Get("Editor.applyRow"));
        if (apply == nullptr)
            throw std::runtime_error("The Inspector has Apply.");
        Check(!apply->IsEnabled(), "Apply waits for a change.");
        // Off, Apply is a pale brand plate (the button at 40% over the panel) whose caption still reads.
        {
            const auto &style = apply->GetComponent<ButtonStyleComponent>()->Style();
            const Color panel = ui_colors::Rgb(0xF4F8FD);
            const Color plate = ColorOver(style.frame.states.ColorFor(ControlState::Disabled), panel);
            Check(ColorContrast(plate, ColorOver(style.disabledText, plate)) >= 2,
                  "The off Apply's caption stands out from its plate.");
            Check(plate.blue > plate.red && plate.blue > .75F, "The off Apply is a pale brand plate, not grey.");
        }
        auto &hits = *boxes[4]->Children().back()->GetComponent<TextFieldComponent>();
        PressNode(canvas, view, input, audio, *boxes[4]);
        Check(hits.HasKeyboardFocus(), "A press puts the keyboard in the hits field.");
        hits.SetText(L"5");
        frame();
        Check(apply->IsEnabled(), "Typing turns Apply on before anything is committed.");
        key(VK_UP);
        Check(hits.Text() == L"6", "↑ steps the typed count.");
        key(VK_RETURN);
        Check(roll().head.note.extraData == std::vector<std::string>{"HitCount=6"} && !apply->IsEnabled(),
              "Enter applies the count, and Apply goes off.");
        // Escape while typing gives the field the note's value back.
        PressNode(canvas, view, input, audio, *boxes[4]);
        hits.SetText(L"9");
        frame();
        key(VK_ESCAPE);
        Check(hits.Text() == L"6" && !apply->IsEnabled(), "Escape puts the note's count back.");
        state.Undo();
        state.Undo();
        state.SelectNotes({});
        view.Build();
        std::cout << "Note Inspector: typing, Up, Enter applies, Escape passed." << std::endl;
    }

    // Curves over the Metadata tab: the scrim stands above the tab's form, so its fields and buttons take no press.
    void TestDialogCoversMetadata(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                                  AudioSystem &audio, const TextCatalog &texts)
    {
        const auto frame = [&] { static_cast<void>(view.Update({0, 0, 1, input, audio, {}})); };
        state.SelectTab(EditorTab::Metadata);
        view.Build();
        auto *metadata = FindNode(canvas.Root(), "Editor.Metadata");
        if (metadata == nullptr)
            throw std::runtime_error("The Metadata form is missing.");
        Visual2DNode *field = nullptr;
        Visual2DNode *editList = nullptr;
        const std::wstring editListCaption(texts.Get("Editor.editList"));
        for (const auto &child : metadata->Children())
        {
            if (field == nullptr && child->Name() == "Field.Box")
                field = child->Children().back().get();
            const auto *label = child->Name() == "Button" ? child->GetComponent<TextVisualComponent>() : nullptr;
            editList = label != nullptr && label->Text() == editListCaption ? child.get() : editList;
        }
        if (field == nullptr || editList == nullptr)
            throw std::runtime_error("The Metadata form has its fields and Edit list.");
        view.OpenCurves();
        frame();
        const auto pressAt = [&](const Visual2DNode &target) { PressNode(canvas, view, input, audio, target); };
        pressAt(*field);
        Check(!field->GetComponent<TextFieldComponent>()->HasKeyboardFocus(), "A Metadata field under Curves takes no focus.");
        pressAt(*editList);
        const auto *list = FindNode(canvas.Root(), "Editor.List.Overlay");
        Check(list != nullptr && !list->IsVisible(), "Edit list under Curves takes no press.");
        InputStateTestAccess::Key(input, VK_ESCAPE);
        frame();
        InputStateTestAccess::Reset(input);
        frame();
        state.SelectTab(EditorTab::Audio);
        view.Build();
        std::cout << "Editor dialog over the Metadata form passed." << std::endl;
    }

    // A selection drag that began on the lane goes on over the footer, and its release there ends it.
    void TestDragOverShell(EditorView &view, EditorWorkspace &state, InputState &input, AudioSystem &audio)
    {
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        state.SelectTool(0);
        state.SelectNotes({});
        view.Build();
        const auto frame = [&] { static_cast<void>(view.Update({0, 0, 1, input, audio, {}})); };
        const int laneY = static_cast<int>((view.Places().centre.y + 60) * 1.5F);
        const int footerY = static_cast<int>(698 * 1.5F);
        InputStateTestAccess::Click(input, static_cast<int>(400 * 1.5F), laneY);
        frame();
        InputStateTestAccess::Hold(input, static_cast<int>(800 * 1.5F), laneY);
        frame();
        InputStateTestAccess::Hold(input, static_cast<int>(900 * 1.5F), footerY);
        frame();
        InputStateTestAccess::Release(input, static_cast<int>(900 * 1.5F), footerY);
        frame();
        InputStateTestAccess::Reset(input);
        frame();
        Check(state.NoteSelectionRange().has_value(), "A drag released over the footer ends its selection.");
        state.SelectNotes({});
        state.SelectTab(EditorTab::Audio);
        view.Build();
        std::cout << "Editor drag over the shell passed." << std::endl;
    }

    // The open popup list anywhere in the Canvas (the overlay layer is a child of its root); null when none is open.
    Visual2DNode *OpenPopupList(Visual2DNode &root)
    {
        for (std::vector<Visual2DNode *> stack{&root}; !stack.empty();)
        {
            Visual2DNode *node = stack.back();
            stack.pop_back();
            if (!node->IsVisible())
                continue;
            if (node->GetComponent<PopupListComponent>() != nullptr)
                return node;
            for (const auto &child : node->Children())
                stack.push_back(child.get());
        }
        return nullptr;
    }

    // The rows of a popup list by their captions.
    std::map<std::wstring, Visual2DNode *> PopupRowsByCaption(Visual2DNode &list)
    {
        std::map<std::wstring, Visual2DNode *> rows;
        for (std::vector<Visual2DNode *> stack{&list}; !stack.empty();)
        {
            Visual2DNode *node = stack.back();
            stack.pop_back();
            const auto *label = node->Name() == "Label" ? node->GetComponent<TextVisualComponent>() : nullptr;
            if (label != nullptr && node->IsVisible())
                rows[std::wstring(label->Text())] = node->Parent();
            for (const auto &child : node->Children())
                stack.push_back(child.get());
        }
        return rows;
    }

    // The effect rows' order (L7): a head's grip drags its row to the gap the gold line shows, the others move only on
    // the drop; Escape, a release away from the heads or away from the window, another view, another tab and Shutdown
    // cancel. A right press on a head lists Up, Down and Reset; Alt+Up and Alt+Down move the chosen row. The order saves
    // to Option.ini once and the next editor opens with it; a save that fails shows in the status line.
    void TestRowOrder(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                      AudioSystem &audio, const TextCatalog &texts, const BuiltInAssets &assets)
    {
        namespace layout = editor_layout;
        using P = EditorPanel;
        const auto frame = [&] { return view.Update({0, 0, 1, input, audio, {}}); };
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        state.ClosePanel();
        state.SetRowOrder(EditorRowOrder{});
        view.Build();
        const auto &places = view.Places();
        const auto head = [&](const std::size_t index) { return places.EffectHead(state.RowOrder(), index); };
        const Rect first = head(0);
        const auto px = [](const float value) { return static_cast<int>(value * 1.5F); };
        const float gripX = first.x + layout::HeadGripWidth * .5F, captionX = first.x + 60;
        // The middle of head index and the top of gap (under the last head for the row count), in the order now.
        const auto rowY = [&](const std::size_t index) { return head(index).y + head(index).height * .5F; };
        const auto gapY = [&](const std::size_t gap) {
            const std::size_t last = layout::EffectRows.size() - 1;
            return gap <= last ? head(gap).y : head(last).y + head(last).height;
        };
        const auto order = [&] {
            std::vector<P> rows;
            for (std::size_t index = 0; index < layout::EffectRows.size(); ++index)
                rows.push_back(state.RowAt(index));
            return rows;
        };
        const std::vector<P> defaults(layout::EffectRows.begin(), layout::EffectRows.end());
        // The veil over the moved row's head, its ghost (edge first) and the drop line: the heads form's last five
        // controls.
        Visual2DNode *heads = FindNode(canvas.Root(), "Compose.Heads");
        const auto marks = [&]() -> std::pair<const Visual2DNode *, const Visual2DNode *> {
            heads = FindNode(canvas.Root(), "Compose.Heads");
            const auto &children = heads->Children();
            return {children[children.size() - 4].get(), children.back().get()};
        };
        const auto veil = [&]() -> const Visual2DNode & {
            const auto &children = FindNode(canvas.Root(), "Compose.Heads")->Children();
            return *children[children.size() - 5];
        };
        // The veil covers the head at index (Canvas Y up) under the ghost, and lets 30% of it show.
        const auto veils = [&](const std::size_t index) {
            const Rect moved = head(index), at = veil().BoundsInCanvas();
            const bool top = std::abs(at.y + at.height - (360 - moved.y)) < .5F;
            const bool over = top && std::abs(at.height - moved.height) < .5F;
            const Color look = view.Theme().Compose().headMoved;
            const bool faint = HasTint(veil(), look) && std::abs(look.alpha - .7F) < .01F;
            const bool shown = veil().IsVisible() && DrawsBelow(veil(), *marks().first);
            return shown && over && faint;
        };
        const auto lineTop = [&] { return 360 - marks().second->BoundsInCanvas().y - marks().second->BoundsInCanvas().height; };
        Check(heads != nullptr && !marks().first->IsVisible() && !marks().second->IsVisible(),
              "The ghost and the drop line hide while no row moves.");
        // A grip press at row from, held at y, then (drop) let go there.
        const auto press = [&](const std::size_t from) {
            InputStateTestAccess::Click(input, px(gripX), px(rowY(from)));
            static_cast<void>(frame());
        };
        const auto hold = [&](const float x, const float y) {
            InputStateTestAccess::Hold(input, px(x), px(y));
            static_cast<void>(frame());
        };
        const auto release = [&](const float x, const float y) {
            InputStateTestAccess::Release(input, px(x), px(y));
            static_cast<void>(frame());
            InputStateTestAccess::Reset(input);
            static_cast<void>(frame());
            view.Build();
        };

        // Zones from the bottom to the top: below the threshold nothing shows; past it the ghost follows and the gold
        // line marks gap 0; the drop puts Zones first and the heads follow.
        press(5);
        hold(gripX, rowY(5) - layout::DragThreshold + 1);
        Check(!marks().first->IsVisible() && !veil().IsVisible(),
              "A grip press that moved less than the threshold shows no ghost and leaves its head as it is.");
        hold(gripX, gapY(0) + 2);
        Check(veils(5), "While Zones moves, its own head shows faint.");
        Check(marks().first->IsVisible() && marks().second->IsVisible() && std::abs(lineTop() - gapY(0) + 1) < .5F,
              "Past the threshold the ghost follows and the gold line marks the gap above the first row.");
        Check(order() == defaults, "The other rows move only on the drop.");
        release(gripX, gapY(0) + 2);
        Check(order() == std::vector<P>{P::Zones, P::Timing, P::ScrollSpeed, P::Volume, P::AudioEffects, P::HitSounds},
              "The drop puts Zones first.");
        const float line = places.HeadLineHeight();
        const auto heights = [&](const std::vector<float> &lines) {
            bool same = true;
            for (std::size_t index = 0; index < lines.size(); ++index)
                same = same && std::abs(head(index).height - line * lines[index]) < .01F;
            return same && std::abs(head(0).y - first.y) < .01F;
        };
        Check(heights({3, 1, 3, 1, 1, 1}) && std::abs(head(1).y - first.y - line * 3) < .01F,
              "Zones moves with its three lines, and Timing follows under them.");
        Check(!marks().first->IsVisible() && !marks().second->IsVisible() && !veil().IsVisible(),
              "The drop hides the ghost and the line, and the heads show plain.");
        PressAt(canvas, view, input, audio, {captionX - 640, 360 - rowY(0)});
        Check(state.Row() == P::Zones, "The first head is Zones now.");
        PressAt(canvas, view, input, audio, {gripX - 640, 360 - rowY(1)});
        Check(state.Row() == P::Zones, "A grip press without a move chooses nothing.");
        // Dropped on its own gaps, a row stays.
        for (const std::size_t gap : {1, 2})
        {
            press(1);
            hold(gripX, gapY(gap) + 2);
            release(gripX, gapY(gap) + 2);
        }
        Check(order()[1] == P::Timing, "A row dropped next to itself stays.");

        const auto cancels = [&](const std::string &how, const std::function<void()> &cancel) {
            const auto before = order();
            press(0);
            hold(gripX, gapY(4) + 2);
            Check(veils(0), (how + ": the moved row's head is faint before it.").c_str());
            cancel();
            release(gripX, gapY(4) + 2);
            const bool marked = marks().first->IsVisible() || marks().second->IsVisible() || veil().IsVisible();
            Check(order() == before && !marked, (how + " cancels and the head shows plain again.").c_str());
        };
        cancels("Escape", [&] {
            InputStateTestAccess::Hold(input, px(gripX), px(gapY(4) + 2));
            InputStateTestAccess::Hold(input, static_cast<std::uint16_t>(VK_ESCAPE));
            Check(!frame() && !state.Panel(), "Escape ends the drag only: the editor stays.");
        });
        cancels("A release away from the heads", [&] {
            hold(places.heads.x + places.heads.width + 80, gapY(4));
            Check(!marks().second->IsVisible(), "Away from the heads the gold line hides.");
            release(places.heads.x + places.heads.width + 80, gapY(4));
        });
        cancels("A release missed away from the window", [&] {
            InputStateTestAccess::Reset(input);
            InputStateTestAccess::Move(input, px(gripX), px(gapY(4) + 2));
            static_cast<void>(frame());
        });
        cancels("Another view", [&] {
            state.ShowView(ComposeView::Score);
            view.Build();
            state.ShowView(ComposeView::Realtime);
            view.Build();
        });
        cancels("Another tab", [&] {
            state.SelectTab(EditorTab::Audio);
            view.Build();
            state.SelectTab(EditorTab::Compose);
            view.Build();
        });

        // The head's menu at the release over the same head: Up, Down, Reset.
        const auto menu = [&](const std::size_t index) {
            InputStateTestAccess::RightClick(input, px(captionX), px(rowY(index)));
            static_cast<void>(frame());
            InputStateTestAccess::RightRelease(input, px(captionX), px(rowY(index)));
            static_cast<void>(frame());
            InputStateTestAccess::Reset(input);
            static_cast<void>(frame());
        };
        const auto choose = [&](const std::string_view key) {
            Visual2DNode *list = OpenPopupList(canvas.Root());
            Check(list != nullptr && canvas.Overlays().OpenCount() == 1, "A right press on a head lists its moves.");
            if (list == nullptr)
                return;
            const auto rows = PopupRowsByCaption(*list);
            const std::wstring caption(texts.Get(key));
            Check(rows.contains(caption), "The row menu has its item.");
            if (rows.contains(caption))
                PressNode(canvas, view, input, audio, *rows.at(caption));
            view.Build();
        };
        const auto revision = state.Document().Revision();
        menu(2);
        choose("Editor.rowUp");
        Check(order()[1] == P::ScrollSpeed && canvas.Overlays().OpenCount() == 0, "Up moves the row up and closes.");
        menu(1);
        choose("Editor.rowDown");
        Check(order()[2] == P::ScrollSpeed, "Down moves it back.");
        menu(0);
        choose("Editor.rowUp");
        Check(order()[0] == P::Zones && canvas.Overlays().OpenCount() == 1, "Up on the first row cannot be chosen.");
        InputStateTestAccess::EditKey(input, VK_ESCAPE);
        static_cast<void>(frame());
        InputStateTestAccess::Reset(input);
        static_cast<void>(frame());
        InputStateTestAccess::RightClick(input, px(captionX), px(rowY(0)));
        static_cast<void>(frame());
        InputStateTestAccess::RightRelease(input, px(captionX), px(rowY(3)));
        static_cast<void>(frame());
        InputStateTestAccess::Reset(input);
        static_cast<void>(frame());
        Check(canvas.Overlays().OpenCount() == 0, "A right press let go over another head opens nothing.");
        menu(3);
        choose("Editor.rowReset");
        Check(order() == defaults && state.Document().Revision() == revision, "Reset gives the default order; the chart stays.");
        Check(heights({1, 3, 1, 1, 1, 3}), "After Reset Speed and Zones take three lines each in their places.");

        // Alt+Up and Alt+Down move the chosen row, and stop at the ends.
        state.ChooseRow(P::Volume);
        const auto alt = [&](const std::uint16_t key) {
            InputStateTestAccess::Chord(input, VK_LMENU, key);
            static_cast<void>(frame());
            InputStateTestAccess::Reset(input);
            static_cast<void>(frame());
            view.Build();
        };
        alt(VK_UP);
        Check(state.RowIndex(P::Volume) == 1 && state.Row() == P::Volume, "Alt+Up moves the chosen row up.");
        alt(VK_UP);
        alt(VK_UP);
        Check(state.RowIndex(P::Volume) == 0, "Alt+Up stops at the top.");
        for (int step = 0; step < 7; ++step)
            alt(VK_DOWN);
        Check(state.RowIndex(P::Volume) == 5, "Alt+Down stops at the bottom.");

        // The order and the Preview switch are taken together, once, reach the file at the exit and open again; a file
        // that cannot be written is found only at the exit (the game logs it), so the editor shows nothing.
        const ScopedTestFolder folder(std::filesystem::absolute("build/fixtures"), L"EditorRowOrder");
        const auto path = folder.Path() / L"Option.ini";
        {
            OptionSettings options(path, assets);
            EditorLayoutSetting setting(options, texts);
            const EditorRowOrder moved = state.RowOrder();
            setting.Open(state, view);
            Check(state.RowOrder() == EditorRowOrder{} && view.PreviewLive(),
                  "A new Option.ini opens the default order with Preview live.");
            state.SetRowOrder(moved);
            view.SetPreviewLive(false);
            setting.Save(state, view);
            Check(options.HasUnwrittenChanges() && !std::filesystem::exists(path),
                  "The arrangement is taken in memory; the file waits for the exit.");
            Check(!options.WriteFile() && options.FileWrites() == 1, "The exit writes it once.");
            setting.Save(state, view);
            Check(!options.HasUnwrittenChanges(), "An arrangement already saved is not saved again.");
            OptionSettings reloaded(path, assets);
            Check(!reloaded.Load() && reloaded.Values().editor.rowOrder == moved && !reloaded.Values().editor.previewLive,
                  "The moved order and the switch are saved.");
            state.SetRowOrder(EditorRowOrder{});
            view.SetPreviewLive(true);
            EditorLayoutSetting reopened(reloaded, texts);
            reopened.Open(state, view);
            Check(state.RowOrder() == moved && !view.PreviewLive(), "The next editor opens with the saved arrangement.");
            OptionSettings unavailable(folder.Path() / "missing" / "Option.ini", assets);
            EditorLayoutSetting failing(unavailable, texts);
            state.SetStatus({});
            failing.Save(state, view);
            Check(state.Status().Empty() && unavailable.HasUnwrittenChanges() && unavailable.WriteFile().has_value(),
                  "A file that cannot be written fails only at the exit; the editor's status line shows nothing.");
            view.SetPreviewLive(true);
        }

        // A short stress: 300 moves and drops keep the heads' node count and stay quick.
        state.SetRowOrder(EditorRowOrder{});
        view.Build();
        const std::size_t nodes = NodeCount(canvas.Root());
        const auto started = std::chrono::steady_clock::now();
        for (int step = 0; step < 100; ++step)
        {
            alt(step % 2 == 0 ? VK_DOWN : VK_UP);
            press(static_cast<std::size_t>(step % 6));
            hold(gripX, gapY(static_cast<std::size_t>((step * 5) % 7)) + 2);
            release(gripX, gapY(static_cast<std::size_t>((step * 5) % 7)) + 2);
            menu(static_cast<std::size_t>(step % 6));
            InputStateTestAccess::EditKey(input, VK_ESCAPE);
            static_cast<void>(frame());
        }
        const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        InputStateTestAccess::Reset(input);
        static_cast<void>(frame());
        view.Build();
        Check(NodeCount(canvas.Root()) == nodes && canvas.Overlays().OpenCount() == 0,
              "Moving rows again and again keeps the node count.");
        state.SetRowOrder(EditorRowOrder{});
        state.SetStatus({});
        view.Build();
        std::cout << std::format("Editor row order passed ({:.2f} s for 100 moves, drops and menus).", seconds) << std::endl;
    }

    // The window control the editor asks for its pointer. Take reads an Update's request as Run shows it: the last one,
    // or the arrow after an Update that asked for none.
    class PointerWindow final : public IWindowControl
    {
      public:
        WindowResolution ClientSize() const noexcept override { return {1920, 1080}; }
        std::variant<std::vector<WindowResolution>, std::string> DisplayResolutions() const override
        {
            return std::vector<WindowResolution>{};
        }
        std::optional<std::string> SetClientSize(WindowResolution) override
        {
            return "This test window keeps its size.";
        }
        void RequestPointerShape(const PointerShape shape) noexcept override { requested_ = shape; }
        [[nodiscard]] PointerShape Take() noexcept { return std::exchange(requested_, PointerShape::Arrow); }

      private:
        PointerShape requested_{PointerShape::Arrow};
    };

    // The divider under Preview (L6): a drag moves it by 8-pixel steps between 240 and 396 and everything below follows
    // at once; the release settles it and only a settled height is saved. Escape, a release missed away from the
    // window, another view or tab put the settled height back; the Score view keeps it. A double press gives 360, and
    // View → Reset layout gives 360 and the default rows' order. Hovered or dragged, the window's pointer is the
    // up-and-down arrow; anywhere else, in Score, on another tab, under an open menu or after a cancel, the arrow.
    void TestSplit(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                   AudioSystem &audio, const TextCatalog &texts, const BuiltInAssets &assets, PointerWindow &window)
    {
        namespace layout = editor_layout;
        // The pointer the window shows after the last Update.
        PointerShape shown = window.Take();
        const auto frame = [&] {
            const bool leave = view.Update({0, 0, 1, input, audio, {}});
            shown = window.Take();
            return leave;
        };
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        state.ClosePanel();
        state.SetRowOrder(EditorRowOrder{});
        view.SetSplitHeight(DefaultEditorSplitHeight);
        view.Build();
        const auto px = [](const float value) { return static_cast<int>(value * 1.5F); };
        const float middleX = view.FrameLayout().width * .5F;
        const auto dividerY = [&] { return layout::BodyTop + static_cast<float>(view.SplitHeight()); };
        // Presses ten seconds apart, so none is the second of a double click unless asked.
        std::int64_t ticks = 1'000'000'000;
        constexpr std::int64_t Frequency = 10'000'000, Apart = 100'000'000;
        const auto pressAfter = [&](const float y, const std::int64_t after) {
            ticks += after;
            InputStateTestAccess::ClickAt(input, px(middleX), px(y), ticks, Frequency);
            static_cast<void>(frame());
        };
        const auto press = [&](const float y) { pressAfter(y, Apart); };
        const auto hold = [&](const float y) {
            InputStateTestAccess::Hold(input, px(middleX), px(y));
            static_cast<void>(frame());
        };
        const auto release = [&](const float y) {
            InputStateTestAccess::Release(input, px(middleX), px(y));
            static_cast<void>(frame());
            InputStateTestAccess::Reset(input);
            static_cast<void>(frame());
        };
        // The heads form's marks before the row ghost's five: the line, the ring, the grip at rest, hovered, dragged.
        const auto mark = [&](const std::size_t fromEnd) -> const Visual2DNode & {
            const auto &children = FindNode(canvas.Root(), "Compose.Heads")->Children();
            return *children[children.size() - fromEnd];
        };
        // The tab's one state (what a pointer shape would follow) and the marks that show it.
        using Look = EditorComposeTab::SplitState;
        const auto &compose = static_cast<const EditorComposeTab &>(view.TabOf(EditorTab::Compose));
        const auto looks = [&](const Look look) {
            const bool rest = mark(8).IsVisible() == (look == Look::Rest) && compose.Split() == look;
            const bool hovered = mark(7).IsVisible() == (look == Look::Hovered);
            const bool line = mark(10).IsVisible() == (look == Look::Dragged);
            const bool dragged = mark(6).IsVisible() == (look == Look::Dragged) && line;
            const bool ring = mark(9).IsVisible();
            const bool pointer = shown == (look == Look::Rest ? PointerShape::Arrow : PointerShape::ResizeVertical);
            const bool calm = rest && hovered;
            const bool marks = calm && dragged;
            return marks && ring && pointer;
        };
        // The grip and the press area sit on the line at 36 + H, the grip in the middle (Canvas Y up).
        const auto onLine = [&] {
            const Rect grip = mark(8).BoundsInCanvas(), dragged = mark(6).BoundsInCanvas();
            const float middle = 360 - dividerY();
            const bool across = std::abs(grip.x + grip.width * .5F) < .5F;
            const bool centred = across && std::abs(grip.y + grip.height * .5F - middle) < .5F;
            const bool size = std::abs(grip.width - layout::SplitGripWidth) < .5F;
            const bool together = std::abs(dragged.y - grip.y) < .5F;
            const bool ruler = std::abs(view.Places().ruler.y - dividerY()) < .5F;
            const bool placed = centred && size;
            return placed && together && ruler;
        };
        Check(looks(Look::Rest) && onLine(), "At rest the grip is blue-grey on the line at 36 + 360.");
        InputStateTestAccess::Reset(input);
        InputStateTestAccess::Move(input, px(middleX), px(dividerY() + 3));
        static_cast<void>(frame());
        Check(looks(Look::Hovered), "The pointer within 4 of the line makes the grip brand.");
        InputStateTestAccess::Move(input, px(middleX), px(dividerY() + 6));
        static_cast<void>(frame());
        Check(looks(Look::Rest), "Further away it rests again.");

        // A drag: 8-pixel steps at once, clamped at 240 and 396, nothing settled until the release.
        press(dividerY() + 2);
        Check(looks(Look::Dragged), "A press on the divider makes the grip sun with a line across.");
        const float pressY = dividerY() + 2;
        const std::vector<std::pair<float, int>> steps{{3.F, 360},    {5.F, 368},   {29.F, 392},  {-33.F, 328},
                                                        {-300.F, 240}, {250.F, 396}, {-77.F, 280}};
        for (const auto &[travel, expected] : steps)
        {
            hold(pressY + travel);
            Check(view.SplitHeight() == expected && view.SettledSplitHeight() == DefaultEditorSplitHeight && onLine(),
                  std::format("A drag of {} shows {} at once and settles nothing.", travel, expected).c_str());
        }
        Check(looks(Look::Dragged), "The grip stays sun through the drag.");
        release(pressY - 77);
        Check(view.SettledSplitHeight() == 280 && view.SplitHeight() == 280 && onLine(), "The release settles 280.");
        Check(!mark(6).IsVisible() && !mark(10).IsVisible(), "After the release the grip is not sun any more.");

        // What puts the settled height back: Escape, a release missed away from the window, Score, another tab.
        const auto cancels = [&](const std::string &how, const std::function<void()> &cancel) {
            press(dividerY());
            hold(dividerY() + 40);
            Check(view.SplitHeight() == 320, (how + ": the drag shows 320 first.").c_str());
            cancel();
            Check(view.SplitHeight() == 280 && view.SettledSplitHeight() == 280, (how + " puts 280 back.").c_str());
            InputStateTestAccess::Reset(input);
            static_cast<void>(frame());
            hold(dividerY() + 80);
            InputStateTestAccess::Reset(input);
            static_cast<void>(frame());
            Check(view.SplitHeight() == 280, (how + ": the pointer moves nothing afterwards.").c_str());
        };
        cancels("Escape", [&] {
            InputStateTestAccess::Hold(input, px(middleX), px(dividerY() + 40));
            InputStateTestAccess::Hold(input, VK_ESCAPE);
            static_cast<void>(frame());
        });
        cancels("A missed release", [&] {
            InputStateTestAccess::Reset(input);
            static_cast<void>(frame());
        });
        cancels("Score", [&] {
            state.ShowView(ComposeView::Score);
            view.Build();
            state.ShowView(ComposeView::Realtime);
            view.Build();
        });
        cancels("Another tab", [&] {
            state.SelectTab(EditorTab::Audio);
            view.Build();
            state.SelectTab(EditorTab::Compose);
            view.Build();
        });
        // The pointer away from the divider, in Score, on another tab, under an open menu and after a cancel.
        const auto pointerAt = [&](const float y) {
            InputStateTestAccess::Reset(input);
            InputStateTestAccess::Move(input, px(middleX), px(y));
            static_cast<void>(frame());
            return shown;
        };
        Check(pointerAt(dividerY() - 4) == PointerShape::ResizeVertical, "4 above the line the pointer is up-and-down.");
        Check(pointerAt(dividerY() - 6) == PointerShape::Arrow, "6 above it the arrow.");
        state.ShowView(ComposeView::Score);
        view.Build();
        Check(pointerAt(dividerY()) == PointerShape::Arrow, "Score has no divider: the arrow where it was.");
        state.ShowView(ComposeView::Realtime);
        view.Build();
        state.SelectTab(EditorTab::Audio);
        view.Build();
        Check(pointerAt(dividerY()) == PointerShape::Arrow, "Another tab: the arrow where the divider was.");
        state.SelectTab(EditorTab::Compose);
        view.Build();
        Check(pointerAt(dividerY()) == PointerShape::ResizeVertical, "Back on Compose the divider is up-and-down again.");
        // A menu opened over the hovered divider takes the pointer: the arrow until it closes.
        InputStateTestAccess::Chord(input, VK_LMENU, 'V');
        InputStateTestAccess::Move(input, px(middleX), px(dividerY()));
        static_cast<void>(frame());
        Check(canvas.Overlays().OpenCount() == 1 && shown == PointerShape::Arrow, "Under an open menu the arrow.");
        InputStateTestAccess::EditKey(input, VK_ESCAPE);
        static_cast<void>(frame());
        Check(canvas.Overlays().OpenCount() == 0, "Escape closes the View menu.");
        Check(pointerAt(dividerY()) == PointerShape::ResizeVertical, "With the menu closed the divider is up-and-down.");
        // Dragged 40 below the line (outside its press area) it stays up-and-down; Escape gives the arrow at once.
        press(dividerY());
        hold(dividerY() + 40);
        Check(shown == PointerShape::ResizeVertical, "A drag away from the line keeps the up-and-down arrow.");
        InputStateTestAccess::Hold(input, px(middleX), px(dividerY() + 40));
        InputStateTestAccess::Hold(input, VK_ESCAPE);
        static_cast<void>(frame());
        Check(view.SplitHeight() == 280 && shown == PointerShape::Arrow, "Escape cancels the drag and gives the arrow.");
        InputStateTestAccess::Reset(input);
        static_cast<void>(frame());
        Check(shown == PointerShape::Arrow, "With the pointer gone from the window the arrow.");

        // Score keeps H.
        state.ShowView(ComposeView::Score);
        view.Build();
        Check(view.SplitHeight() == 280, "Score keeps the height.");
        state.ShowView(ComposeView::Realtime);
        view.Build();
        Check(view.SplitHeight() == 280 && onLine(), "Realtime after Score shows the height dragged before.");

        // A double press gives 360; two presses apart do not.
        press(dividerY());
        release(dividerY());
        press(dividerY());
        release(dividerY());
        Check(view.SettledSplitHeight() == 280, "Two presses apart change nothing.");
        press(dividerY());
        release(dividerY());
        pressAfter(dividerY(), Frequency / 5);
        release(dividerY());
        Check(view.SettledSplitHeight() == DefaultEditorSplitHeight && onLine(), "A double press gives 360.");

        // View → Reset layout (Alt+V, then its first item) gives 360 and the default order.
        view.SetSplitHeight(MinEditorSplitHeight);
        static_cast<void>(state.MoveRow(EditorPanel::Zones, 0));
        view.Build();
        InputStateTestAccess::Chord(input, VK_LMENU, 'V');
        static_cast<void>(frame());
        Check(canvas.Overlays().OpenCount() == 1, "Alt+V opens the View menu.");
        InputStateTestAccess::EditKey(input, VK_RETURN);
        static_cast<void>(frame());
        InputStateTestAccess::Reset(input);
        static_cast<void>(frame());
        Check(view.SettledSplitHeight() == DefaultEditorSplitHeight && state.RowOrder() == EditorRowOrder{} &&
                  canvas.Overlays().OpenCount() == 0,
              "Reset layout gives 360 and the default rows' order.");

        // Saved when settled, not while dragged; the next editor opens with it.
        {
            const ScopedTestFolder folder(std::filesystem::absolute("build/fixtures"), L"EditorSplit");
            const auto path = folder.Path() / L"Option.ini";
            OptionSettings options(path, assets);
            EditorLayoutSetting setting(options, texts);
            setting.Open(state, view);
            Check(view.SettledSplitHeight() == DefaultEditorSplitHeight, "A new Option.ini opens 360.");
            press(dividerY());
            hold(dividerY() - 80);
            setting.Save(state, view);
            Check(!std::filesystem::exists(path), "A divider being dragged is not saved.");
            release(dividerY());
            setting.Save(state, view);
            Check(!options.WriteFile(), "The exit writes the settled height.");
            OptionSettings reloaded(path, assets);
            Check(!reloaded.Load() && reloaded.Values().editor.splitHeight == 280, "The settled 280 is saved.");
            view.SetSplitHeight(DefaultEditorSplitHeight);
            EditorLayoutSetting reopened(reloaded, texts);
            reopened.Open(state, view);
            Check(view.SettledSplitHeight() == 280, "The next editor opens with 280.");
            view.SetSplitHeight(DefaultEditorSplitHeight);
        }

        // Stress: 1000 drags from the minimum to the maximum and back keep the node count and the frame time.
        view.Build();
        InputStateTestAccess::Reset(input);
        static_cast<void>(frame());
        const std::size_t nodes = NodeCount(canvas.Root());
        press(dividerY());
        const float startY = dividerY();
        double slowest = 0;
        const auto started = std::chrono::steady_clock::now();
        for (int round = 0; round < 1000; ++round)
        {
            const auto before = std::chrono::steady_clock::now();
            hold(startY + (round % 2 == 0 ? -200.0F : 200.0F));
            slowest = std::max(
                slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count());
            Check(view.SplitHeight() == (round % 2 == 0 ? MinEditorSplitHeight : MaxEditorSplitHeight),
                  "Each step lands on an end.");
        }
        const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        release(startY);
        view.Build();
        Check(view.SettledSplitHeight() == DefaultEditorSplitHeight && NodeCount(canvas.Root()) == nodes,
              "1000 drags between the ends keep the node count and settle where released.");
        Check(seconds < 30, "1000 drags between the ends stay quick.");
        std::cout
            << std::format(
                   "Editor divider passed ({:.2f} s for 1000 drags between 240 and 396, slowest frame {:.1f} ms).",
                   seconds, slowest)
            << std::endl;
    }

    // A double press counts only when both presses were taken by the same target: a row's grip or the score's strip
    // pressed twice quickly works twice; a gesture's press then a press on a note does not jump to the note; two
    // presses on a note still do (the divider's double press: TestSplit).
    void TestDoublePress(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                         AudioSystem &audio)
    {
        namespace layout = editor_layout;
        using P = EditorPanel;
        const auto frame = [&] { static_cast<void>(view.Update({0, 0, 1, input, audio, {}})); };
        const auto px = [](const float value) { return static_cast<int>(value * 1.5F); };
        constexpr std::int64_t Frequency = 10'000'000, Quick = Frequency / 5;
        std::int64_t ticks = 5'000'000'000;
        // A left press Quick after the last one (or long after, apart).
        const auto press = [&](const Point at, const bool apart) {
            ticks += apart ? Frequency * 10 : Quick;
            InputStateTestAccess::ClickAt(input, px(at.x), px(at.y), ticks, Frequency);
            frame();
        };
        const auto release = [&](const Point at) {
            InputStateTestAccess::Release(input, px(at.x), px(at.y));
            frame();
            InputStateTestAccess::Reset(input);
            frame();
        };
        const auto hold = [&](const Point at) {
            InputStateTestAccess::Hold(input, px(at.x), px(at.y));
            frame();
        };

        // Two grip drags 0.2 s apart from the same point: both move their row to the top.
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        state.ClosePanel();
        state.SetRowOrder(EditorRowOrder{});
        view.Build();
        // The last head line: Zones's in the default order, then the row above it once Zones moved.
        const Rect first = view.Places().EffectHead(state.RowOrder(), 0);
        const float lines = static_cast<float>(layout::EffectLineCount);
        const Point grip{first.x + layout::HeadGripWidth * .5F, first.y + view.Places().HeadLineHeight() * (lines - .5F)};
        const Point top{grip.x, first.y + 2};
        press(grip, true);
        hold(top);
        release(top);
        press(grip, false);
        hold(top);
        release(top);
        view.Build();
        Check(state.RowAt(0) == P::HitSounds && state.RowAt(1) == P::Zones,
              "Two grip drags 0.2 s apart both move their row.");
        state.SetRowOrder(EditorRowOrder{});

        // Two presses at the rail's bottom 0.2 s apart: both scroll to the score's end.
        state.ShowView(ComposeView::Score);
        state.SelectTool(0);
        state.SelectNotes({});
        Accept(state.Seek(0));
        view.Build();
        const Rect strip = view.Places().scoreStrip, score = view.Places().score;
        const Point rail{strip.x + strip.width * .5F, strip.y + strip.height - strip.width * 2 - 1};
        const auto scroll = [&] { return state.Mode().ScoreScroll().value_or(EditorScoreScroll{}); };
        const auto atEnd = [&] { return scroll().offset + scroll().view >= scroll().content - 1e-6; };
        for (const bool apart : {true, false})
        {
            state.Mode().ScrollScoreView(state, 0);
            view.Build();
            Check(scroll().offset == 0, "The score starts at its top.");
            press(rail, apart);
            release(rail);
            Check(atEnd(),
                  apart ? "A press at the rail's end scrolls to the end." : "So does a second press 0.2 s later.");
        }
        state.Mode().ScrollScoreView(state, 0);
        Accept(state.Seek(0));
        view.Build();

        // A note on the score: the first point a double press would jump from.
        std::optional<Point> note;
        for (float y = score.y + 2; !note && y < score.y + score.height; y += 2)
            for (float x = score.x + 2; !note && x < score.x + score.width; x += 2)
            {
                Accept(state.Mode().ActivateScore(state, {x, y}));
                if (state.TimeMilliseconds() > 0)
                    note = Point{x, y};
                Accept(state.Seek(0));
            }
        if (!note)
            throw std::runtime_error("The score shows a note after the start.");
        state.Mode().ScrollScoreView(state, 0);
        view.Build();
        const auto pressOnce = [&](const bool apart) {
            press(*note, apart);
            release(*note);
            return state.TimeMilliseconds();
        };
        // Alone, then after an Alt press there (a gesture's press): the same, without the jump.
        const double alone = pressOnce(true);
        Accept(state.Seek(0));
        state.SelectNotes({});
        state.Mode().ScrollScoreView(state, 0);
        view.Build();
        ticks += Frequency * 10;
        InputStateTestAccess::ClickAt(input, px(note->x), px(note->y), ticks, Frequency);
        InputStateTestAccess::Hold(input, VK_LMENU);
        frame();
        release(*note);
        const double afterGesture = pressOnce(false);
        Check(afterGesture == alone, "A press right after an Alt press there does not jump to the note.");
        // Two plain presses 0.2 s apart jump to it.
        Accept(state.Seek(0));
        state.SelectNotes({});
        state.Mode().ScrollScoreView(state, 0);
        view.Build();
        static_cast<void>(pressOnce(true));
        Accept(state.Seek(0));
        const double twice = pressOnce(false);
        Check(twice > 0 && twice != alone, "Two presses on a note 0.2 s apart jump to it.");
        std::cout << std::format(
                         "Editor double press passed (note at {:.0f}, {:.0f}: one press {:.1f} ms, two {:.1f} ms).",
                         note->x, note->y, alone, twice)
                  << std::endl;
        state.SelectNotes({});
        Accept(state.Seek(0));
        state.ShowView(ComposeView::Realtime);
        view.Build();
    }

    // Bundle rows (L5), Speed and Zones: a line per kind, one of them the target. A press on another line's empty place
    // only makes it the target; a press on the target's adds a change of its kind at that Beat tick and selects it; +
    // adds the target's kind; choosing a change (its tick on the strip) makes its line the target. The kinds read
    // Scroll, Note and Overall on screen and #ScrollSpeed, #NoteSpeed and #OverallSpeed in the YME.
    void TestBundleRows(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                        AudioSystem &audio, const TextCatalog &texts)
    {
        namespace layout = editor_layout;
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        state.ClosePanel();
        Accept(state.SetDivision(16));
        Accept(state.Seek(0));
        view.Build();
        const auto &places = view.Places();
        const auto pressAt = [&](const float x, const float y) { PressAt(canvas, view, input, audio, {x - 640, 360 - y}); };
        const auto pressHead = [&](const EditorPanel row) {
            // On the head's first line (a bundle row's first kind).
            const Rect head = places.EffectHead(state.RowOrder(), state.RowIndex(row));
            pressAt(head.x + 40, head.y + places.HeadLineHeight() * .5F);
        };
        const auto axis = EditorTimeAxis::Realtime(state.Document().Timeline(), state.Score().realtimeZoom,
                                                   view.Places().ruler.x + layout::TimeAxisNowOffset, state.TimeMilliseconds());
        const auto xOf = [&](const MusicalPosition at) { return axis.X(state.Document().Timeline().Compile(at)); };
        const Rect &graph = places.graph;
        const auto lineY = [&](const std::size_t line) { return graph.y + graph.height * (static_cast<float>(line) + .5F) / 3; };
        const auto &commands = state.Document().Effects().commands;
        const auto count = [&](const EffectCommandType type) {
            return std::ranges::count_if(commands, [type](const EffectCommand &command) { return command.Type() == type; });
        };
        const auto added = [&](const EffectCommandType type, const MusicalPosition at) {
            return std::ranges::any_of(commands, [&](const EffectCommand &command) {
                return command.Type() == type && command.position == at;
            });
        };

        pressHead(EditorPanel::ScrollSpeed);
        Check(state.Row() == EditorPanel::ScrollSpeed, "The Speed head chooses the Speed row.");
        const auto total = commands.size();
        const auto notes = count(EffectCommandType::NoteSpeed), scrolls = count(EffectCommandType::ScrollSpeed);
        const MusicalPosition noteAt{1, {1, 2}}, scrollAt{1, {3, 4}};
        // Note is not the target yet: the first press only makes it the target.
        pressAt(xOf(noteAt), lineY(1));
        Check(commands.size() == total, "A press on another line's empty place only makes it the target.");
        pressAt(xOf(noteAt), lineY(1));
        Check(count(EffectCommandType::NoteSpeed) == notes + 1 && added(EffectCommandType::NoteSpeed, noteAt),
              "A press on the target line adds a change of its kind at that Beat tick.");
        Check(state.ListAnchor().has_value() && commands[*state.ListAnchor()].Type() == EffectCommandType::NoteSpeed,
              "The added change is selected.");
        // Overall: the first press makes it the target, the second adds an Overall change; then Note again.
        const MusicalPosition overallAt{2, {}};
        pressAt(xOf(overallAt), lineY(2));
        Check(commands.size() == total + 1, "The first press on Overall only makes it the target.");
        pressAt(xOf(overallAt), lineY(2));
        Check(count(EffectCommandType::OverallSpeed) == 1 && added(EffectCommandType::OverallSpeed, overallAt),
              "The second adds an Overall change there.");
        pressAt(xOf({1, {1, 8}}), lineY(1));
        Check(commands.size() == total + 2, "A press on Note makes it the target again and adds nothing.");
        Accept(state.Seek(state.Document().Timeline().Compile({2, {1, 4}}).count() / 1000.0));
        view.Build();
        const Rect &list = places.list;
        const float headY = list.y + layout::ListHeaderHeight * .5F;
        const auto pressAdd = [&] { pressAt(list.x + list.width - 4 - 56 - 12, headY); };
        pressAdd();
        Check(count(EffectCommandType::NoteSpeed) == notes + 2, "+ adds the target's kind.");
        Accept(state.Seek(0));
        view.Build();
        // Scroll: once to make it the target, once to add.
        pressAt(xOf(scrollAt), lineY(0));
        Check(count(EffectCommandType::ScrollSpeed) == scrolls, "The first press on Scroll only makes it the target.");
        pressAt(xOf(scrollAt), lineY(0));
        Check(added(EffectCommandType::ScrollSpeed, scrollAt), "The second adds a Scroll change there.");
        // Choosing the Note change by its tick on the strip makes Note the target again: + adds Note.
        pressAt(xOf(noteAt), places.strip.y + places.strip.height * .5F);
        Check(state.ListAnchor().has_value() && commands[*state.ListAnchor()].Type() == EffectCommandType::NoteSpeed,
              "The strip's tick selects the Note change.");
        Accept(state.Seek(state.Document().Timeline().Compile({2, {3, 4}}).count() / 1000.0));
        view.Build();
        const auto notesNow = count(EffectCommandType::NoteSpeed);
        pressAdd();
        Check(count(EffectCommandType::NoteSpeed) == notesNow + 1, "Choosing a change makes its line the target.");

        // Zones: Highlight becomes the target, then its press adds On where it is off.
        Accept(state.Seek(0));
        pressHead(EditorPanel::Zones);
        view.Build();
        const MusicalPosition highlightAt{1, {1, 4}};
        const auto highlights = count(EffectCommandType::Highlight);
        pressAt(xOf(highlightAt), lineY(1));
        Check(count(EffectCommandType::Highlight) == highlights, "The first press on Highlight only makes it the target.");
        pressAt(xOf(highlightAt), lineY(1));
        const auto highlight = std::ranges::find_if(commands, [&](const EffectCommand &command) {
            return command.Type() == EffectCommandType::Highlight && command.position == highlightAt;
        });
        Check(highlight != commands.end() && highlight->beginValue >= .5, "The Highlight line adds On where it is off.");

        // Short stress: 200 presses moving the target between Syncopation and Bar lines add nothing and make no nodes.
        const std::size_t nodes = NodeCount(canvas.Root()), zoneTotal = commands.size();
        const auto swing = std::chrono::steady_clock::now();
        for (int press = 0; press < 200; ++press)
            pressAt(xOf({2, {1, 2}}), lineY(press % 2 == 0 ? 0 : 2));
        const auto swingMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - swing).count();
        Check(commands.size() == zoneTotal && NodeCount(canvas.Root()) == nodes,
              "Moving the target adds no change and no node.");

        // On screen Scroll, Note and Overall; in the YME #ScrollSpeed, #NoteSpeed and #OverallSpeed.
        const auto &kinds = Editor(texts).effectTypes;
        Check(kinds[3] == L"Scroll" && kinds[2] == L"Note" && kinds[9] == L"Overall",
              "The speed kinds read Scroll, Note and Overall.");
        const std::string yme = ChartEditor::WriteEffects(state.Document().Effects());
        Check(yme.find("#ScrollSpeed,") != std::string::npos && yme.find("#NoteSpeed,") != std::string::npos,
              "The YME names the speeds #ScrollSpeed and #NoteSpeed.");
        const auto parsed = ChartParser{}.ParseEffect(yme);
        Check(parsed.Succeeded() && parsed.document.commands.size() == commands.size(), "The YME reads back.");
        // The YME groups changes by section: compare the kinds and places as sets.
        const auto kindsAndPlaces = [](const std::vector<EffectCommand> &all) {
            std::vector<std::pair<int, std::string>> keys;
            for (const auto &command : all)
                keys.emplace_back(static_cast<int>(command.Type()),
                                  std::to_string(command.position.measure) + ":" + Fraction(command.position.fraction));
            std::ranges::sort(keys);
            return keys;
        };
        Check(kindsAndPlaces(parsed.document.commands) == kindsAndPlaces(commands),
              "Each change keeps its kind and place over the YME.");
        // The six changes this test added go again.
        for (int edit = 0; edit < 6; ++edit)
            state.Undo();
        Check(commands.size() == total, "Undo takes the added changes back.");

        // The heads: Speed and Zones take a line per kind, each named after the caption with its value. A press on a
        // head line chooses the row and makes that kind the target (a press on its graph line then adds at once).
        state.ClosePanel();
        Accept(state.Seek(0));
        view.Build();
        const float line = places.HeadLineHeight();
        const auto headLine = [&](const EditorPanel row, const std::size_t index) {
            const Rect head = places.EffectHead(state.RowOrder(), state.RowIndex(row));
            return Rect{head.x, head.y + line * static_cast<float>(index), head.width, line};
        };
        auto *heads = FindNode(canvas.Root(), "Compose.Heads");
        if (heads == nullptr)
            throw std::runtime_error("The heads are missing.");
        // Whether a shown label of the heads with text stands on the line at (other heads may show the same text).
        const auto labelIn = [&](const Rect at, const std::wstring_view text) {
            std::vector<const Visual2DNode *> stack{heads};
            while (!stack.empty())
            {
                const Visual2DNode *node = stack.back();
                stack.pop_back();
                const auto *label = node->Name() == "Label" ? node->GetComponent<TextVisualComponent>() : nullptr;
                if (label != nullptr && node->IsVisible() && label->Text() == text)
                {
                    const Rect bounds = node->BoundsInCanvas();
                    const float middle = 360 - (bounds.y + bounds.height * .5F);
                    if (middle > at.y && middle < at.y + at.height)
                        return true;
                }
                for (const auto &child : node->Children())
                    stack.push_back(child.get());
            }
            return false;
        };
        const std::array<std::pair<EditorPanel, std::string_view>, 6> names{{
            {EditorPanel::ScrollSpeed, "Editor.effectTypes.3"},
            {EditorPanel::ScrollSpeed, "Editor.effectTypes.2"},
            {EditorPanel::ScrollSpeed, "Editor.effectTypes.9"},
            {EditorPanel::Zones, "Editor.zoneSyncopation"},
            {EditorPanel::Zones, "Editor.zoneHighlight"},
            {EditorPanel::Zones, "Editor.zoneBarLines"},
        }};
        for (std::size_t index = 0; index < names.size(); ++index)
            Check(labelIn(headLine(names[index].first, index % 3), texts.Get(names[index].second)),
                  "Each kind of Speed and Zones is named on its own head line.");
        Check(labelIn(headLine(EditorPanel::ScrollSpeed, 0), texts.Get("Editor.channelScrollSpeed")) &&
                  labelIn(headLine(EditorPanel::Zones, 0), texts.Get("Editor.channelZones")),
              "The caption stands on the row's first line.");
        const auto speedAt = [&](const EffectCommandType type) {
            const auto track = BuildAutomationTrack(state.Document(), type, {}, true);
            const double value = TrackValueAt(track, state.DisplayValues(), Microseconds(state.TimeMilliseconds()), 1);
            return std::format(L"{:.2f}", value);
        };
        Check(labelIn(headLine(EditorPanel::ScrollSpeed, 0), speedAt(EffectCommandType::ScrollSpeed)) &&
                  labelIn(headLine(EditorPanel::ScrollSpeed, 1), speedAt(EffectCommandType::NoteSpeed)) &&
                  labelIn(headLine(EditorPanel::ScrollSpeed, 2), speedAt(EffectCommandType::OverallSpeed)),
              "Each speed line shows its value at the cursor.");
        const auto pressLine = [&](const EditorPanel row, const std::size_t index) {
            const Rect at = headLine(row, index);
            pressAt(at.x + 40, at.y + at.height * .5F);
        };
        // Adds a change on graph line `index` at `at` with one press when that line is the target.
        const auto addsAtOnce = [&](const std::size_t index, const EffectCommandType type, const MusicalPosition at) {
            const auto before = count(type);
            pressAt(xOf(at), lineY(index));
            return count(type) == before + 1 && added(type, at);
        };
        const auto headTotal = commands.size();
        pressHead(EditorPanel::Timing);
        pressLine(EditorPanel::ScrollSpeed, 1);
        Check(state.Row() == EditorPanel::ScrollSpeed && commands.size() == headTotal,
              "A press on the Note head line chooses Speed and adds nothing.");
        Check(addsAtOnce(1, EffectCommandType::NoteSpeed, {1, {1, 8}}), "It makes Note the target.");
        pressLine(EditorPanel::ScrollSpeed, 2);
        Check(state.Row() == EditorPanel::ScrollSpeed && addsAtOnce(2, EffectCommandType::OverallSpeed, {1, {3, 8}}),
              "The Overall head line makes Overall the target.");
        pressLine(EditorPanel::ScrollSpeed, 0);
        Check(addsAtOnce(0, EffectCommandType::ScrollSpeed, {1, {5, 8}}), "The Scroll head line makes Scroll the target.");
        pressLine(EditorPanel::Zones, 2);
        Check(state.Row() == EditorPanel::Zones && addsAtOnce(2, EffectCommandType::MeasureLineVisible, {1, {1, 8}}),
              "The Bar lines head line chooses Zones and makes bar lines the target.");
        pressLine(EditorPanel::Zones, 1);
        Check(addsAtOnce(1, EffectCommandType::Highlight, {1, {3, 8}}), "The Highlight head line makes it the target.");

        // Short stress: 600 presses going round the six head lines add nothing and make no nodes. One round first, so
        // that the count is taken where the presses end (every row and target drawn once).
        const auto pressRound = [&](const int presses) {
            for (int press = 0; press < presses; ++press)
                pressLine(press % 2 == 0 ? EditorPanel::ScrollSpeed : EditorPanel::Zones,
                          static_cast<std::size_t>(press / 2 % 3));
        };
        pressRound(6);
        const std::size_t headNodes = NodeCount(canvas.Root()), headChanges = commands.size();
        const auto lap = std::chrono::steady_clock::now();
        pressRound(600);
        const auto roundMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - lap).count();
        Check(commands.size() == headChanges && NodeCount(canvas.Root()) == headNodes,
              "Pressing head lines again and again adds no change and no node.");
        for (int edit = 0; edit < 5; ++edit)
            state.Undo();
        Check(commands.size() == total, "Undo takes the head lines' changes back.");
        state.ClosePanel();
        pressHead(EditorPanel::Timing);
        view.Build();
        std::cout << "Editor bundle rows: target by press, add on the target, +, chosen change, Overall, Zones, head "
                     "lines, texts and YME round trip passed; 200 target presses in "
                  << swingMs << " ms, 600 head line presses in " << roundMs << " ms." << std::endl;
    }

    // The score's strip and Alt+drag in the editor view (L9): the wheel on the strip scrolls a row, a press on the rail
    // brings the thumb's middle there and a drag follows the pointer, Alt+drag moves the view and an Alt tap does not, the
    // zoom buttons step and stop at the ends, Ctrl+wheel zooms; none of them moves the cursor. The strip and the buttons
    // go with the Score view.
    void TestScoreStrip(Visual2DCanvas &canvas, EditorView &view, EditorWorkspace &state, InputState &input,
                        AudioSystem &audio)
    {
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Score);
        state.ClosePanel();
        state.SelectTool(0);
        state.SelectNotes({});
        Accept(state.Seek(0));
        view.Build();
        const auto frame = [&] { static_cast<void>(view.Update({0, 0, 1, input, audio, {}})); };
        const auto quiet = [&] {
            InputStateTestAccess::Reset(input);
            frame();
        };
        const auto window = [](const float value) { return static_cast<int>(value * 1.5F); };
        const Rect strip = view.Places().scoreStrip, score = view.Places().score;
        auto *stripNode = FindNode(canvas.Root(), "Compose.Strip");
        auto *form = FindNode(canvas.Root(), "Compose.Form");
        Visual2DNode *plus = form != nullptr ? NodeWithText(*form, "Button", L"+") : nullptr;
        Visual2DNode *minus = form != nullptr ? NodeWithText(*form, "Button", L"−") : nullptr;
        if (stripNode == nullptr || plus == nullptr || minus == nullptr)
            throw std::runtime_error("The score's strip and zoom buttons are missing.");
        Check(stripNode->IsVisible() && plus->IsVisible(), "Score shows its strip and zoom buttons.");
        const auto scroll = [&] {
            const auto shown = state.Mode().ScoreScroll();
            if (!shown)
                throw std::runtime_error("The score reports its scroll once drawn.");
            return *shown;
        };
        const double time = state.TimeMilliseconds();
        const std::size_t notes = state.Document().Notes().size();
        const int stripX = window(strip.x + strip.width * .5F);

        InputStateTestAccess::WheelAt(input, -1, stripX, window(strip.y + 100));
        frame();
        quiet();
        Check(scroll().offset == scroll().row && state.TimeMilliseconds() == time, "The wheel on the strip scrolls a row.");
        // The rail's bottom: the thumb's middle comes there (the view's end); a drag up follows the pointer.
        const float railBottom = strip.y + strip.height - strip.width * 2;
        InputStateTestAccess::Click(input, stripX, window(railBottom - 1));
        frame();
        const auto bottom = scroll();
        Check(bottom.offset + bottom.view >= bottom.content - 1e-6, "A press at the rail's end shows the score's end.");
        InputStateTestAccess::Hold(input, stripX, window(strip.y));
        frame();
        InputStateTestAccess::Release(input, stripX, window(strip.y));
        frame();
        quiet();
        Check(scroll().offset == 0 && state.TimeMilliseconds() == time, "Dragging the thumb up brings the view back.");

        // Alt+drag 90 up moves the view 90 down the score; an Alt tap on empty score space leaves it and the notes.
        const int x = window(score.x + score.width * .5F), y = window(score.y + 300);
        InputStateTestAccess::Click(input, x, y);
        InputStateTestAccess::Hold(input, VK_LMENU);
        frame();
        InputStateTestAccess::Hold(input, x, window(score.y + 210));
        frame();
        InputStateTestAccess::Release(input, x, window(score.y + 210));
        frame();
        quiet();
        Check(std::abs(scroll().offset - 90) < 1e-3 && state.TimeMilliseconds() == time, "Alt+drag moves the view.");
        InputStateTestAccess::Click(input, x, y);
        InputStateTestAccess::Hold(input, VK_LMENU);
        frame();
        InputStateTestAccess::Release(input, x, y);
        frame();
        quiet();
        Check(std::abs(scroll().offset - 90) < 1e-3 && state.Document().Notes().size() == notes,
              "An Alt tap neither moves the view nor places a note.");
        Check(state.TimeMilliseconds() == time, "An Alt tap does not move the cursor.");

        // + to 300% and no further, − to 50%, Ctrl+wheel back toward 100%.
        for (int i = 0; i < 4; ++i)
            PressNode(canvas, view, input, audio, *plus);
        Check(scroll().view == score.height / 3 && !scroll().zoomIn, "+ stops at 300%.");
        Check(!plus->IsEnabled() && minus->IsEnabled(), "At 300% + is off.");
        for (int i = 0; i < 6; ++i)
            PressNode(canvas, view, input, audio, *minus);
        Check(scroll().view == score.height * 2 && !minus->IsEnabled(), "− stops at 50%.");
        InputStateTestAccess::WheelAt(input, 1, x, y);
        InputStateTestAccess::Hold(input, VK_LCONTROL);
        frame();
        quiet();
        Check(scroll().view == score.height / .75F && state.TimeMilliseconds() == time, "Ctrl+wheel zooms the score.");
        state.ShowView(ComposeView::Realtime);
        view.Build();
        Check(!stripNode->IsVisible() && !plus->IsVisible(), "Realtime has no strip.");
        state.ShowView(ComposeView::Score);
        view.Build();
        Check(scroll().view == score.height / .75F, "The zoom stays over a trip to Realtime.");
        while (scroll().view != score.height)
            PressNode(canvas, view, input, audio, *plus);
        state.ShowView(ComposeView::Realtime);
        view.Build();
        // Through the view a long note's skin parts reach the chart's surface turned across the lane (L9b).
        state.ShowView(ComposeView::Score);
        Accept(state.AddNote({1, {}}, static_cast<int>(TaikoNoteType::Roll), MusicalPosition{1, {1, 2}}));
        view.Build();
        std::vector<DrawPacket> chart;
        if (auto *node = FindNode(canvas.Root(), "Compose.Chart"))
            if (auto *drawn = node->GetComponent<EditorVisual>())
                drawn->AppendDrawPackets(chart);
        Check(std::ranges::any_of(chart, [](const DrawPacket &packet) {
                  const auto *image = std::get_if<ImagePacket>(&packet.content);
                  return image != nullptr && image->quarterTurns == 1;
              }), "The score's long notes reach the surface as turned skin pictures.");
        state.Undo();
        state.ShowView(ComposeView::Realtime);
        view.Build();
        std::cout << "Editor score strip: wheel, rail press and drag, Alt+drag, Alt tap, zoom buttons, Ctrl+wheel, "
                     "turned long notes passed."
                  << std::endl;
    }

    // The footer's buttons run when released over them.
    void TestFooterControls(EditorView &view, EditorWorkspace &state, InputState &input,
                            AudioSystem &audio, const float fasterX, const float rateY)
    {
        {
            // A press on + that is released away from it runs nothing.
            const int pressX = static_cast<int>(fasterX * 1.5F), pressY = static_cast<int>(rateY * 1.5F);
            InputStateTestAccess::Click(input, pressX, pressY);
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
            InputStateTestAccess::Release(input, pressX, pressY - 150);
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
            InputStateTestAccess::Reset(input);
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
            Check(state.PlaybackRate() == 1.0, "A press released outside the button runs nothing.");
        }
        std::cout << "Editor footer: a press released outside runs nothing passed." << std::endl;
    }
} // namespace

static void TestEditorShortcutsWhileTyping()
{
    InputState input;
    InputStateTestAccess::Chord(input, VK_LCONTROL, 'Z');
    if (EditorShortcut(input, false) != EditorMenuAction::Undo || EditorShortcut(input, true))
        throw std::runtime_error("Ctrl+Z undoes the chart only while no field has the keys.");
    InputStateTestAccess::Chord(input, VK_LCONTROL, 'V');
    if (EditorShortcut(input, false) != EditorMenuAction::Paste || EditorShortcut(input, true))
        throw std::runtime_error("Ctrl+V pastes into the chart only while no field has the keys.");
    InputStateTestAccess::Chord(input, VK_LCONTROL, 'L');
    if (EditorShortcut(input, false) != EditorMenuAction::Reload || EditorShortcut(input, true))
        throw std::runtime_error("Ctrl+L reloads the chart only while no field has the keys.");
    InputStateTestAccess::Chord(input, VK_LCONTROL, 'S');
    if (EditorShortcut(input, true) != EditorMenuAction::Save)
        throw std::runtime_error("Ctrl+S saves even while a field has the keys.");
    InputStateTestAccess::Key(input, 'Z');
    if (EditorShortcut(input, false))
        throw std::runtime_error("A key without Ctrl is no shortcut.");
    std::cout << "Editor shortcuts: Ctrl+C/V/Z/L wait for a field, Ctrl+S does not." << std::endl;
}

int main(int argc, char** argv)
{
    ReportTestFailuresWithoutWindows();
    try
    {
        // The runner's own assets, for the tests below that take them; the tests above make their own.
        const BuiltInAssets assets = InstallTestAssets();
        constexpr std::string_view ContractOption = "--contract-test=";
        if (argc > 1 && std::string_view(argv[1]).starts_with(ContractOption))
        {
            // On the heap: main's stack is near its limit.
            const auto contractSkin = std::make_unique<const SkinSetSelection>(assets);
            // Reaching the next line means the call returned: the runner expects the process to have ended.
            Check(BreakEditorContract(*contractSkin, std::string_view(argv[1]).substr(ContractOption.size())),
                  "A contract test must name a known case.");
            return 0;
        }
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: the test's stack is near its limit.
        const UiTheme &theme = *themeOwner;
        TestEditorMenu();
        TestEditorShortcutsWhileTyping();
        TestEditorTextFieldFonts();
        TestEditorPlayback();
        TestEditorMetronome();
        TestSpectrumCache();

        PatternDocument pattern;
        pattern.baseBpm = 120;
        pattern.patternOffsetMilliseconds = -500;
        SkinSetSelection skin{assets};
        // On the heap: main's stack is near its limit (Debug borrow checks make the workspace larger).
        const auto rangeOwner =
            std::make_unique<EditorWorkspace>(skin, CreateEditorMode("Taiko"), MakeEditorPtr(pattern));
        EditorWorkspace &range = *rangeOwner;
        Accept(range.AddNote({0, {}}, 1));
        Accept(range.AddNote({1, {}}, 2));
        Check(range.TimelineRangeMilliseconds() == std::pair{-500.0, 3500.0},
              "Without music the timeline runs from the first note to the measure after the last note's.");
        TestEditorWithoutMusic(skin);

        // The test song (not in Git) shares the development Songs folder with other local songs.
        const auto repo = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
        const auto songsRoot = repo / "Client/Assets/Songs";
        constexpr std::string_view BuiltInSong = "Takahashi yoko - Angel Dream Handshaking";
        RunEditorAudioAnalysisIntegrationTests(
            songsRoot / utf8::PathFromUtf8Lossy(BuiltInSong) / "Music/angel dream hand shaking.mp3",
            repo / "YOUMU.Assets/Assets/Skins/Default Skin");
        // Default regressions use the built-in song. An arbitrary local song
        // can exceed the analysis budget in an unoptimized build.
        // An explicit filter still exercises the requested local song.
        const auto songs = SongCatalog{}.Load(songsRoot);
        const std::string_view filter = argc > 1 ? std::string_view{argv[1]} : BuiltInSong;
        const auto songIt = std::ranges::find_if(songs.songs, [&](const auto &item) {
            return utf8::GenericPathToUtf8Lossy(item.metadataPath).find(filter) != std::string::npos;
        });
        Check(songIt != songs.songs.end() && !songIt->patterns.empty(), "Requested timing song is missing.");
        const auto &song = *songIt;
        TestEditorPlaybackWithFmod(song.audioPath);
        const auto &selected = song.patterns.front();
        GameplayLaunchRequest launch = LaunchRequestOf(song, selected);
        launch.songsRoot = songsRoot;
        {
            AudioSystem previewAudio;
            AudioConfig config;
            config.preferredBackend = AudioOutputBackend::NoSound;
            std::string error;
            Check(Done(previewAudio.Initialize(config, TestAudioMiddleware().backend, CountClipLoads), error), error.c_str());
            auto clip = Made(previewAudio.LoadSound(song.audioPath, AudioLoadMode::StreamAsync), error);
            Check(clip != nullptr, error.c_str());
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            auto state = clip->Poll();
            while (state == AudioClipStatus{AudioClipLoadState::Loading} && std::chrono::steady_clock::now() < deadline)
            {
                previewAudio.Update();
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                state = clip->Poll();
            }
            Check(state == AudioClipStatus{AudioClipLoadState::Ready}, "Async MP3 never became ready");
            auto voice = Made(clip->Play({}, nullptr), error);
            Check(voice != nullptr, "Ready async stream must play");
            voice.reset();
            clip.reset();

            AudioPlaybackManager playback;
            SongPreviewController preview(playback);
            preview.Initialize(previewAudio);
            // The preview follows a song by its audio path, as song select and the title player drive it.
            const std::filesystem::path missing = song.audioPath / "not-a-file";
            std::filesystem::path focused = song.audioPath;
            bool resume = true;
            previewLoadCalls = 0;
            const auto poll = [&] {
                previewAudio.Update();
                playback.Update();
                preview.SyncTrack(focused, resume, 0);
                static_cast<void>(preview.UpdatePreviewAudio(.02, SongPreviewController::EndBehavior::Repeat));
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            };
            const auto awaitVoice = [&] {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
                do { poll(); } while (!playback.PlaybackCount() && std::chrono::steady_clock::now() < deadline);
                Check(playback.PlaybackCount() == 1, "Prepared preview must start one managed voice");
            };
            const auto awaitPosition = [&](const std::uint64_t beyond) {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
                do { poll(); } while (preview.State().PositionMicroseconds() <= beyond && std::chrono::steady_clock::now() < deadline);
                return preview.State().PositionMicroseconds() > beyond;
            };
            awaitVoice();
            Check(previewLoadCalls == 1, "Focused ready preview must not reload");
            Check(preview.State().IsPlaying() && preview.State().DurationMicroseconds().value_or(0) > 2'000'000,
                  "An opened song plays and reports its length");
            Check(awaitPosition(0), "A playing song advances its position");

            resume = false;
            preview.Pause();
            const auto paused = preview.State().PositionMicroseconds();
            for (int i = 0; i < 20; ++i) poll();
            Check(preview.State().Transport() == MusicTransport::Paused && preview.State().PositionMicroseconds() == paused &&
                      playback.PlaybackCount() == 1,
                  "Pause keeps the voice and its position without resuming on the title");
            const auto middle = *preview.State().DurationMicroseconds() / 2;
            preview.Seek(middle);
            for (int i = 0; i < 20; ++i) poll();
            Check(preview.State().PositionMicroseconds() == middle && playback.PlaybackCount() == 1 && previewLoadCalls == 1,
                  "Seeking a paused song moves it in place without reopening the file");
            preview.Play();
            Check(awaitPosition(middle), "A seeked song resumes from the new position");
            preview.Stop();
            for (int i = 0; i < 20; ++i) poll();
            Check(preview.State().Transport() == MusicTransport::Stopped && preview.State().PositionMicroseconds() == 0 &&
                  playback.PlaybackCount() == 1, "Stop rewinds and keeps the voice ready without reopening the file");
            Check(previewLoadCalls == 1, "Stop rewinds and keeps the voice ready without reopening the file");
            resume = true;
            Check(awaitPosition(0) && previewLoadCalls == 1, "Song select resumes a stopped song in place");
            preview.RestartTrack();
            Check(preview.State().PositionMicroseconds() == 0 && previewLoadCalls == 1,
                  "Restarting the same song rewinds it without reopening the file");

            // The end of a song: the title is told so it can step on; song select starts it over.
            const auto nearEnd = *preview.State().DurationMicroseconds() - 300'000;
            // Report: true once the song played out. Repeat: true once it was reopened from the start.
            const auto awaitEnd = [&](const SongPreviewController::EndBehavior behavior) {
                const auto loads = previewLoadCalls;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
                while (std::chrono::steady_clock::now() < deadline)
                {
                    previewAudio.Update();
                    playback.Update();
                    if (preview.UpdatePreviewAudio(.02, behavior))
                        return true;
                    if (previewLoadCalls > loads)
                        return true;
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
                return false;
            };
            preview.Seek(nearEnd);
            Check(awaitEnd(SongPreviewController::EndBehavior::Report) &&
                      preview.State().Transport() == MusicTransport::Stopped && playback.PlaybackCount() == 0,
                  "A song that plays out reports its end once and stops");
            preview.RestartTrack();
            awaitVoice();
            Check(previewLoadCalls == 2, "Restarting a song that played out reopens it once");
            preview.Seek(nearEnd);
            Check(awaitEnd(SongPreviewController::EndBehavior::Repeat) && preview.State().IsPlaying() &&
                  preview.State().PositionMicroseconds() == 0,
                  "Song select starts a song that played out again from its beginning");
            Check(previewLoadCalls == 3, "Song select starts a song that played out again from its beginning");
            awaitVoice();

            focused = missing;
            for (int i = 0; i < 100; ++i) poll();
            Check(previewLoadCalls == 4 && preview.TrackFailed(), "Failed preview must not reopen its file every Update");
            focused = song.audioPath;
            awaitVoice();
            Check(previewLoadCalls == 5, "Changing selection must allow preview loading again");
            preview.ReleaseAudio();
            Check(playback.PlaybackCount() == 0 && preview.CurrentTrack() == song.audioPath &&
                      preview.State().Transport() == MusicTransport::Stopped,
                  "Leaving for play or the editor releases the voice but keeps the song");
            awaitVoice();
            Check(previewLoadCalls == 6, "Returning to song select reopens the released song");
            preview.StopPreviewAudio();
            Check(playback.PlaybackCount() == 0 && !preview.CurrentTrack(), "Stopping preview must stop its own voice");
            // A song without a sound (the YMM names none, or its file is gone) after one that has it.
            preview.SyncTrack(song.audioPath, false, 0);
            Check(preview.CurrentTrack() == song.audioPath, "The song with a sound is the current one");
            preview.SyncTrack(std::nullopt, true, 0);
            Check(!preview.CurrentTrack() && !preview.TrackFailed() &&
                      preview.State().Transport() == MusicTransport::Stopped,
                  "A song without a sound leaves nothing to play and is no failure");
            for (int i = 0; i < 10; ++i) static_cast<void>(preview.UpdatePreviewAudio(.02, SongPreviewController::EndBehavior::Repeat));
            preview.Shutdown();

            // Song select's preview position: a new song starts there, a repeat goes back there, another chart of the
            // same audio goes on playing, a position past the end plays from the beginning.
            SongPreviewController starts(playback);
            starts.Initialize(previewAudio);
            const auto copyFolder = std::filesystem::temp_directory_path() / "YOUMUPreviewStart";
            std::filesystem::create_directories(copyFolder);
            const auto other = copyFolder / song.audioPath.filename();
            std::filesystem::copy_file(song.audioPath, other, std::filesystem::copy_options::overwrite_existing);
            std::filesystem::path track = song.audioPath;
            std::uint64_t start = 2'000'000;
            const auto step = [&](const SongPreviewController::EndBehavior behavior) {
                previewAudio.Update();
                playback.Update();
                starts.SyncTrack(track, true, start);
                const bool ended = starts.UpdatePreviewAudio(.02, behavior);
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                return ended;
            };
            // Until the current song's voice plays past its start (the seek is prepared and time counts again).
            const auto awaitPlaying = [&](const std::uint64_t from) {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
                while (std::chrono::steady_clock::now() < deadline)
                {
                    static_cast<void>(step(SongPreviewController::EndBehavior::Repeat));
                    if (starts.State().PositionMicroseconds() > from)
                        return true;
                }
                return false;
            };
            previewLoadCalls = 0;
            static_cast<void>(step(SongPreviewController::EndBehavior::Repeat));
            Check(starts.State().IsPlaying() && starts.State().PositionMicroseconds() == 2'000'000,
                  "A new song starts at the chart's preview position");
            Check(awaitPlaying(2'000'000) && previewLoadCalls == 1, "The song plays on from its preview position");
            const std::uint64_t duration = starts.State().DurationMicroseconds().value_or(0);

            // Another chart of the same audio: no jump, no reopening; its position is kept for the next start.
            start = 5'000'000;
            const auto before = starts.State().PositionMicroseconds();
            for (int i = 0; i < 10; ++i) static_cast<void>(step(SongPreviewController::EndBehavior::Repeat));
            const auto after = starts.State().PositionMicroseconds();
            Check(after >= before && after < 4'000'000 && previewLoadCalls == 1,
                  "Another chart of the same audio goes on playing where it is");
            starts.Seek(duration - 300'000);
            const auto repeatDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            while (previewLoadCalls == 1 && std::chrono::steady_clock::now() < repeatDeadline)
                static_cast<void>(step(SongPreviewController::EndBehavior::Repeat));
            Check(previewLoadCalls == 2 && starts.State().IsPlaying() &&
                      starts.State().PositionMicroseconds() == 5'000'000,
                  "At its end the song repeats from the chosen chart's preview position");
            Check(awaitPlaying(5'000'000), "The repeat plays on from the preview position");

            // A chart without a preview position, on another song: it starts at the beginning.
            track = other;
            start = 0;
            static_cast<void>(step(SongPreviewController::EndBehavior::Repeat));
            Check(starts.CurrentTrack() == other && starts.State().PositionMicroseconds() == 0,
                  "A chart without a preview position starts at the beginning");
            Check(awaitPlaying(0) && previewLoadCalls == 3,
                  "A chart without a preview position starts at the beginning");

            // A position past the song's end: the song plays from the beginning (and the game log says so).
            track = song.audioPath;
            start = duration + 10'000'000;
            // Until the song opens its length is unknown and the transport holds the asked position.
            const auto openDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            do
                static_cast<void>(step(SongPreviewController::EndBehavior::Repeat));
            while (!starts.State().DurationMicroseconds() && std::chrono::steady_clock::now() < openDeadline);
            Check(starts.State().DurationMicroseconds() && starts.State().PositionMicroseconds() < 1'000'000,
                  "A preview position past the end plays the song from the beginning");
            Check(awaitPlaying(0) && starts.State().PositionMicroseconds() < 1'000'000 && starts.State().IsPlaying(),
                  "A preview position past the end plays the song from the beginning");
            starts.Seek(duration - 300'000);
            const auto pastDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            const auto loadsBefore = previewLoadCalls;
            while (previewLoadCalls == loadsBefore && std::chrono::steady_clock::now() < pastDeadline)
                static_cast<void>(step(SongPreviewController::EndBehavior::Repeat));
            Check(starts.State().IsPlaying() && starts.State().PositionMicroseconds() == 0,
                  "A song whose preview position is past its end repeats from the beginning");

            // Leaving for play releases the voice; coming back starts the song at its preview position again.
            start = 3'000'000;
            Check(awaitPlaying(0), "The repeated song plays");
            starts.ReleaseAudio();
            static_cast<void>(step(SongPreviewController::EndBehavior::Repeat));
            Check(starts.State().IsPlaying() && starts.State().PositionMicroseconds() == 3'000'000,
                  "Returning to song select plays the released song from its preview position");
            Check(awaitPlaying(3'000'000),
                  "Returning to song select plays the released song from its preview position");

            // The title's Stop rewinds the voice; song select's Play right after, before the rewind is ready, moves it
            // to the preview position. The voice really plays from there: 1.5 s before the end, it repeats soon.
            starts.SyncTrack(track, false, 0);
            starts.Stop();
            start = duration - 1'500'000;
            starts.SyncTrack(track, true, start);
            Check(starts.State().IsPlaying() && starts.State().PositionMicroseconds() == start,
                  "Song select plays a song the title just stopped from its preview position");
            const auto stoppedLoads = previewLoadCalls;
            const auto stoppedDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{8};
            while (previewLoadCalls == stoppedLoads && std::chrono::steady_clock::now() < stoppedDeadline)
                static_cast<void>(step(SongPreviewController::EndBehavior::Repeat));
            Check(previewLoadCalls == stoppedLoads + 1,
                  "After a stop and a quick play the voice plays from the preview position, not the beginning");

            // Short stress: the selection flips between two songs with different positions every few frames.
            const auto stressStarted = std::chrono::steady_clock::now();
            for (int flip = 0; flip < 200; ++flip)
            {
                track = flip % 2 == 0 ? other : song.audioPath;
                start = flip % 2 == 0 ? 1'000'000 : 4'000'000;
                for (int frame = 0; frame < 3; ++frame)
                    static_cast<void>(step(SongPreviewController::EndBehavior::Repeat));
                Check(playback.PlaybackCount() <= 2, "Quick song changes keep at most the fading and the new voice");
            }
            const double stressMs =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - stressStarted).count();
            Check(awaitPlaying(4'000'000) && starts.CurrentTrack() == song.audioPath,
                  "After 200 quick changes the last song plays from its preview position");
            std::cout << "Preview start stress: 200 song changes " << stressMs << " ms, loads " << previewLoadCalls
                      << std::endl;
            starts.Shutdown();
            for (int i = 0; i < 10; ++i) playback.Update();
            std::error_code removed;
            std::filesystem::remove_all(copyFolder, removed);

            // Deleting the previewed song: CloseAudioFiles closes its file before it returns, so the file moves at
            // once (as the Recycle Bin moves it), in each music loading mode, while the song plays or still opens.
            SongPreviewController deleting(playback);
            deleting.Initialize(previewAudio);
            const auto deleteFolder = std::filesystem::temp_directory_path() / "YOUMUPreviewDelete";
            std::filesystem::create_directories(deleteFolder);
            const auto doomed = deleteFolder / song.audioPath.filename();
            const auto moved = deleteFolder / "moved";
            constexpr int DeleteRounds = 12;
            int deleted = 0;
            const auto deleteStarted = std::chrono::steady_clock::now();
            for (const auto loading : {MusicLoading::WholeFile, MusicLoading::DoubleBuffer})
            {
                deleting.SetLoading(loading);
                for (int round = 0; round < DeleteRounds; ++round)
                {
                    std::filesystem::copy_file(song.audioPath, doomed,
                                               std::filesystem::copy_options::overwrite_existing);
                    // Even rounds delete once the song plays, odd rounds while it still opens.
                    const bool playing = round % 2 == 0;
                    const auto playDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
                    do
                    {
                        previewAudio.Update();
                        playback.Update();
                        deleting.SyncTrack(doomed, true, 0);
                        static_cast<void>(
                            deleting.UpdatePreviewAudio(.02, SongPreviewController::EndBehavior::Repeat));
                        std::this_thread::sleep_for(std::chrono::milliseconds{1});
                    } while (playing && playback.PlaybackCount() == 0 &&
                             std::chrono::steady_clock::now() < playDeadline);
                    Check(!playing || playback.PlaybackCount() == 1, "The song to delete plays");
                    deleting.CloseAudioFiles();
                    Check(playback.PlaybackCount() == 0, "Closing the song's files stops its voice");
                    std::error_code renamed;
                    std::filesystem::rename(doomed, moved, renamed);
                    Check(!renamed, ("The previewed song's file moves right after CloseAudioFiles: " +
                                     renamed.message()).c_str());
                    std::error_code erased;
                    deleted += std::filesystem::remove(moved, erased) ? 1 : 0;
                }
            }
            Check(deleted == 2 * DeleteRounds, "Every previewed copy is deleted");
            std::cout << "Preview delete stress: " << deleted << " deletes "
                      << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - deleteStarted)
                             .count()
                      << " ms" << std::endl;
            deleting.Shutdown();
            for (int i = 0; i < 10; ++i) playback.Update();
            std::filesystem::remove_all(deleteFolder, removed);
        }
        // Cancellation must leave the shared queue available for the next real
        // analysis, including when the requesting editor has been destroyed. The test owns the worker the way
        // the game client does and lends it to each workspace.
        AudioAnalysisWorker analysisWorker;
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            EditorWorkspace cancelled(skin, launch);
            cancelled.Initialize();
            cancelled.InitializeAnalysis(analysisWorker);
            cancelled.UpdateAnalysis();
            cancelled.Analysis().Stop();
            Check(!cancelled.Analysis().Running(), "Stopped worker must detach its editor immediately");
        }
        // On the heap: main's stack is near its limit (the workspace owns the display values).
        const auto stateOwner = std::make_unique<EditorWorkspace>(skin, launch);
        EditorWorkspace &state = *stateOwner;
        state.Initialize();
        state.InitializeAnalysis(analysisWorker);
        Check(state.MusicMetadataPath() == song.metadataPath.lexically_normal() &&
              state.Document().SourcePath() == selected.patternPath,
              "Folder actions must resolve the currently edited YMM/YMP/YME paths.");
        Check((!selected.effectPath || state.Document().Effects().sourcePath == *selected.effectPath),
              "Folder actions must resolve the currently edited YMM/YMP/YME paths.");
        const auto analysisStarted = std::chrono::steady_clock::now();
        state.UpdateAnalysis();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{120};
        while (state.Analysis().Running() && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
            state.UpdateAnalysis();
        }
        Check(!state.Analysis().Running(), "Audio worker did not finish within 120 seconds");
        const auto &unanalysed = state.Analysis().Data().errors;
        const std::string firstFailure =
            unanalysed.empty() ? std::string{}
                               : unanalysed.front().first + ": " + std::string(unanalysed.front().second.Describe());
        Check(unanalysed.empty(), firstFailure.c_str());
        std::cout << "Editor source analysis elapsed_ms="
                  << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - analysisStarted).count()
                  << '\n';
        if (argc > 1)
        {
            const auto& music = state.Analysis().Data().sounds.at("Music");
            const auto attack = std::ranges::find_if(music.frames, [](const auto& frame) {
                return frame.peak > .0316227766F;
            });
            Check(attack != music.frames.end(), "Requested timing song has no measurable attack.");
            const double onsetBucket = static_cast<double>(attack - music.frames.begin()) *
                                       music.secondsPerFrame * 1000;
            Accept(state.SeekFirstNote());
            const double firstNote = state.TimeMilliseconds();
            Check(firstNote >= onsetBucket && firstNote < onsetBucket + music.secondsPerFrame * 1000,
                  "The first note must fall inside the editor waveform's first attack interval.");
            std::cout << "Canonical editor timing: first_note_ms=" << firstNote
                      << " waveform_attack_bucket_ms=" << onsetBucket
                      << " spectrum_frame_ms=" << music.secondsPerFrame * 1000 << '\n';
            Accept(state.Seek(0));
        }
        const auto musicDuration = state.Analysis().MusicDurationSeconds();
        if (!musicDuration)
            throw std::runtime_error("Current music duration is unavailable after analysis.");
        const double musicEndMs = *musicDuration * 1000;
        const double lastNoteMs = state.Document().NoteTimeRange().value().second.count() / 1000.0;
        Check(std::abs(lastNoteMs - musicEndMs) > 1,
              "The real chart must have distinct music/note ends for X testing.");
        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == lastNoteMs, "First X must seek the real chart's last note.");
        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == musicEndMs, "Second X must seek the music end.");
        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == lastNoteMs, "Third X must return to the last note.");
        state.Analysis().Invalidate();
        Check(!state.Analysis().MusicDurationSeconds(), "Invalidated analysis must not provide a stale end position.");
        const bool pending = state.SeekLastNote().has_value();
        Check(pending && state.TimeMilliseconds() == lastNoteMs, "An unavailable end must not move the cursor.");
        state.UpdateAnalysis(); // Unchanged files can reuse their completed analysis.
        Accept(state.SeekLastNote());
        Check(state.TimeMilliseconds() == musicEndMs, "Retry must retain the second-X destination.");
        Accept(state.Seek(0));
        const auto [begin, end] = state.TimelineRangeMilliseconds();
        Check(end >= state.Analysis().Data().sounds.at("Music").durationSeconds * 1000,
              "Timeline must include the entire music file.");

        RecordingRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1920, 1080});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1920, 1080}};
        TextCatalog texts(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "Client/Texts/Languages");
        // On the heap like the theme: main's stack is near its limit.
        ChartLoadWorkers previewWorkers; // Before the view, which borrows them.
        PointerWindow pointerWindow;     // The same: the view borrows it as its window control.
        const auto viewOwner = std::make_unique<EditorView>(visuals, state, texts, skin, theme, previewWorkers);
        EditorView &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize, &pointerWindow});
        const auto hasText = [&](const std::wstring_view text)
        {
            return std::ranges::any_of(renderer.packets,
                                       [&](const auto &packet) { return PacketText(packet) && PacketText(packet)->value == text; });
        };
        visuals.Render({});
        Check(hasText(L"File"), "Editor view must compose the English top menu.");
        Check(hasText(std::wstring(state.Document().Dirty() ? Editor(texts).saveDirty
                                                            : Editor(texts).save)),
              "Existing footer Save must remain available.");
        Check(hasText(L"Compose") && hasText(L"Notes") && hasText(L"Speed"),
              "Compose must stack the channel heads without the audio analysis tracks.");
        Check(!hasText(L"Waveform"), "Compose must stack the channel heads without the audio analysis tracks.");
        Accept(state.Seek(state.Document().Notes().front().timing.count() / 1000.0 + 1000));
        state.SelectTab(EditorTab::Audio);
        view.Build();
        visuals.Render({});
        Check(hasText(L"Waveform") && hasText(L"Music") && hasText(L"Hit sounds"), "Three audio tracks missing");
        const auto coloredIn = [&](float top, float bottom)
        {
            return std::ranges::count_if(
                renderer.packets,
                [&](const auto &packet)
                {
                    const auto corner = TransformPoint(
                        {packet.bounds.x, packet.bounds.y + packet.bounds.height, 0}, packet.nodeTransform);
                    const float y = 360 - corner.y;
                    const bool inBand = y >= top && y < bottom;
                    const bool inFrame = inBand && corner.x >= 24 - 640 && corner.x < 1256 - 640;
                    const bool tinted = packet.color.red > .3F && packet.color.green < .95F;
                    return std::holds_alternative<RectanglePacket>(packet.content) && inFrame && tinted;
                });
        };
        // The frame's track rows: waveform 1.2, music 1, expected hits .8 of the body below the tool row.
        constexpr float tracksTop = editor_layout::BodyTop + 58, tracksBottom = editor_layout::BodyBottom - 14;
        const float trackUnit = (tracksBottom - tracksTop - 20.0F - 24.0F) / 3;
        const float musicTop = tracksTop + trackUnit * 1.2F + 36, hitTop = musicTop + trackUnit + 8;
        Check(coloredIn(musicTop, musicTop + trackUnit) > 10 && coloredIn(hitTop, hitTop + trackUnit * .8F) > 10,
              "Music and expected hits must produce separate visible spectrum "
              "cells.");

        auto *canvas = visuals.FindCanvas(1);
        if (canvas == nullptr)
            throw std::runtime_error("Editor Canvas missing");
        const auto geometryBefore = SpectrumGeometry(canvas->Root());
        Accept(state.Seek(state.TimeMilliseconds() + 16));
        view.Build();
        const auto geometryAfter = SpectrumGeometry(canvas->Root());
        const auto reused = std::ranges::count_if(
            geometryAfter,
            [&](const auto &packet)
            {
                return PacketBatch(packet) && std::ranges::any_of(geometryBefore, [&](const auto &old)
                                                              { return PacketBatch(old) == PacketBatch(packet); });
            });
        Check(reused >= 8, "Moving audio time must reuse both tracks' cached tile geometry.");
        const auto waitDetails = [&] {
            const auto began = std::chrono::steady_clock::now();
            const auto until = began + std::chrono::seconds{90};
            while (state.Analysis().SpectrumRunning() && std::chrono::steady_clock::now() < until)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds{5});
                state.UpdateAnalysis();
            }
            Check(!state.Analysis().SpectrumRunning(), "Visible spectrum analysis did not finish.");
            std::cout << "Editor detail analysis wait_ms="
                      << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count()
                      << '\n';
            view.Build();
        };
        waitDetails();
        const auto visibleColumns = static_cast<std::size_t>(std::ceil((1280.0F - 48) * 1.5F));
        const auto detailBands = static_cast<std::size_t>(std::ceil(trackUnit * 1.5F));
        const double tileSeconds = state.AudioWindow() / visibleColumns * 128;
        const double viewBegin = state.TimeMilliseconds() / 1000 - state.AudioWindow() * .25;
        const auto tileIndex = static_cast<std::int64_t>(std::floor(viewBegin / tileSeconds));
        const EditorSpectrumRequest detailRequest{0, {tileIndex * tileSeconds, tileSeconds,
            128, detailBands, 20, state.Analysis().Data().sounds.at("Music").maximumFrequencyHz}};
        const auto detail = state.Analysis().Spectrum(detailRequest);
        Check(detail && detail->columns == 128 && detail->bands == detailBands,
              "The Client must display PCM spectrum tiles at physical pixel resolution.");
        Check(detail->levels.size() == 128 * detailBands,
              "The Client must display PCM spectrum tiles at physical pixel resolution.");
        Accept(state.Seek(state.TimeMilliseconds() + 1));
        view.Build();
        Check(state.Analysis().Spectrum(detailRequest) == detail,
              "A small seek must reuse the same completed PCM tile.");
        state.ZoomAudioIn();
        view.Build();
        const auto zoomed = SpectrumGeometry(canvas->Root());
        Check(std::ranges::none_of(zoomed,
                                   [&](const auto &packet)
                                   {
                                       return PacketBatch(packet) &&
                                              std::ranges::any_of(geometryAfter, [&](const auto &old)
                                                                  { return PacketBatch(old) == PacketBatch(packet); });
                                   }),
              "Changing audio zoom must invalidate the cached tile resolution.");
        state.ZoomAudioOut();
        view.Build();
        Check(state.Analysis().Spectrum(detailRequest) == detail && !state.Analysis().SpectrumRunning(),
              "Returning to an earlier visible range must reuse its finished tiles without analysing again.");
        waitDetails();
        TestAudioRangeSelection(*canvas, view, state, renderer, texts);
        auto *menuBar = FindNode(canvas->Root(), "Editor.MenuBar");
        if (menuBar == nullptr)
            throw std::runtime_error("Editor top menu is missing.");
        Check(menuBar->BoundsInCanvas().height == EditorMenuBar::Height, "Editor top menu geometry is wrong.");
        auto *slider = FindNode(canvas->AnchorNode(Anchor::Center), "Editor timeline");
        if (slider == nullptr)
            throw std::runtime_error("Audio timeline slider missing");
        Check(slider->IsVisible(), "Audio timeline slider hidden");
        InputState input;
        const auto navigationRevision = state.Document().Revision();
        Accept(state.Seek(0));
        // 1/16: sixteenth notes (the Beat division counts whole-note steps).
        Accept(state.SetDivision(16));
        InputStateTestAccess::Wheel(input, -1);
        Check(!view.Update({0, 0, 1, input, audio, {}}), "Audio wheel unexpectedly left the editor.");
        const auto nextTime = state.Document().Timeline().Compile({0, {1, 16}}).count() / 1000.0;
        Check(state.TimeMilliseconds() == nextTime, "Audio wheel must advance the selected beat grid.");
        InputStateTestAccess::Wheel(input, 1);
        static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        Check(state.TimeMilliseconds() == state.Document().Timeline().Compile({0, {}}).count() / 1000.0,
              "Audio wheel must return to the chart's grid origin.");
        InputStateTestAccess::Key(input, VK_F10);
        static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        const auto menuTime = state.TimeMilliseconds();
        InputStateTestAccess::Wheel(input, -1);
        static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        Check(state.TimeMilliseconds() == menuTime, "An open menu must block wheel navigation below it.");
        InputStateTestAccess::EditKey(input, VK_ESCAPE);
        Check(!view.Update({0, 0, 1, input, audio, {}}), "Escape must dismiss the menu without leaving.");
        InputStateTestAccess::Reset(input);
        static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        Check(FindNode(canvas->Root(), "Editor.Menu.File") != nullptr && canvas->Overlays().OpenCount() == 0,
              "Escape closed the menu.");
        InputStateTestAccess::Reset(input);
        Check(state.Document().Revision() == navigationRevision, "Navigation must not edit the chart.");
        TestMenuKeys(*canvas, view, state, input, audio);
        Visual2DInputRouter pointerRouter;
        PointerInput pointer{};
        pointer.available = true;
        const auto timelineBounds = slider->BoundsInCanvas();
        pointer.position = {timelineBounds.x + timelineBounds.width * .5F, timelineBounds.y + timelineBounds.height * .5F};
        pointer.leftButtonDown = pointer.leftButtonPressed = true;
        pointerRouter.Process(*canvas, pointer);
        Check(!view.Update({0, 0, 1, input, audio, {}}), "Unexpected scene exit");
        Check(std::abs(state.TimeMilliseconds() - (begin + end) * .5) <= 1,
              "Slider action must seek the editor time to its track position.");
        pointer.leftButtonDown = pointer.leftButtonPressed = false;
        pointer.leftButtonReleased = true;
        pointerRouter.Process(*canvas, pointer);
        state.SelectTab(EditorTab::Metadata);
        view.Build();
        Check(slider->IsVisible(), "The footer timeline is shared by every tab.");
        auto *hiddenSelection = FindNode(canvas->Root(), "Audio.Selection.0");
        if (!hiddenSelection)
            throw std::runtime_error("Audio controls missing after tab switch.");
        Check(!hiddenSelection->IsVisible(), "Metadata must hide audio selection hit areas.");
        state.SelectTab(EditorTab::Audio);
        texts.SetLanguage(Language::English);
        view.Build();
        visuals.Render({});
        Check(hasText(L"Audio") && hasText(L"Waveform") && hasText(L"File"), "Audio and menu labels not localized");
        Check(hasText(L"Metronome") && hasText(L"−1") && hasText(L"+1"),
              "Audio tab must expose offset adjustment and metronome controls.");
        // The transport's rate: − and + step 0.05 within 0.25..2.00; the value resets to 1.00x.
        // Buttons run when released.
        const auto clickFrame = [&](float x, float y) {
            const int screenX = static_cast<int>(x * 1.5F), screenY = static_cast<int>(y * 1.5F);
            InputStateTestAccess::Click(input, screenX, screenY);
            Check(!view.Update({0, 0, 1, input, audio, {}}), "Rate control unexpectedly left the editor.");
            InputStateTestAccess::Release(input, screenX, screenY);
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
            InputStateTestAccess::Reset(input);
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        };
        const auto rateButton = [&](const std::wstring_view caption) -> Point {
            auto *transport = FindNode(canvas->Root(), "Editor.Transport");
            const auto *button = transport != nullptr ? NodeWithText(*transport, "Button", caption) : nullptr;
            if (button == nullptr)
                throw std::runtime_error("The transport has its rate buttons.");
            const Rect bounds = button->BoundsInCanvas();
            return {bounds.x + bounds.width * .5F + 640, 360 - bounds.y - bounds.height * .5F};
        };
        const Point slower = rateButton(L"−"), faster = rateButton(L"+");
        for (int i = 0; i < 25; ++i)
            clickFrame(faster.x, faster.y);
        Check(state.PlaybackRate() == 2.0, "The + step must stop at double speed.");
        visuals.Render({});
        Check(hasText(L"2.00x"), "Current rate label missing.");
        for (int i = 0; i < 40; ++i)
            clickFrame(slower.x, slower.y);
        Check(state.PlaybackRate() == .25, "The − step must stop at quarter speed.");
        clickFrame((slower.x + faster.x) * .5F, slower.y);
        Check(state.PlaybackRate() == 1.0, "Clicking the rate value must return to 1.00x.");
        TestFooterControls(view, state, input, audio, faster.x, faster.y);
        TestDivisionEnd(*canvas, view, state, input, audio);
        TestDragOverShell(view, state, input, audio);
        TestScoreStrip(*canvas, view, state, input, audio);
        TestDialogCoversShell(*canvas, view, state, input, audio);
        TestDialogCoversMetadata(*canvas, view, state, input, audio, texts);
        TestAudioTools(*canvas, view, state, input, audio, texts);
        TestToolBar(*canvas, view, state, input, audio);
        TestComposeToolRow(*canvas, view, state, input, audio);
        Accept(state.SetPlaybackRate(1));
        TestEffectRows(*canvas, view, state, input, audio, texts);
        TestBundleRows(*canvas, view, state, input, audio, texts);
        TestRowOrder(*canvas, view, state, input, audio, texts, assets);
        TestSplit(*canvas, view, state, input, audio, texts, assets, pointerWindow);
        TestDoublePress(*canvas, view, state, input, audio);
        TestNoteInspector(*canvas, view, state, input, audio, texts);
        // Double-click on a realtime note: the second press moves the cursor to the note; one press does not.
        {
            state.SelectTab(EditorTab::Compose);
            state.ShowView(ComposeView::Realtime);
            state.ClosePanel();
            state.SelectTool(0);
            const double noteMs = static_cast<double>(state.Document().Notes().front().timing.count()) / 1000.0;
            Accept(state.Seek(noteMs + 5));
            view.Build();
            // Judge line and lane centre of the 16:9 frame with no panel open, in window pixels.
            const auto lane = taiko_editor_layout::RealtimeLaneIn(view.Places().centre);
            const int judgeX = static_cast<int>(lane.judgeX * 1.5F);
            const int laneY = static_cast<int>(lane.centerY * 1.5F);
            const auto press = [&](std::int64_t ticks) {
                InputStateTestAccess::ClickAt(input, judgeX, laneY, ticks, 10'000'000);
                static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
                InputStateTestAccess::Release(input, judgeX, laneY);
                static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
            };
            press(10'000'000);
            Check(state.TimeMilliseconds() == noteMs + 5, "A single click on a note must not move the cursor.");
            press(10'000'000 + 1'000'000);
            Check(state.TimeMilliseconds() == noteMs, "A double-click on a note must move the cursor to it.");
            Accept(state.Seek(noteMs + 5));
            press(10'000'000 + 2'000'000);
            press(10'000'000 + 2'000'000 + 20'000'000);
            Check(state.TimeMilliseconds() == noteMs + 5, "Presses two seconds apart must not count as a double-click.");
            state.SelectNotes({});
            static_cast<void>(state.Mode().CancelInteraction());
            Accept(state.Seek(0));
            state.SelectTab(EditorTab::Audio);
            view.Build();
        }
        // Leaving with unsaved changes asks through the shared alert. Nothing here saves the bundled chart.
        {
            const auto frame = [&](std::uint16_t key) {
                if (key)
                    InputStateTestAccess::Key(input, key);
                else
                    InputStateTestAccess::Reset(input);
                return view.Update({0, 0, 1, input, audio, {}});
            };
            const auto alertOpen = [&] {
                // The alert's scrim is in the overlay layer; a closed one is hidden there with its entry.
                const auto *node = FindNode(canvas->Root(), "Alert.Overlay");
                for (const auto *at = node; at != nullptr; at = at->Parent())
                    if (!at->IsVisible())
                        return false;
                return node != nullptr;
            };
            state.SelectNotes({});
            state.ClosePanel();
            // On Compose the division slider shows; it hides while the Discard press below is held.
            state.SelectTab(EditorTab::Compose);
            Accept(state.AddNote({7, {1, 8}}, 1));
            Check(state.Document().Dirty(), "The alert fixture needs an unsaved edit.");
            // A save that would delete the previous version's records asks first (DATA-01.15); Escape keeps the
            // records and the edit and writes nothing.
            const ScopedTestFolder recordFolder(std::filesystem::temp_directory_path() / L"youmu-editor-records",
                                                L"alert");
            const auto database = recordFolder.Path() / L"plays.sqlite3";
            {
                PlayRecord record;
                record.patternPath = state.Document().SourcePath();
                record.mode = "Taiko";
                record.totalNotes = record.processedNotes = 1;
                for (const char version : {'a', 'b'})
                {
                    record.chartVersion = std::string(64, version);
                    record_results::Saved(PlayRecordStore(database), record);
                }
            }
            state.UseRecords(database);
            Check(state.RecordsDeletedBySave() == 1, "Saving the edit would delete the previous version's record.");
            const auto saves = state.Saves();
            for (int i = 0; i < 3 && !alertOpen(); ++i)
            {
                InputStateTestAccess::Chord(input, VK_LCONTROL, 'S');
                static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
                static_cast<void>(frame(0));
            }
            Check(alertOpen() && state.Saves() == saves, "Ctrl+S asks before a save that deletes records.");
            visuals.Render({});
            Check(hasText(L"Delete records"), "The records alert names what the save does.");
            const bool counted = std::ranges::any_of(renderer.packets, [](const auto &packet)
            {
                return PacketText(packet) && PacketText(packet)->value.find(L"(1)") != std::wstring::npos;
            });
            Check(counted, "The records alert gives the count.");
            Check(!frame(VK_ESCAPE) && !alertOpen(), "Escape closes the alert.");
            const auto kept = record_results::Records(
                PlayRecordStore(database).Query(record_results::Chart(state.Document().SourcePath(), std::string(64, 'b')), "Taiko", "", 0, 10));
            Check(state.Saves() == saves && state.Document().Dirty() && kept.size() == 1,
                  "Escape on it keeps the records and the edit, and saves nothing.");
            bool left = false;
            for (int i = 0; i < 3 && !alertOpen(); ++i)
                left = left || frame(VK_ESCAPE);
            Check(!left && alertOpen(), "Escape with unsaved changes must ask instead of leaving.");
            visuals.Render({});
            Check(hasText(L"Unsaved changes") && hasText(L"Discard") && hasText(L"Cancel"),
                  "The unsaved alert offers Discard, Cancel and Save.");
            Check(hasText(L"Save"), "The unsaved alert offers Discard, Cancel and Save.");
            const auto timeBefore = state.TimeMilliseconds();
            Check(!frame('Z') && state.TimeMilliseconds() == timeBefore, "Editor shortcuts must wait behind the alert.");
            Check(!frame(VK_ESCAPE) && !alertOpen() && state.Document().Dirty(),
                  "Escape on the alert cancels and keeps the edit.");
            for (int i = 0; i < 3 && !alertOpen(); ++i)
                static_cast<void>(frame(VK_ESCAPE));
            static_cast<void>(frame(0));
            const auto *discard = FindNode(canvas->Root(), "Alert.Button0");
            if (discard == nullptr)
                throw std::runtime_error("The alert must reopen with its Discard button.");
            Check(alertOpen(), "The alert must reopen with its Discard button.");
            const auto bounds = discard->BoundsInCanvas();
            const auto logical = canvas->LogicalSize();
            const int x = static_cast<int>((bounds.x + bounds.width * .5F + logical.width * .5F) * 1.5F);
            const int y = static_cast<int>((logical.height * .5F - bounds.y - bounds.height * .5F) * 1.5F);
            const auto *division = FindNode(canvas->Root(), "Beat division");
            if (division == nullptr)
                throw std::runtime_error("The editor must have its division slider.");
            Check(division->IsVisible(), "The division slider shows on Compose behind the alert.");
            InputStateTestAccess::Click(input, x, y);
            left = view.Update({0, 0, 1, input, audio, {}});
            // A rebuild while the press is held hides the slider, which ends presses on the editor's own controls
            // (as a failed build does): the alert's press stays.
            state.SelectTab(EditorTab::Audio);
            InputStateTestAccess::Hold(input, x, y);
            left = view.Update({0, 0, 1, input, audio, {}}) || left;
            Check(!division->IsVisible() && alertOpen(), "The slider hid while the alert's button is held.");
            InputStateTestAccess::Release(input, x, y);
            left = view.Update({0, 0, 1, input, audio, {}}) || left;
            Check(left && !alertOpen(), "Discard on the alert must leave the editor, a rebuild between press and release.");
            state.Undo();
            Check(!state.Document().Dirty(), "The alert fixture must restore the bundled chart's saved state.");
            static_cast<void>(frame(0));
            // An edit back to the file's own value, saved from the leave alert: no file is written, so neither the
            // records alert nor the records move.
            const auto &source = state.Document().SourcePath();
            const auto before = TryChartFileHash(source);
            const auto writtenAt = std::filesystem::last_write_time(source);
            const double offset = state.Document().Pattern().patternOffsetMilliseconds;
            Accept(state.SetPatternOffset(offset + 1));
            Accept(state.SetPatternOffset(offset));
            Check(state.Document().Dirty() && state.RecordsDeletedBySave() == 0, "An edit back to the file's value has nothing to write.");
            for (int i = 0; i < 3 && !alertOpen(); ++i)
                static_cast<void>(frame(VK_ESCAPE));
            static_cast<void>(frame(0));
            Check(alertOpen(), "Leaving asks about it as about any edit.");
            left = frame(VK_RETURN);
            Check(left && !alertOpen() && !state.Document().Dirty(), "Save on the alert leaves without asking about records.");
            Check(TryChartFileHash(source) == before && std::filesystem::last_write_time(source) == writtenAt, "The chart's file is as it was.");
            Check(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(source, std::string(64, 'b')), "Taiko", "", 0, 10)).size() == 1, "The shown record stays.");
            static_cast<void>(frame(0));
        }
        visuals.OnResize(900, 720);
        windowSize.SetClientSize({900, 720});
        view.Resize();
        view.Build();
        Check(state.TimelineRangeMilliseconds() == std::pair{begin, end}, "Resize changed time range");
        Check(menuBar->BoundsInCanvas().width == canvas->LogicalSize().width,
              "Editor view must resize the composed menu.");
        waitDetails();
        TestAudioRangeSelection(*canvas, view, state, renderer, texts);
        state.SelectTab(EditorTab::Compose);
        state.ShowView(ComposeView::Realtime);
        view.Build();
        visuals.Render({});
        Check(hasText(L"−") && hasText(L"+") && hasText(L"Spacing"),
              "Realtime view must expose the note spacing buttons and current spacing.");
        Check(hasText(L"50%"), "Realtime view must expose the note spacing buttons and current spacing.");
        {
            // The window closes while a row is being moved: the drag ends with the view and the order stays.
            const Rect head = view.Places().EffectHead(state.RowOrder(), 0);
            const int gripX = static_cast<int>((head.x + editor_layout::HeadGripWidth * .5F) * 1.5F);
            InputStateTestAccess::Click(input, gripX, static_cast<int>((head.y + head.height * .5F) * 1.5F));
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
            InputStateTestAccess::Hold(input, gripX, static_cast<int>((head.y + head.height * 4) * 1.5F));
            static_cast<void>(view.Update({0, 0, 1, input, audio, {}}));
        }
        view.Shutdown();
        Check(visuals.CanvasCount() == 0, "Editor Canvas survived shutdown");
        Check(state.RowOrder() == EditorRowOrder{}, "Closing during a row's move keeps the order.");
        state.ShowView(ComposeView::Score);
        TestAudioOffsetField(state, meshes, textRendering, audio, texts);
        TestSpectrumTextures(state, meshes, textRendering, audio, texts, [&] {
            const double seconds = state.AudioWindow() / visibleColumns * 128;
            const double first = std::floor((state.TimeMilliseconds() / 1000 - state.AudioWindow() * .25) / seconds);
            return state.Analysis().Spectrum({0, {first * seconds, seconds, 128, detailBands, 20,
                                                  state.Analysis().Data().sounds.at("Music").maximumFrequencyHz}});
        });
        state.SelectTab(EditorTab::Compose);
        visuals.OnResize(1920, 1080);
        TestEditorModes(visuals, {meshes, textRendering, renderer, audio, windowSize}, texts,
                        [&renderer]() -> const std::vector<DrawPacket> & { return renderer.packets; });
        TestEditorFoundation(visuals, {meshes, textRendering, renderer, audio, windowSize}, texts);
        TestEditorList({meshes, textRendering, renderer, audio, windowSize}, texts);
        TestEditorSavedBand({meshes, textRendering, renderer, audio, windowSize}, texts);
        TestEditorEditStress({meshes, textRendering, renderer, audio, windowSize}, texts);
        TestEditorReload({meshes, textRendering, renderer, audio, windowSize}, texts);
        TestEditorBackgroundDrag({meshes, textRendering, renderer, audio, windowSize}, texts);
        TestSavePublishesEffectPath();
        std::cout << "Editor audio view tests passed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
