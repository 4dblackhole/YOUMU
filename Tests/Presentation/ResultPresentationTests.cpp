#include "GameFlow/GameplaySessionController.h"
#include "Texts/PlayOptionMarks.h"
#include <Windows.h>
#include "YOUMUAssets.h"
#include "CanvasQueries.h"
#include "DrawPacketQueries.h"
#include "App/GameDataPaths.h"
#include "TestAssets.h"
#include "GameFlow/GameplayRetry.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "GameLog/GameLog.h"
#include "GameScene/ResultScene/ResultScene.h"
#include "GameScene/ResultScene/Submodules/ResultViewFactory.h"
#include "Presentation/RectangleBatchVisual.h"
#include "GameScene/ResultScene/Submodules/Taiko/TaikoResultGraphs.h"
#include "GameScene/ResultScene/Submodules/Taiko/TaikoResultLayout.h"
#include "GameScene/ResultScene/Submodules/Taiko/TaikoResultRing.h"
#include "GameScene/RhythmTestScene/RhythmTestScene.h"
#include "Presentation/AccuracyText.h"
#include "Presentation/BackgroundLayout.h"
#include "Texts/Utf8Text.h"
#include "Taiko/TaikoMode.h"
#include "Taiko/TaikoModeOptions.h"
#include "Records/PlayRecordStore.h"
#include "ScopedTestFolder.h"
#include "App/ExitSave.h"
#include "../CommandChecks.h"
#include <winsqlite/winsqlite3.h>
#include <thread>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <variant>
#include "../TestFailureReporting.h"
#include "../RecordStoreResults.h"

using namespace PhantomCore;

namespace PhantomCore
{
struct InputStateTestAccess
{
    static void Key(InputState &input, std::uint16_t key) { input.Reset(); input.SetKey(key, true, 1); }
    // A window of 1280x720: Canvas centre (0, 0) is window pixel (640, 360).
    static void Mouse(InputState &input, Point canvasPoint)
    {
        input.BeginUpdate();
        input.SetMousePosition(static_cast<std::int32_t>(canvasPoint.x + 640),
                               static_cast<std::int32_t>(360 - canvasPoint.y), true);
    }
    // The left button going down (or up) over a Canvas point of the same window.
    static void Button(InputState &input, Point canvasPoint, bool down)
    {
        Mouse(input, canvasPoint);
        input.SetMouseButton(MouseButton::Left, down, 1);
    }
};
} // namespace PhantomCore

namespace
{
#if defined(_DEBUG)
    constexpr bool DebugBuild = true;
#else
    constexpr bool DebugBuild = false;
#endif

    void Check(bool condition, const char *message)
    {
        if (!condition)
        {
            std::fprintf(stderr, "CHECK FAILED: %s\n", message);
            throw std::runtime_error(message);
        }
    }
    class NullRenderer final : public Visual2DRenderSystem
    {
      public:
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &path, ImageFit) override
        {
            if (path.filename() == "chart-bg-fail.png") return std::string("BG decode/upload failure fixture.");
            if (path.filename() == "chart-bg-zero.png")
            {
                const auto id = ++imageId_;
                images_.emplace(id, LoadedImage{Size{}, path});
                return ImageHandle{id};
            }
            std::ifstream file(path, std::ios::binary);
            std::array<unsigned char, 24> header{};
            file.read(reinterpret_cast<char *>(header.data()), static_cast<std::streamsize>(header.size()));
            Check(file.gcount() == static_cast<std::streamsize>(header.size()) && header[0] == 137 && header[1] == 'P',
                  "Result assets must resolve to real embedded/fallback PNGs.");
            Check(header[2] == 'N' && header[3] == 'G', "Result assets must resolve to real embedded/fallback PNGs.");
            const auto dimension = [&header](const std::size_t offset)
            {
                return (static_cast<std::uint32_t>(header[offset]) << 24) |
                       (static_cast<std::uint32_t>(header[offset + 1]) << 16) |
                       (static_cast<std::uint32_t>(header[offset + 2]) << 8) |
                       static_cast<std::uint32_t>(header[offset + 3]);
            };
            const auto id = ++imageId_;
            images_.emplace(id,
                            LoadedImage{{static_cast<float>(dimension(16)), static_cast<float>(dimension(20))}, path});
            return ImageHandle{id};
        }
        std::optional<Size> GetImageSize(ImageHandle image) const noexcept override
        {
            const auto found = images_.find(image.value);
            return found == images_.end() ? std::nullopt : std::optional{found->second.size};
        }
        const std::filesystem::path &ImagePath(ImageHandle image) const
        {
            return images_.at(image.value).path;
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

      private:
        struct LoadedImage
        {
            Size size;
            std::filesystem::path path;
        };
        std::map<std::uint64_t, LoadedImage> images_;
        std::uint64_t imageId_{};
    };
    bool HasText(const Visual2DCanvas &canvas, std::wstring_view text)
    {
        const auto packets = canvas.BuildDrawList();
        return std::ranges::any_of(packets, [&](const auto &packet)
                                   { return PacketText(packet) && PacketText(packet)->value.find(text) != std::wstring::npos; });
    }
    const Visual2DNode *FindNode(const Visual2DNode &node, std::string_view name)
    {
        if (node.Name() == name)
            return &node;
        for (const auto &child : node.Children())
            if (const auto *found = FindNode(*child, name))
                return found;
        return nullptr;
    }
    const Visual2DNode *FindText(const Visual2DNode &node, std::wstring_view value)
    {
        const auto *text = node.GetComponent<TextVisualComponent>();
        if (text && text->Text() == value)
            return &node;
        for (const auto &child : node.Children())
            if (const auto *found = FindText(*child, value))
                return found;
        return nullptr;
    }
    void TestFailureOverlay()
    {
        struct Case
        {
            PlayEndReason reason;
            HpGaugeState hp;
            bool paused{}, rewound{}, showFailure{}, hpAvailable{true};
        };
        const std::array cases{
            Case{PlayEndReason::Completed, {HpGaugeKind::Normal, 60, true, true}},
            Case{PlayEndReason::Completed, {HpGaugeKind::Normal, 59.999999, true, false}, false, false, true},
            Case{PlayEndReason::Interrupted, {HpGaugeKind::Normal, 90, true, true}},
            Case{PlayEndReason::Interrupted, {HpGaugeKind::Normal, 0, true, false}},
            Case{PlayEndReason::Completed, {HpGaugeKind::Normal, 30, true, false}, true},
            Case{PlayEndReason::Completed, {HpGaugeKind::Normal, 30, true, false}, false, true},
            Case{PlayEndReason::Completed, {HpGaugeKind::Normal, 0, false, false}},
            Case{PlayEndReason::Completed, {}, false, false, false, false},
        };
        for (const auto &fixture : cases)
        {
            NullRenderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1920, 1080});
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1920, 1080}};
            TextCatalog texts("Client/Texts/Languages");
            TaikoPlayResult result;
            result.summary.totalNotes = 1;
            result.summary.endReason = fixture.reason;
            result.summary.endTime = RhythmTime{4'000'000};
            result.summary.pauseMenuUsed = fixture.paused;
            if (fixture.hpAvailable) result.summary.hpGauges.push_back(fixture.hp);
            result.summary.judgedHpGauge = fixture.hp.kind;
            result.summary.hpHistory = std::vector<HpHistoryPoint>{{RhythmTime{1'000'000}, fixture.hp.percent}};
            if (fixture.rewound) result.summary.controls.push_back({PlayControlType::Rewind, RhythmTime{2'000'000}, {}});
            const BuiltInAssets assets = InstallTestAssets();
            SkinSetSelection skin{assets};
            const UiFonts fonts{assets};
            const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            auto view = CreateResultView(result, visuals, texts, skin, *theme);
            view->Initialize({meshes, textRendering, renderer, audio, windowSize});
            auto *canvas = visuals.FindCanvas(1);
            if (!canvas) throw std::runtime_error("Failure-overlay Canvas missing.");
            for (const auto language : {Language::Korean, Language::English})
            {
                texts.SetLanguage(language);
                InputState input;
                static_cast<void>(view->Update(input, 0.0));
                const auto *label = FindNode(canvas->Root(), "Result.Failure");
                Check((label != nullptr) == fixture.showFailure,
                      "Only an HP-eligible completed failure is labelled; clear, retire and HP-disabled plays are not.");
                Check(!FindNode(canvas->Root(), "Result.EndStatus"), "Do not add a separate end-state display.");
                if (label)
                {
                    const auto *text = label->GetComponent<TextVisualComponent>();
                    if (!text) throw std::runtime_error("Failure caption missing.");
                    Check(text->Text() == texts.Get("Result.failed"), "Failure caption follows the selected language.");
                    const auto b = label->Bounds();
                    Check(b.x >= 32 && b.x + b.width <= 372 && b.y >= 720 - 130,
                          "Failure sits in the HP title row above the chart so it never covers the curve.");
                    Check(b.y + b.height <= 720 - 96,
                          "Failure sits in the HP title row above the chart so it never covers the curve.");
                }
                if (fixture.hpAvailable)
                    Check(result.summary.hpGauges.front().percent == fixture.hp.percent,
                          "Displaying status must preserve actual HP, including high-HP retirement.");
                Check(result.summary.hpHistory->back().percent == fixture.hp.percent,
                      "Failure/retirement display never rewrites the HP curve.");
            }
            view->Shutdown();
        }
    }
    void TestControlUsageOverlay()
    {
        for (unsigned mask = 0; mask < 5; ++mask)
        {
            NullRenderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1920, 1080});
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1920, 1080}};
            TextCatalog texts("Client/Texts/Languages");
            TaikoPlayResult result;
            result.summary.pauseMenuUsed = (mask & 1U) != 0;
            result.summary.endTime = RhythmTime{4'000'000};
            result.summary.hpGauges = {{HpGaugeKind::Normal, 60, true, true}};
            result.summary.judgedHpGauge = HpGaugeKind::Normal;
            result.summary.hpHistory = std::vector<HpHistoryPoint>{{RhythmTime{500'000}, 30}, {RhythmTime{1'000'000}, 60}};
            if ((mask & 1U) != 0)
                result.summary.controls.push_back({PlayControlType::Pause, RhythmTime{1'500'000}, RhythmTime{1'500'000}, 0, true});
            if ((mask & 2U) != 0)
                result.summary.controls.push_back({PlayControlType::Rewind, RhythmTime{2'000'000}, {}});
            if (mask == 4)
            {
                result.summary.controls.push_back({PlayControlType::Pause, {}, {}, 0, false});
                result.summary.controls.push_back({PlayControlType::Resume, RhythmTime{1'000'000}, {}});
            }
            const BuiltInAssets assets = InstallTestAssets();
            SkinSetSelection skin{assets};
            const UiFonts fonts{assets};
            const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            auto view = CreateResultView(result, visuals, texts, skin, *theme);
            view->Initialize({meshes, textRendering, renderer, audio, windowSize});
            auto *canvas = visuals.FindCanvas(1);
            if (!canvas) throw std::runtime_error("Usage-overlay Canvas missing.");
            for (const auto language : {Language::Korean, Language::English})
            {
                texts.SetLanguage(language);
                InputState input;
                static_cast<void>(view->Update(input, 0.0));
                const auto *overlay = FindNode(canvas->Root(), "Result.ControlUsage");
                Check((overlay != nullptr) == (mask > 0 && mask < 4),
                      "Only actual menu pause or Rewind adds an overlay; Debug pause and Resume do not.");
                Check(HasText(*canvas, texts.Get("Result.hp")) && FindNode(canvas->Root(), "Result.HpChart"),
                      "Adding usage must preserve the HP chart and its title.");
                Check(!HasText(*canvas, texts.Get("Result.noHpData")) &&
                          !taiko_result_ui::BuildHpCurve(result.summary, {122, 806, 426, 104}).empty(),
                      "The actual HP curve remains visible with and without usage overlays.");
                if (!overlay) continue;
                std::wstring expected;
                if ((mask & 1U) != 0) expected = texts.Get("Result.pauseUsed");
                if ((mask & 2U) != 0)
                {
                    if (!expected.empty()) expected += L" · ";
                    expected += texts.Get("Result.rewindUsed");
                }
                const auto *text = overlay->GetComponent<TextVisualComponent>();
                if (!text) throw std::runtime_error("Usage-overlay text missing.");
                Check(text->Text() == expected, "Used actions appear together in the selected language.");
                const auto bounds = overlay->Bounds();
                Check(bounds.x >= 32 && bounds.x + bounds.width <= 372.01F && bounds.y >= 720 - 130,
                      "Usage sits in the HP title row, outside the plot.");
                Check(bounds.y + bounds.height <= 720 - 96, "Usage sits in the HP title row, outside the plot.");
            }
            view->Shutdown();
        }
    }
    void TestHpCurveGeometry()
    {
        PlayResultSummary summary;
        summary.endTime = RhythmTime{4'000'000};
        summary.hpGauges = {{HpGaugeKind::Normal, 75, true, true}};
        summary.judgedHpGauge = HpGaugeKind::Normal;
        const Rect plot{10, 20, 400, 100};
        Check(taiko_result_ui::BuildHpCurve(summary, plot).empty(), "Unavailable HP history is never invented.");
        summary.hpHistory.emplace();
        Check(!taiko_result_ui::BuildHpCurve(summary, plot).empty(), "An empty recording has a valid zero-start curve.");
        *summary.hpHistory = {{RhythmTime{1'000'000}, 25}, {RhythmTime{2'000'000}, 75}};
        auto curve = taiko_result_ui::BuildHpCurve(summary, plot);
        const auto right = [](const auto &rectangles)
        {
            float result = 0;
            for (const auto &rectangle : rectangles)
                result = std::max(result, rectangle.bounds.x + rectangle.bounds.width);
            return result;
        };
        Check(std::abs(right(curve) - 410) < .01F, "Active HP continues to normal play end.");
        summary.controls.push_back({PlayControlType::Pause, RhythmTime{2'500'000}, RhythmTime{2'500'000}, 0, true});
        summary.controls.push_back({PlayControlType::Rewind, RhythmTime{2'500'000}, RhythmTime{500'000}});
        curve = taiko_result_ui::BuildHpCurve(summary, plot);
        Check(std::abs(right(curve) - 260) < 1.01F, "HP history ends at deactivation and survives Rewind.");
        for (const auto &rectangle : curve)
        {
            const auto b = rectangle.bounds;
            Check(std::isfinite(b.x) && std::isfinite(b.y) && b.width > 0,
                  "HP geometry stays finite and inside the original plot.");
            Check(b.height > 0 && b.x >= plot.x && b.y >= plot.y,
                  "HP geometry stays finite and inside the original plot.");
            Check(b.x + b.width <= 410.01F && b.y + b.height <= 120.01F,
                  "HP geometry stays finite and inside the original plot.");
        }
        // A long play changes its HP many times inside one pixel. The wash still covers every pixel once, so it has one
        // shade, and the geometry is as large as the plot, not as the recording.
        PlayResultSummary dense;
        dense.endTime = RhythmTime{130'000'000};
        dense.hpGauges = {{HpGaugeKind::Normal, 75, true, true}};
        dense.judgedHpGauge = HpGaugeKind::Normal;
        dense.hpHistory.emplace();
        constexpr int Changes = 20'000;
        for (int change = 0; change < Changes; ++change)
            dense.hpHistory->push_back({RhythmTime{change * 6'500LL}, 50.0 + 40.0 * std::sin(change * 0.01)});
        for (const float column : {1.0F, 1.0F / 3.0F, 1.5F})
        {
            const auto rectangles = taiko_result_ui::BuildHpCurve(dense, plot, column);
            Check(static_cast<float>(rectangles.size()) <= (plot.width / column + 1) * 2,
                  "A curve has two rectangles for each pixel column at most.");
            float washEnd = plot.x, lineEnd = plot.x, lineBottom = 0, lineTop = 0;
            for (const auto &rectangle : rectangles)
            {
                const Rect b = rectangle.bounds;
                const bool wash = rectangle.color.alpha < 1.0F; // The wash under the curve is see-through.
                float &end = wash ? washEnd : lineEnd;
                Check(b.x > end - .001F && (wash || b.x < end + .001F), "Each column begins where the one before it ends.");
                end = b.x + b.width;
                if (wash)
                    continue;
                Check(lineTop == 0 || (b.y <= lineTop + .01F && b.y + b.height >= lineBottom - .01F),
                      "The line joins from column to column.");
                lineBottom = b.y;
                lineTop = b.y + b.height;
            }
            Check(std::abs(lineEnd - 410) < .01F, "The line reaches the end of the play.");
        }
        summary.hpGauges.front().applicable = false;
        Check(taiko_result_ui::BuildHpCurve(summary, plot).empty(), "Empty/editor-only charts have no HP curve.");
    }
    // Outside text is converted as a value: broken UTF-8 is "nothing" (or the stand-in), and a good text after a broken
    // one converts again.
    void TestUtf8Text()
    {
        Check(utf8_text::ToDisplay("") == L"", "An empty text shows as an empty one.");
        Check(utf8_text::ToDisplay("Song 1") == L"Song 1", "A plain text shows as it is.");
        Check(utf8_text::ToDisplay("\xED\x95\x9C\xEA\xB8\x80") == L"\xD55C\xAE00", "Korean UTF-8 shows as its UTF-16.");
        for (const char *broken : {"\xC3\x28", "\xED\x95", "\xFF", "a\x80"})
        {
            Check(!utf8::ToWide(broken).has_value(), "Broken UTF-8 gives nothing.");
            Check(utf8::ToWideOr(broken, L"?") == L"?", "Broken UTF-8 gives the stand-in.");
            Check(!utf8_text::ToDisplay(broken).empty(), "Broken UTF-8 still shows a text (the system code page or \"?\").");
            Check(utf8_text::ToDisplay("ok") == L"ok", "A good text shows after a broken one.");
        }
        Check(utf8_text::FromSystemCodePage("plain") == std::optional<std::wstring>{L"plain"}, "The system code page reads a plain text.");
    }
    void TestChartBackground()
    {
        const BuiltInAssets assets = InstallTestAssets();
        for (const auto &path : std::array<std::filesystem::path, 5>{
            assets.ResolveDefaultSkin(L"Result/Rank/SS.png"), assets.ResolveDefaultSkin(L"InGame/InputPanel.png"),
            std::filesystem::path{"chart-bg-fail.png"}, std::filesystem::path{"chart-bg-zero.png"}, {}})
        {
            const bool assigned = !path.empty() && path.filename() != "chart-bg-fail.png" && path.filename() != "chart-bg-zero.png";
            NullRenderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1920, 1080});
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1920, 1080}};
            TextCatalog texts("Client/Texts/Languages");
            TaikoPlayResult result;
            ResultViewContext context;
            // The empty entry stands for a chart without a BG.
            if (!path.empty())
                context.backgroundPath = path;
            context.backgroundOffsetX = 70;
            context.backgroundOffsetY = -25;
            SkinSetSelection skin{assets};
            const UiFonts fonts{assets};
            const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            auto view = CreateResultView(result, visuals, texts, skin, *theme, context);
            context.backgroundPath = "later-selection.png";
            context.backgroundOffsetX = 999;
            view->Initialize({meshes, textRendering, renderer, audio, windowSize});
            auto *canvas = visuals.FindCanvas(1);
            if (!canvas) throw std::runtime_error("Chart result Canvas missing.");
            for (const auto viewport : std::array<Size, 3>{{{1920, 1080}, {2560, 1080}, {900, 720}}})
            {
                visuals.OnResize(static_cast<std::uint32_t>(viewport.width), static_cast<std::uint32_t>(viewport.height));
                windowSize.SetClientSize({static_cast<std::uint32_t>(viewport.width), static_cast<std::uint32_t>(viewport.height)});
                view->OnResize(static_cast<std::uint32_t>(viewport.width), static_cast<std::uint32_t>(viewport.height));
                const auto *background = FindNode(canvas->Root(), "Result.Sky");
                if (!background) throw std::runtime_error("Result background missing.");
                const auto *sprite = background->GetComponent<SpriteVisualComponent>();
                if (!sprite) throw std::runtime_error("Result background sprite missing.");
                const auto &loaded = renderer.ImagePath(sprite->Style().normalImage);
                Check(loaded == (assigned ? path : assets.ResolveDefaultSkin(L"Result/Background/Sky.png")),
                      "Result uses the played chart BG snapshot, with skin fallback for absent or failed images.");
                const auto size = canvas->LogicalSize();
                const auto bounds = background->BoundsInCanvas();
                const auto *backdrop = FindNode(canvas->Root(), "Result.Backdrop");
                if (!backdrop) throw std::runtime_error("Result backdrop missing.");
                const auto edge = backdrop->BoundsInCanvas();
                Check(std::abs(edge.x + size.width / 2) < .01F && std::abs(edge.width - size.width) < .01F &&
                          std::abs(edge.y + size.height / 2) < .01F,
                      "A black backdrop fills the result screen behind its BG.");
                Check(std::abs(edge.height - size.height) < .01F && DrawsBelow(*backdrop, *background) &&
                          HasTint(*backdrop, ChartBackgroundEdge),
                      "A black backdrop fills the result screen behind its BG.");
                if (assigned)
                {
                    // Covered at its own size, then moved: the offset leaves an edge to the backdrop, as in osu!.
                    const auto native = renderer.GetImageSize(sprite->Style().normalImage).value_or(Size{});
                    const float cover = std::max(size.width / native.width, size.height / native.height);
                    Check(std::abs(bounds.width - native.width * cover) < .01F &&
                              std::abs(bounds.height - native.height * cover) < .01F,
                          "Result covers the screen with the chart BG at its own size whatever its offset.");
                    Check(std::abs(bounds.x + bounds.width / 2 - 70) < .01F && std::abs(bounds.y + bounds.height / 2 + 25) < .01F,
                          "Result applies the 720-height authored offsets on its 720-height Canvas.");
                }
                else
                {
                    Check(std::abs(bounds.x + size.width / 2) < .01F && std::abs(bounds.width - size.width) < .01F &&
                              std::abs(bounds.height - size.height) < .01F,
                          "Without a chart BG the skin sky fills the screen, so no black shows.");
                }
                const auto packets = canvas->BuildDrawList();
                Check(std::ranges::any_of(packets, [&](const auto &packet) {
                          return PacketImage(packet).value == sprite->Style().normalImage.value;
                      }),
                      "Selected BG reaches the draw list behind result UI.");
            }
            texts.SetLanguage(Language::English);
            InputState input;
            static_cast<void>(view->Update(input, 0.0));
            const auto *background = FindNode(canvas->Root(), "Result.Sky");
            if (!background) throw std::runtime_error("Rebuilt result BG missing.");
            // Three resizes and a language change rebuilt the screen; each rebuild removed the old BG and backdrop.
            const auto count = [&canvas](const std::string_view name) {
                std::size_t found{};
                const auto visit = [&](const auto &self, const Visual2DNode &node) -> void {
                    found += node.Name() == name ? 1U : 0U;
                    for (const auto &child : node.Children())
                        self(self, *child);
                };
                visit(visit, canvas->Root());
                return found;
            };
            Check(count("Result.Backdrop") == 1 && count("Result.Sky") == 1,
                  "Rebuilding the result screen keeps exactly one BG and one backdrop.");
            Check(renderer.ImagePath(background->GetComponent<SpriteVisualComponent>()->Style().normalImage) ==
                      (assigned ? path : assets.ResolveDefaultSkin(L"Result/Background/Sky.png")),
                  "Language rebuild retains the original result background snapshot.");
            view->Shutdown();
            Check(visuals.CanvasCount() == 0, "Result BG releases its Canvas without retaining gameplay objects.");
        }
    }
    // A result view made after a resolution change: the registry and the window start at 1280x720 (the engine's start
    // size) and both follow the change before the view is made. The Canvas and the judgement ring (one row per screen
    // pixel) are laid out for the new size from Initialize, before any OnResize; a copy of the start size would not.
    struct InitialLayout
    {
        Size viewport;
        std::size_t ringRows{};
    };
    InitialLayout LayoutAtInitialize(const WindowResolution window)
    {
        constexpr WindowResolution Start{1280, 720};
        const BuiltInAssets assets = InstallTestAssets();
        NullRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {static_cast<float>(Start.width), static_cast<float>(Start.height)});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{Start};
        // The change reaches the registry and the window before the result Scene makes its view.
        visuals.OnResize(window.width, window.height);
        Check(windowSize.SetClientSize(window), "The window changes size.");
        TextCatalog texts("Client/Texts/Languages");
        TaikoPlayResult result;
        result.summary.totalNotes = 21;
        result.judgements = {10, 5, 3, 1, 0, 2};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        auto view = CreateResultView(result, visuals, texts, skin, *theme, {});
        view->Initialize({meshes, textRendering, renderer, audio, windowSize});
        InitialLayout layout;
        if (const auto *canvas = visuals.FindCanvas(1))
        {
            layout.viewport = canvas->ViewportSize();
            const auto *slices = FindNode(canvas->Root(), "Result.RingSlices");
            const auto *batch = slices ? slices->GetComponent<RectangleBatchVisual>() : nullptr;
            std::vector<DrawPacket> packets;
            if (batch)
                batch->AppendDrawPackets(packets);
            const auto *rows = packets.empty() ? nullptr : PacketBatch(packets.front());
            layout.ringRows = rows ? rows->size() : 0;
        }
        view->Shutdown();
        return layout;
    }
    void TestInitialWindowSize()
    {
        const InitialLayout atSmall = LayoutAtInitialize({1024, 576});
        Check(atSmall.viewport.width == 1024 && atSmall.viewport.height == 576,
              "The result Canvas is laid out for the window's size at Initialize.");
        const InitialLayout atLarge = LayoutAtInitialize({2048, 1152});
        Check(atLarge.viewport.width == 2048 && atLarge.viewport.height == 1152,
              "The result Canvas is laid out for the window's size at Initialize.");
        // Twice the screen pixels give the ring band about twice the rows (each row is one pixel high): between 1.9
        // and 2.1 times, in tenths.
        constexpr std::size_t Tenths = 10, FewestTenths = 19, MostTenths = 21;
        const bool doubled = atLarge.ringRows * Tenths > atSmall.ringRows * FewestTenths &&
                             atLarge.ringRows * Tenths < atSmall.ringRows * MostTenths;
        Check(atSmall.ringRows > 0 && doubled, "The judgement ring is drawn at the window's pixel size from Initialize.");
    }
    void TestAccuracyText()
    {
        const auto text = [](std::uint32_t units) { return AccuracyText(AccuracyScore::FromUnits(units)); };
        Check(text(100'000'000) == L"100.00%" && text(99'999'999) == L"99.99%" && text(99'990'000) == L"99.99%",
              "Displayed accuracy discards digits below two decimals and shows 100.00% only at exactly 100%.");
        Check(text(99'989'999) == L"99.98%" && text(5'009'999) == L"5.00%" && text(9'999) == L"0.00%",
              "Displayed accuracy discards digits below two decimals and shows 100.00% only at exactly 100%.");
        Check(text(0) == L"0.00%",
              "Displayed accuracy discards digits below two decimals and shows 100.00% only at exactly 100%.");
        Check(EmptyAccuracyText == L"--.--%", "The empty accuracy placeholder keeps the two-decimal width.");
    }
    void TestJudgementRing()
    {
        using namespace taiko_result_ui;
        std::array<Color, RingJudgementCount> colors{};
        for (std::size_t i = 0; i < colors.size(); ++i)
            colors[i] = {static_cast<float>(i + 1) / 10, 0, 0, 1};
        const Point center{100, 200};
        const auto empty = BuildJudgementRing({}, colors, center, 80, 90, 1);
        Check(empty.rectangles.empty() && empty.slices.empty() && !RingSliceAt(empty, {100, 285}),
              "A result without judgements leaves the ring band empty.");
        // 3 MAX, 1 GREAT and 4 POOR: 37.5%, 12.5% and 50% clockwise from 12 o'clock.
        const auto ring = BuildJudgementRing({3, 0, 1, 0, 0, 0, 0, 4}, colors, center, 80, 90, 0.5F);
        Check(ring.slices.size() == 3 && ring.slices[0].judgement == 0 && ring.slices[1].judgement == 2,
              "Slices follow MAX..POOR order and skip judgements without counts.");
        Check(ring.slices[2].judgement == 7 && ring.slices[0].start == 0 && ring.slices[0].end == 0.375,
              "Slices follow MAX..POOR order and skip judgements without counts.");
        Check(ring.slices[1].end == 0.5 && ring.slices[2].end == 1,
              "Slices follow MAX..POOR order and skip judgements without counts.");
        double area = 0;
        std::array<double, RingJudgementCount> share{};
        for (const auto &rectangle : ring.rectangles)
        {
            const auto b = rectangle.bounds;
            Check(b.width > 0 && b.height > 0 && b.x >= 10 - .01F, "Ring rows stay inside the outer circle's box.");
            Check(b.x + b.width <= 190.01F && b.y >= 110 - .01F && b.y + b.height <= 290.01F,
                  "Ring rows stay inside the outer circle's box.");
            const double cx = b.x + b.width / 2 - center.x, cy = b.y + b.height / 2 - center.y;
            const double distance = std::hypot(cx, cy);
            Check(distance > 79 && distance < 91, "Ring rows cover only the band between the radii.");
            area += static_cast<double>(b.width) * b.height;
            share[static_cast<std::size_t>(std::lround(rectangle.color.red * 10)) - 1] += static_cast<double>(b.width) * b.height;
        }
        const double band = 3.14159265358979 * (90.0 * 90.0 - 80.0 * 80.0);
        Check(std::abs(area - band) / band < .01 && std::abs(share[0] / area - .375) < .01 &&
              std::abs(share[2] / area - .125) < .01, "Slice areas match the judgement shares over the whole band.");
        Check(std::abs(share[7] / area - .5) < .01, "Slice areas match the judgement shares over the whole band.");
        const auto at = [&](float x, float y) { return RingSliceAt(ring, {center.x + x, center.y + y}); };
        Check(at(10, 84) && at(10, 84)->judgement == 0 && at(-10, 84),
              "Pointer lookup returns the slice under the band and nothing inside or outside it.");
        Check(at(-10, 84)->judgement == 7 && at(-10, -84) && at(-10, -84)->judgement == 7,
              "Pointer lookup returns the slice under the band and nothing inside or outside it.");
        Check(at(60, -60) && at(60, -60)->judgement == 2 && !at(0, 0),
              "Pointer lookup returns the slice under the band and nothing inside or outside it.");
        Check(!at(0, 79) && !at(0, 91),
              "Pointer lookup returns the slice under the band and nothing inside or outside it.");
    }
    // The percent sign follows the number's drawn width: for a narrow and a wide value, at 16:9 and at 21:9, it starts
    // the same 4 after the number's end and never overlaps it. The renderer publishes a width only once it drew the
    // number, so the test publishes the widths itself (the number is widest at 100.00 and narrowest at 0.00).
    void TestAccuracyPercentFollowsNumber()
    {
        struct Case
        {
            std::uint32_t units;
            float width;
        };
        constexpr std::array<Case, 4> cases{{{0, 38.0F}, {11'110'000, 71.0F}, {23'080'000, 63.0F}, {100'000'000, 112.0F}}};
        constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 2> windows{{{1280, 720}, {1680, 720}}};
        for (const auto &test : cases)
        {
            TaikoPlayResult result;
            result.summary.totalNotes = result.summary.processedNotes = 1;
            result.summary.accuracy = AccuracyScore::FromUnits(test.units);
            NullRenderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280, 720});
            const BuiltInAssets assets = InstallTestAssets();
            TextCatalog texts{assets};
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1280, 720}};
            SkinSetSelection skin{assets};
            const UiFonts fonts{assets};
            const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            auto view = CreateResultView(result, visuals, texts, skin, *theme);
            view->Initialize({meshes, textRendering, renderer, audio, windowSize});
            auto *canvas = visuals.FindCanvas(1);
            if (!canvas)
                throw std::runtime_error("Accuracy view must own a result Canvas.");
            for (const auto [width, height] : windows)
            {
                windowSize.SetClientSize({width, height});
                visuals.OnResize(width, height);
                view->OnResize(width, height);
                const auto *number = FindNode(canvas->Root(), "Result.Accuracy");
                const auto *percent = FindText(canvas->Root(), L"%");
                if (!number || !percent)
                    throw std::runtime_error("The accuracy number and its percent sign must exist.");
                std::vector<DrawPacket> packets;
                number->GetComponent<TextVisualComponent>()->AppendDrawPackets(packets);
                for (const auto &packet : packets)
                    if (const auto *text = std::get_if<TextPacket>(&packet.content); text != nullptr && text->measurement)
                        text->measurement->size = Size{test.width, 44.0F};
                InputState input;
                static_cast<void>(view->Update(input, 0.0));
                const float end = number->Bounds().x + test.width;
                Check(std::abs(percent->Bounds().x - (end + 4.0F)) < .01F && percent->Bounds().x >= end,
                      "The percent sign starts 4 after the number's drawn end and never overlaps it.");
            }
            view->Shutdown();
        }
    }
    void TestAccuracyRanks()
    {
        struct RankCase
        {
            std::uint32_t units;
            std::wstring_view rank;
        };
        constexpr std::array<RankCase, 21> cases{{
            {100'000'000, L"Y"},  {99'999'999, L"X"},  {99'000'000, L"X"},
            {98'999'999, L"SS"},  {98'000'000, L"SS"}, {97'999'999, L"S"},
            {96'000'000, L"S"},   {95'999'999, L"AA"}, {93'000'000, L"AA"},
            {92'999'999, L"A"},   {90'000'000, L"A"},  {89'999'999, L"B"},
            {85'000'000, L"B"},   {84'999'999, L"C"},       {80'000'000, L"C"},
            {79'999'999, L"D"},   {75'000'000, L"D"},       {74'999'999, L"E"},
            {70'000'000, L"E"},   {69'999'999, L"F"},       {0, L"F"},
        }};
        for (const auto &test : cases)
        {
            TaikoPlayResult result;
            result.summary.totalNotes = result.summary.processedNotes = 1;
            result.summary.accuracy = AccuracyScore::FromUnits(test.units);
            NullRenderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280, 720});
            const BuiltInAssets assets = InstallTestAssets();
            TextCatalog texts{assets};
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1280, 720}};
            SkinSetSelection skin{assets};
            const UiFonts fonts{assets};
            const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            auto view = CreateResultView(result, visuals, texts, skin, *theme);
            view->Initialize({meshes, textRendering, renderer, audio, windowSize});
            auto *canvas = visuals.FindCanvas(1);
            if (!canvas)
                throw std::runtime_error("Rank view must own a result Canvas.");
            const auto checkRank = [&]
            {
                const auto *rank = FindNode(canvas->Root(), "Result.Rank");
                if (!rank)
                    throw std::runtime_error("Rank must render an image instead of a placeholder.");
                const auto *sprite = rank->GetComponent<SpriteVisualComponent>();
                if (!sprite)
                    throw std::runtime_error("Rank must own an image component.");
                Check(renderer.ImagePath(sprite->Style().normalImage).stem().wstring() == test.rank,
                      "Rank PNG must match the exact six-decimal accuracy boundary.");
                auto accuracyNumber = AccuracyText(result.summary.accuracy);
                accuracyNumber.pop_back();
                const auto *accuracy = FindNode(canvas->Root(), "Result.Accuracy");
                Check(accuracy && accuracy->GetComponent<TextVisualComponent>()->Text() == accuracyNumber,
                      "Each rank case displays its accuracy truncated to two decimals.");
                const auto bounds = rank->Bounds();
                const auto native = renderer.GetImageSize(sprite->Style().normalImage).value_or(Size{});
                Check(bounds.width > 0 && bounds.height > 0 && bounds.x >= 485,
                      "Every rank must retain its aspect ratio inside the ring.");
                Check(bounds.y >= 342 && bounds.x + bounds.width <= 721.01F && bounds.y + bounds.height <= 460.01F,
                      "Every rank must retain its aspect ratio inside the ring.");
                Check(std::abs(bounds.width / bounds.height - native.width / native.height) < .001F,
                      "Every rank must retain its aspect ratio inside the ring.");
            };
            checkRank();
            windowSize.SetClientSize({960, 1080});
            view->OnResize(960, 1080);
            checkRank();
            view->Shutdown();
            Check(visuals.CanvasCount() == 0, "Rank view must release its Canvas on shutdown.");
        }
    }
    std::unique_ptr<IPlayResult> FixtureResult()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.name = "Result regression";
        for (int i = 0; i < 3; ++i)
            pattern.notes.push_back(
                {.position = {0, {i, 4}}, .keyType = 1, .sourceOrder = static_cast<std::size_t>(i)});
        auto loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "Result fixture must load.");
        loaded.session->SetResultInitialTime(RhythmTime{-2'000'000});
        for (const std::int64_t us : {0, 510'000, 990'000})
            static_cast<void>(loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{us}));
        return loaded.session->TakeResult(PlayEndReason::Completed, RhythmTime{1'000'000});
    }
    void TestMillisecondHistogram()
    {
        TaikoPlayResult result;
        for (const std::int64_t error : {-1500, -500, -499, 0, 499, 500, 1500})
            result.timingErrors.push_back({.error = RhythmDuration{error}, .grade = JudgementGrade::Max});
        const Rect scatter{0, 0, 400, 100}, histogram{0, 200, 400, 120};
        auto graph = taiko_result_ui::BuildGraphs(result, scatter, histogram);
        const auto firstBar = 2 + result.timingErrors.size();
        Check(graph.maximumBinCount == 3 && graph.rectangles.size() == firstBar + 5,
              "Symmetric half-ms boundaries must produce five occupied 1ms bins and three zero-bin inputs.");
        const auto &zero = graph.rectangles[firstBar + 2].bounds;
        Check(zero.x < histogram.width / 2 && zero.x + zero.width > histogram.width / 2 &&
                  std::abs(zero.height - histogram.height) < .001F,
              "The zero-ms bin must be centered on zero and its height must represent the full count.");
        for (std::size_t i = firstBar + 1; i < graph.rectangles.size(); ++i)
            Check(std::abs(graph.rectangles[i].bounds.x - graph.rectangles[i - 1].bounds.x - 2) < .001F,
                  "Adjacent histogram bars must be exactly 1ms apart on the shared error axis.");
        const auto narrow = taiko_result_ui::BuildGraphs(result, scatter, histogram, 3);
        Check(narrow.maximumBinCount == graph.maximumBinCount && narrow.rectangles.size() == graph.rectangles.size(),
              "A minimum pixel width must never merge the 1ms bins or change their counts.");
        for (std::size_t i = firstBar; i < narrow.rectangles.size(); ++i)
            Check(narrow.rectangles[i].bounds.width >= 3 && narrow.rectangles[i].bounds.x >= histogram.x &&
                      narrow.rectangles[i].bounds.x + narrow.rectangles[i].bounds.width <=
                          histogram.x + histogram.width,
                  "Small viewports must keep bars visible and inside the plot.");
        result.timingErrors = {{.error = RhythmDuration{-125'000}}, {.error = RhythmDuration{126'000}}};
        graph = taiko_result_ui::BuildGraphs(result, scatter, histogram);
        Check(graph.halfRangeMilliseconds == 130 && graph.maximumBinCount == 1 && graph.rectangles.size() == 6,
              "Expanding the error axis must preserve 1ms bin resolution instead of keeping 41 wide bins.");
        Check(graph.rectangles.back().bounds.width < 2,
              "Expanding the error axis must preserve 1ms bin resolution instead of keeping 41 wide bins.");
        result.timingErrors = {{.error = RhythmDuration{-1'000'000'000'000}},
                               {.error = RhythmDuration{1'000'000'000'000}}};
        graph = taiko_result_ui::BuildGraphs(result, scatter, histogram);
        Check(graph.rectangles.size() == 6 && graph.maximumBinCount == 1,
              "Large outliers must allocate only the occupied bins.");
        for (const auto &rectangle : graph.rectangles)
            Check(std::isfinite(rectangle.bounds.x) && std::isfinite(rectangle.bounds.width) &&
                      rectangle.bounds.width > 0,
                  "Sparse outlier graphs must keep finite positive geometry.");
    }
    bool SameColor(Color left, Color right)
    {
        const bool sameRgb = left.red == right.red && left.green == right.green && left.blue == right.blue;
        return sameRgb && left.alpha == right.alpha;
    }
    void TestHistogramJudgementColors()
    {
        TaikoPlayResult result;
        result.timingErrors = {{.error = RhythmDuration{4500}, .grade = JudgementGrade::Max},
                               {.error = RhythmDuration{4501}, .grade = JudgementGrade::Perfect},
                               {.error = RhythmDuration{4900}, .grade = JudgementGrade::Perfect},
                               {.error = RhythmDuration{15000}, .grade = JudgementGrade::Great},
                               {.error = RhythmDuration{35000}, .grade = JudgementGrade::Good},
                               {.error = RhythmDuration{70000}, .grade = JudgementGrade::Bad}};
        const Rect scatter{0, 0, 400, 100}, histogram{0, 200, 400, 120};
        const auto graph = taiko_result_ui::BuildGraphs(result, scatter, histogram);
        const auto firstBar = 2 + result.timingErrors.size();
        Check(graph.maximumBinCount == 3 && graph.rectangles.size() == firstBar + 5,
              "Peak frequency must sum every judgement in the same 1ms bin.");
        const auto &max = graph.rectangles[firstBar];
        const auto &perfect = graph.rectangles[firstBar + 1];
        Check(max.bounds.x == perfect.bounds.x && max.bounds.width == perfect.bounds.width &&
              std::abs(max.bounds.y - histogram.y) < .001F,
              "Mixed MAX/PERFECT must stack in one bin, preserving each count and the total height.");
        Check(std::abs(max.bounds.height - histogram.height / 3) < .001F &&
              std::abs(perfect.bounds.y - max.bounds.y - max.bounds.height) < .001F &&
              std::abs(perfect.bounds.y + perfect.bounds.height - histogram.y - histogram.height) < .001F,
              "Mixed MAX/PERFECT must stack in one bin, preserving each count and the total height.");
        for (const auto [bar, sample] :
             {std::pair{0, 0}, std::pair{1, 1}, std::pair{2, 3}, std::pair{3, 4}, std::pair{4, 5}})
            Check(SameColor(graph.rectangles[firstBar + bar].color, graph.rectangles[2 + sample].color),
                  "Every histogram judgement color must match the corresponding scatter sample.");
        std::ranges::reverse(result.timingErrors);
        const auto reversed = taiko_result_ui::BuildGraphs(result, scatter, histogram);
        for (std::size_t i = firstBar; i < graph.rectangles.size(); ++i)
        {
            Check(SameColor(graph.rectangles[i].color, reversed.rectangles[i].color) &&
                      graph.rectangles[i].bounds.x == reversed.rectangles[i].bounds.x &&
                      graph.rectangles[i].bounds.y == reversed.rectangles[i].bounds.y,
                  "Histogram stack order must be stable regardless of the input record order.");
            Check(graph.rectangles[i].bounds.height == reversed.rectangles[i].bounds.height,
                  "Histogram stack order must be stable regardless of the input record order.");
        }
    }
    void TestGraphsAndView()
    {
        auto result = FixtureResult();
        auto *taiko = dynamic_cast<TaikoPlayResult *>(result.get());
        if (!taiko)
            throw std::runtime_error("Taiko result must retain its concrete data.");
        // Give the view a score distinct from accuracy to catch accidental recomputation.
        taiko->summary.score = 12'345'678;
        const Rect scatter{0, 0, 500, 150}, histogram{550, 0, 500, 150};
        auto data = taiko_result_ui::BuildGraphs(*taiko, scatter, histogram);
        Check(data.maximumBinCount == 1 && data.halfRangeMilliseconds == 100 && data.startSeconds == -2,
              "Graph axes must cover real time/error samples and retain signed timing.");
        Check(data.endSeconds == 1, "Graph axes must cover real time/error samples and retain signed timing.");
        Check(data.rectangles.size() == 8,
              "Three timing inputs must yield three scatter points and three histogram bars.");
        for (const auto &rect : data.rectangles)
        {
            Check(std::isfinite(rect.bounds.x) && std::isfinite(rect.bounds.y) && rect.bounds.width > 0,
                  "Graph primitives must have valid bounded geometry.");
            Check(rect.bounds.height > 0, "Graph primitives must have valid bounded geometry.");
        }
        // Stress only graph data, without creating thousands of widget nodes.
        const auto sample = taiko->timingErrors.front();
        taiko->timingErrors.insert(taiko->timingErrors.end(), 10'000, sample);
        NullRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        auto &options=taiko->summary.playOptions;
        options.scrollSpeed=2;options.ignoreScrollEffects=true;options.metronome=true;options.mirror=true;
        options.random.enabled=true;options.randomSeed=987654321;options.random.attemptProbability=.35;
        options.accelerate=1.5;options.judgeLevel=JudgeLevel{60};SetTaikoMaxStrokes(options,3);
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        auto view = CreateResultView(*result, visuals, texts, skin, *theme,
                                     {L"Recorded song", L"Recorded creator", true, L"Recorded artist"});
        view->Initialize({meshes, textRendering, renderer, audio, windowSize});
        view->SetVisible(true);
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas)
            throw std::runtime_error("Result Canvas must exist.");
        const auto textOf = [&](std::string_view name) -> std::wstring
        {
            const auto *node = FindNode(canvas->Root(), name);
            const auto *text = node ? node->GetComponent<TextVisualComponent>() : nullptr;
            return text ? std::wstring(text->Text()) : std::wstring{};
        };
        Check(HasText(*canvas, texts.Get("Result.maximumCombo")) && textOf("Result.Score") == L"12,345,678",
              "The result must display the carried score inside the ring and the maximum combo beside accuracy.");
        Check(textOf("Result.MaximumCombo") == std::to_wstring(taiko->summary.maximumCombo) + L"/" +
                                                   std::to_wstring(taiko->summary.totalNotes),
              "The maximum combo reads as reached out of the notes that can add to it.");
        // Note Statistics: combo-counted notes out of each group, then ticks taken out of all ticks.
        Check(taiko->groups[0].succeeded == 3u && textOf("Result.NoteStatistics.0") == L"3/3",
              "Three GREAT normal notes read 3/3 under Notes.");
        Check(textOf("Result.NoteStatistics.1") == L"0/0" && textOf("Result.NoteStatistics.3") == L"0/0",
              "Empty groups and ticks read 0/0.");
        Check(HasText(*canvas, texts.Get("Result.groupTitle")) && HasText(*canvas, texts.Get("Result.groups.1")) &&
                  !HasText(*canvas, L"97.26%"),
              "The group panel is Note Statistics with counts, not accuracies.");
        for(const auto key:{"scrollSpeed","mirror","random","accelerate","judgeLevel","ignoreScrollEffects"})
            Check(FindNode(canvas->Root(),std::string("Result.Option.")+key)!=nullptr,"Applied play option renders a result icon.");
        // The [PlayOptions] table owns option letters: the result tile and the record row read NSV from one key.
        const std::wstring nsv(texts.Get("PlayOptions.ignoreScroll"));
        const auto tokens = RecordOptionTokens(options, RecordOptionMarksOf(texts), std::nullopt);
        Check(nsv == L"NSV" && textOf("Result.OptionValue.ignoreScrollEffects") == nsv &&
                  std::ranges::find(tokens, nsv) != tokens.end(),
              "The result tile and the record row show the texts' one NSV.");
        Check(textOf("Result.OptionValue.mirror") == texts.Get("PlayOptions.mirrorTile"), "The Mirror tile reads the texts.");
        Check(FindNode(canvas->Root(),"Result.Option.metronome")==nullptr,"The metronome does not change the play and has no tile.");
        Check(FindNode(canvas->Root(),"Result.Option.mode")==nullptr,"The mode is the top-left badge, not a tile.");
        Check(FindNode(canvas->Root(),"Result.Option.hpGauge")==nullptr,"The default HP gauge is a plain play and has no tile.");
        Check(textOf("Result.OptionValue.accelerate")==L"1.5x" && textOf("Result.OptionValue.random")==L"35%",
              "Tiles show the Accelerate rate and the Random probability.");
        Check(textOf("Result.OptionValue.scrollSpeed")==L"2x" && textOf("Result.OptionValue.judgeLevel")==L"60",
              "Tiles show the Overall Speed in the play options' multiplier unit and the JudgeLevel.");
        {
            // A changed stroke count: the afterimage icon with the count under it.
            Check(FindNode(canvas->Root(),"Result.Option.maxStrokes")!=nullptr && textOf("Result.OptionValue.maxStrokes")==L"3",
                  "Max strokes other than the default shows its count tile.");
        }
        {
            // The options in a fixed order, Accelerate first and Max strokes last, centred under the ring in one row.
            const auto boundsOf=[&](std::string_view name){return FindNode(canvas->Root(),name)->BoundsInCanvas();};
            const auto first=boundsOf("Result.Option.accelerate"),middle=boundsOf("Result.Option.ignoreScrollEffects"),
                       last=boundsOf("Result.Option.maxStrokes"),ring=boundsOf("Result.RankRing");
            Check(first.x<middle.x && middle.x<last.x && first.y==last.y,"Eight option tiles share one row, Accelerate first.");
            const float rowCenter=(first.x+last.x+last.width)*.5F,ringCenter=ring.x+ring.width*.5F;
            Check(std::abs(rowCenter-ringCenter)<1 && first.y+first.height<=ring.y,"The tile row is centred below the ring.");
        }
        Check(HasText(*canvas, L"Accuracy") && HasText(*canvas, L"Recorded song") &&
              HasText(*canvas, L"Recorded creator"),
              "Result view must display the recorded accuracy truncated to two decimals.");
        Check(HasText(*canvas, L"Recorded artist") &&
              textOf("Result.Accuracy") + L"%" == AccuracyText(taiko->summary.accuracy),
              "Result view must display the recorded accuracy truncated to two decimals.");
        const auto packets = canvas->BuildDrawList();
        const auto *banner = FindNode(canvas->Root(), "Result.SongBanner");
        const auto *song = FindText(canvas->Root(), L"Recorded song");
        const auto *artist = FindText(canvas->Root(), L"Recorded artist");
        const auto *creator = FindText(canvas->Root(), L"Recorded creator");
        const auto *rank = FindNode(canvas->Root(), "Result.RankRing");
        if (!banner || !song || !artist)
            throw std::runtime_error("Result must retain each metadata element independently.");
        if (!creator || !rank)
            throw std::runtime_error("Result must retain each metadata element independently.");
        namespace layout = taiko_result_ui::layout;
        const auto columns = layout::ColumnsFor(1280);
        Check(banner->Bounds().width == 1280 && banner->Bounds().height == 72 && song->Bounds().x == 145,
              "Song, artist and creator share the top banner; the rank ring is centred in the middle column.");
        Check(song->Bounds().y == 720 - 41 && artist->Bounds().x == 145 && artist->Bounds().y == 720 - 61,
              "Song, artist and creator share the top banner; the rank ring is centred in the middle column.");
        Check(creator->Bounds().x + creator->Bounds().width <= 1248.01F && creator->Bounds().y >= 720 - 72 &&
              std::abs(rank->Bounds().x + 172 - (columns.centerX + columns.sideWidth / 2)) < .01F,
              "Song, artist and creator share the top banner; the rank ring is centred in the middle column.");
        Check(columns.sideWidth == 414,
              "Song, artist and creator share the top banner; the rank ring is centred in the middle column.");
        const auto inside = [](Rect b, Rect area)
        {
            const bool insideColumns = b.x >= area.x - .01F && b.x + b.width <= area.x + area.width + .01F;
            return insideColumns && b.y >= area.y - .01F && b.y + b.height <= area.y + area.height + .01F;
        };
        const Rect ringBox{columns.centerX + columns.sideWidth / 2 - layout::RingOuterRadius,
                           720 - layout::RingCenterY - layout::RingOuterRadius, layout::RingOuterRadius * 2,
                           layout::RingOuterRadius * 2};
        for (const auto &packet : packets)
            if (const auto *batch = PacketBatch(packet))
                for (const auto &primitive : *batch)
                {
                    const bool inHistogramOrScatter =
                        inside(primitive.bounds, layout::Bounds(layout::HistogramPlot(columns))) ||
                        inside(primitive.bounds, layout::Bounds(layout::ScatterPlot(columns)));
                    Check(inHistogramOrScatter || inside(primitive.bounds, layout::Bounds(layout::HpPlot)) ||
                              inside(primitive.bounds, ringBox),
                          "Graph samples, the HP clear line and ring slices must stay inside their plots.");
                }
        Check(std::ranges::count_if(packets, [](const auto &packet) { return PacketBatch(packet) != nullptr; }) == 3 &&
                  packets.size() < 260,
              "Without images the error graphs, the HP graph and the judgement ring are one batch each, with constant widget count.");
        InputState input;
        for (int i = 0; i < 20; ++i)
            Check(!view->Update(input, 0.0), "Idle result view must not leave the Scene.");
        Check(canvas->BuildDrawList().size() == packets.size(), "Idle updates must not rebuild graph nodes.");
        const auto *retry = FindNode(canvas->Root(), "Result.Retry");
        const auto *replay = FindNode(canvas->Root(), "Result.Replay");
        if (!retry || !replay)
            throw std::runtime_error("Result retry/replay nodes must exist.");
        Check(retry->IsEnabled() && !replay->IsEnabled(),
              "Retry is available for a played selection; Replay is off for a result without one.");
        Check(retry->Bounds().x == 1040 && retry->Bounds().width == 240 && retry->Bounds().height == 84,
              "Retry rises above the bottom bar at the right edge with the Replay text button beside it.");
        Check(retry->Bounds().y == 0 && replay->Bounds().x == 915 && replay->Bounds().width == 125,
              "Retry rises above the bottom bar at the right edge with the Replay text button beside it.");
        Check(replay->Bounds().height == 64,
              "Retry rises above the bottom bar at the right edge with the Replay text button beside it.");
        const auto click = [&](const Visual2DNode &button)
        {
            const auto b = button.BoundsInCanvas();
            Visual2DInputRouter router;
            PointerInput p;
            p.available = true;
            p.position = {b.x + b.width / 2, b.y + b.height / 2};
            p.leftButtonDown = p.leftButtonPressed = true;
            router.Process(*canvas, p);
            p.leftButtonDown = p.leftButtonPressed = false;
            p.leftButtonReleased = true;
            router.Process(*canvas, p);
            router.Reset(*canvas);
        };
        click(*retry);
        Check(Asks<ResultCommand::Retry>(view->Update(input, 0.0)), "A retry click must emit the neutral retry action.");
        click(*replay);
        Check(!view->Update(input, 0.0), "Disabled replay must not emit any action.");
        texts.SetLanguage(Language::English);
        Check(!view->Update(input, 0.0) && HasText(*canvas, texts.Get("Result.groupTitle")),
              "Result strings must follow the shared language catalog.");
        // Shared tooltips: Back with its keys, the score, the option chips and the chart creator.
        const auto rest = [&](std::string_view name) -> std::wstring
        {
            const auto *target = FindNode(canvas->Root(), name);
            if (!target)
                throw std::runtime_error("Result tooltip target must exist.");
            const auto b = target->BoundsInCanvas();
            InputState pointed;
            InputStateTestAccess::Mouse(pointed, {b.x + b.width / 2, b.y + b.height / 2});
            static_cast<void>(view->Update(pointed, .3));
            static_cast<void>(view->Update(pointed, .3));
            // The engine plate exists only while a hint shows; a hint of keys alone has no label.
            const auto *tip = FindNode(canvas->Root(), "Tooltip");
            if (!tip || !tip->IsVisible())
                return L"(hidden)";
            const auto *label = FindNode(*tip, "Tooltip.Label");
            return label ? std::wstring(label->GetComponent<TextVisualComponent>()->Text()) : std::wstring{};
        };
        Check(rest("Result.Back").empty(), "Back hints only its keys, Esc / Enter.");
        {
            std::size_t chips = 0;
            if (const auto *tip = FindNode(canvas->Root(), "Tooltip"))
                for (const auto &child : tip->Children())
                    chips += child->Name() == "Tooltip.Key" ? 1 : 0;
            Check(chips == 2, "Back's hint shows the Esc and Enter key chips.");
        }
        Check(rest("Result.Score") == texts.Get("Tooltips.score"), "Resting on the score names it.");
        Check(rest("Result.Option.random") == texts.Get("PlayOptions.random"),
              "Resting on an option tile names the option.");
        Check(rest("Result.Rank") == L"(hidden)", "Parts without a hint show none.");
        view->SetVisible(false);
        Check(FindNode(canvas->Root(), "Tooltip") == nullptr, "Hiding the result hides its hint.");
        view->SetVisible(true);
        for (const Size size : {Size{1024, 768}, Size{2560, 1080}, Size{720, 1280}})
        {
            windowSize.SetClientSize({static_cast<std::uint32_t>(size.width), static_cast<std::uint32_t>(size.height)});
            view->OnResize(static_cast<std::uint32_t>(size.width), static_cast<std::uint32_t>(size.height));
            const auto *root = FindNode(canvas->Root(), "Result.Content");
            if (!root)
                throw std::runtime_error("Result content node must exist after resize.");
            const auto bounds = root->BoundsInCanvas();
            Check(bounds.width <= canvas->LogicalSize().width && bounds.height <= canvas->LogicalSize().height,
                  "The authored result panel must fit narrow and wide screens.");
        }
        {
            // A window dragged to another size lays the screen out again each step: timed and printed, with the part
            // the graph data takes, for the 10,003 timing samples.
            constexpr int Steps = 20;
            auto begin = std::chrono::steady_clock::now();
            for (int step = 0; step < Steps; ++step)
            {
                const auto width = static_cast<std::uint32_t>(1024 + step * 16);
                windowSize.SetClientSize({width, 768});
                view->OnResize(width, 768);
            }
            const std::chrono::duration<double, std::milli> resized = std::chrono::steady_clock::now() - begin;
            begin = std::chrono::steady_clock::now();
            for (int step = 0; step < Steps; ++step)
                Check(!taiko_result_ui::BuildGraphs(*taiko, scatter, histogram).rectangles.empty(), "The graphs have data.");
            const std::chrono::duration<double, std::milli> graphs = std::chrono::steady_clock::now() - begin;
            std::cout << "perf: result resize step " << resized.count() / Steps << " ms, of which graph data about "
                      << graphs.count() / Steps << " ms\n";
        }
        const auto *back = FindNode(canvas->Root(), "Result.Back");
        if (!back)
            throw std::runtime_error("Result return button must exist.");
        const auto bounds = back->BoundsInCanvas();
        Visual2DInputRouter pointerRouter;
        PointerInput pointer;
        pointer.available = true;
        pointer.position = {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
        pointer.leftButtonDown = pointer.leftButtonPressed = true;
        pointerRouter.Process(*canvas, pointer);
        pointer.leftButtonDown = pointer.leftButtonPressed = false;
        pointer.leftButtonReleased = true;
        pointerRouter.Process(*canvas, pointer);
        Check(Asks<ResultCommand::Back>(view->Update(input, 0.0)),
              "The result button click must request returning to song select.");
        pointerRouter.Reset(*canvas);
        view->Shutdown();
        Check(visuals.CanvasCount() == 0, "Result view must release its owned Canvas.");
        taiko->timingErrors.clear();
        data = taiko_result_ui::BuildGraphs(*taiko, scatter, histogram);
        Check(data.rectangles.size() == 2 && data.maximumBinCount == 0, "Empty graphs must not invent samples.");
    }
    // Closing the game right after plays still keeps every queued record: the writer's destructor finishes them.
    // The plate over the ring that names an auto play: on its result only, apart from everything around it on every
    // shape of window. A player's 100% has none.
    void TestAutoPlayPlate()
    {
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        for (const WindowResolution size : {WindowResolution{1024, 768}, WindowResolution{1280, 720},
                                            WindowResolution{2560, 1080}, WindowResolution{3440, 1440},
                                            WindowResolution{3840, 1080}, WindowResolution{720, 1280}})
            for (const bool autoPlay : {true, false})
            {
                NullRenderer renderer;
                ScreenVisual2DManager visuals;
                visuals.Initialize(renderer, {static_cast<float>(size.width), static_cast<float>(size.height)});
                FixedWindowSize windowSize{{size.width, size.height}};
                TaikoPlayResult result;
                result.summary.accuracy = AccuracyScore::FromUnits(AccuracyScore::MaximumUnits);
                result.summary.score = 100'000'000;
                result.summary.playOptions.autoPlay = autoPlay;
                result.summary.playOptions.mirror = true;
                auto view = CreateResultView(result, visuals, texts, skin, *theme);
                view->Initialize({meshes, textRendering, renderer, audio, windowSize});
                const auto *canvas = visuals.FindCanvas(1);
                if (!canvas)
                    throw std::runtime_error("Result Canvas missing.");
                const auto *plate = FindNode(canvas->Root(), "Result.AutoPlay");
                const auto *label = FindNode(canvas->Root(), "Result.AutoPlayText");
                Check((plate != nullptr) == autoPlay && (label != nullptr) == autoPlay,
                      "Only an auto play is called one, however well a player played.");
                Check(!FindNode(canvas->Root(), "Result.Option.autoPlay") && FindNode(canvas->Root(), "Result.Option.mirror"),
                      "The plate says it; the option tiles stay what they are.");
                if (plate && label)
                {
                    Check(label->GetComponent<TextVisualComponent>()->Text() == texts.Get("Replay.autoPlay"),
                          "It has the replay screen's words.");
                    const auto boundsOf = [canvas](const std::string_view name) {
                        const auto *node = FindNode(canvas->Root(), name);
                        if (!node)
                            throw std::runtime_error("A result part is missing.");
                        return node->BoundsInCanvas();
                    };
                    const auto box = plate->BoundsInCanvas();
                    const auto ring = boundsOf("Result.RankRing"), banner = boundsOf("Result.SongBanner");
                    Check(std::abs(box.x + box.width * .5F - (ring.x + ring.width * .5F)) < .5F, "It is centred on the ring.");
                    Check(box.y >= ring.y + ring.height && box.y + box.height <= banner.y,
                          "It stands between the ring and the banner.");
                    const auto area = boundsOf("Result.Content");
                    Check(box.x >= area.x && box.x + box.width <= area.x + area.width, "It is on the screen.");
                }
                view->Shutdown();
            }
    }

    void TestRecordWriterFinishesQueuedSaves()
    {
        const auto directory=std::filesystem::temp_directory_path()/
            ("YOUMU-record-writer-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(directory);
        struct Cleanup { std::filesystem::path path; ~Cleanup(){std::error_code e;std::filesystem::remove_all(path,e);} } cleanup{directory};
        const auto database=directory/"plays.sqlite3", patternPath=directory/"fixture.ymp";
        PlayRecord record;record.patternPath=patternPath;record.mode="Taiko";record.totalNotes=record.processedNotes=1;
        record.chartVersion=std::string(64,'a');
        record.replay=RecordedReplay{std::vector<std::byte>(1000,std::byte{7})};
        std::shared_ptr<const RecordSave> last,refused;
        {
            RecordWriter writer;
            for(int i=0;i<3;++i)
                last=writer.Enqueue(database,record);
            auto inconsistent=record;inconsistent.processedNotes=2;
            refused=writer.Enqueue(database,inconsistent);
        }
        Check(last->Finished()&&!last->Error(),"The record writer finishes its queue before it is destroyed.");
        Check(last->RecordId()==3,"A finished save names the record it stored.");
        Check(refused->Finished()&&refused->Error()&&!refused->RecordId(),"A failed save names no record.");
        Check(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(patternPath,record.chartVersion),"Taiko","",0,10)).size()==3,"Every queued record is kept.");
        const auto replay=record_results::Replay(PlayRecordStore(database).LoadReplay(3));
        Check(replay&&replay->data==record.replay->data,
              "The writer keeps each record's replay.");
    }
    // A save that fails after its result screen is gone (nobody holds its status) is still in the game log, with why.
    void TestRecordWriterLogsFailures()
    {
        const ScopedTestFolder folder(std::filesystem::temp_directory_path(), L"YOUMU-record-log");
        const auto database=folder.Path()/"plays.sqlite3";
        PlayRecord record;record.patternPath=folder.Path()/"fixture.ymp";record.mode="Taiko";
        record.totalNotes=record.processedNotes=1;record.chartVersion=std::string(64,'a');
        const game_log::Session log(folder.Path()/"Logs",1,folder.Path());
        const auto save=[&]{RecordWriter writer;static_cast<void>(writer.Enqueue(database,record));};
        const auto failures=[&]{
            std::ifstream file(log.File(),std::ios::binary);
            const std::string text{std::istreambuf_iterator<char>(file),{}};
            std::size_t count=0;
            for(auto at=text.find("] record not saved: ");at!=text.npos;at=text.find("] record not saved: ",at+1))
            {
                Check(text.find("\r\n",at)>at+std::string_view("] record not saved: ").size(),"The line says why.");
                ++count;
            }
            return count;
        };
        save();
        Check(failures()==0,"A kept record writes no failure.");
        {
            // Another program holds the file.
            const HANDLE held=CreateFileW(database.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
            Check(held!=INVALID_HANDLE_VALUE,"The test holds the record file.");
            save();
            CloseHandle(held);
        }
        Check(failures()==1,"A record that could not be saved is logged once.");
        save();
        Check(failures()==1&&record_results::Records(PlayRecordStore(database).Query(record_results::Chart(record.patternPath,record.chartVersion),"Taiko","",0,10)).size()==2,
              "The next save works and logs nothing.");
    }
    // A window that holds one finished drag, as the engine's does until the game takes it.
    class DraggedWindow final : public IWindowControl
    {
      public:
        std::optional<WindowPosition> dropped;
        WindowResolution ClientSize() const noexcept override { return {1280, 720}; }
        std::variant<std::vector<WindowResolution>, std::string> DisplayResolutions() const override
        {
            return std::vector<WindowResolution>{};
        }
        std::optional<std::string> SetClientSize(WindowResolution) override { return std::nullopt; }
        std::optional<WindowPosition> TakeUserMove() noexcept override { return std::exchange(dropped, std::nullopt); }
    };
    // Another program's hold on the record database: every save waits for it (the store's busy timeout).
    class DatabaseHold final
    {
      public:
        explicit DatabaseHold(const std::filesystem::path &database)
        {
            Check(sqlite3_open16(database.c_str(), &db_) == SQLITE_OK, "The test opens the record database.");
            Check(sqlite3_exec(db_, "BEGIN EXCLUSIVE", nullptr, nullptr, nullptr) == SQLITE_OK,
                  "The test holds the record database.");
        }
        ~DatabaseHold()
        {
            sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
            sqlite3_close_v2(db_);
        }
        DatabaseHold(const DatabaseHold &) = delete;
        DatabaseHold &operator=(const DatabaseHold &) = delete;

      private:
        sqlite3 *db_{};
    };
    // What the game saves when Windows ends the session (YOUMUGame::OnSessionEnding calls SaveAtSessionEnd): the
    // options and a finished window drag first, then the queued records, for a limited time. Nothing changed writes
    // nothing, a second call writes nothing twice, and an option changed afterwards is written by the exit.
    void TestSessionEndSave()
    {
        const ScopedTestFolder folder(std::filesystem::temp_directory_path(), L"YOUMU-session-end");
        const auto file = folder.Path() / "Option.ini", database = folder.Path() / "plays.sqlite3",
                   patternPath = folder.Path() / "fixture.ymp";
        std::ofstream(file) << "[General]\nGlobalOffsetMs=3\n";
        PlayRecord record;record.patternPath=patternPath;record.mode="Taiko";record.totalNotes=record.processedNotes=1;
        record.chartVersion=std::string(64,'a');
        record.replay=RecordedReplay{std::vector<std::byte>(1000,std::byte{7})};
        const auto storedRecords = [&] {
            // One page, the largest Query gives, holds every record this test stores (1 + 2 + Rounds).
            constexpr std::size_t LargestPage = 100;
            return record_results::Records(PlayRecordStore(database).Query(record_results::Chart(patternPath, record.chartVersion), "Taiko", "", 0, LargestPage)).size();
        };
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings settings(file, assets);
        Check(!settings.Load() && !settings.HasUnwrittenChanges(), "The option file loads.");
        DraggedWindow window;
        RecordWriter writer;
        constexpr std::chrono::seconds Generous{30};
        constexpr std::chrono::milliseconds Short{200};

        Check(SaveAtSessionEnd(settings, &window, writer, Generous).empty() && settings.FileWrites() == 0,
              "With nothing changed and nothing queued a session end writes nothing.");
        Check(SaveAtSessionEnd(settings, nullptr, writer, Generous).empty() && settings.FileWrites() == 0,
              "A run without a window saves the same way.");

        auto values = settings.Values();
        values.volumes.music = 150;
        Check(!settings.Save(values), "A volume is taken.");
        window.dropped = WindowPosition{120, 80};
        const auto queued = writer.Enqueue(database, record);
        Check(SaveAtSessionEnd(settings, &window, writer, Generous).empty(), "A session end saves everything.");
        Check(settings.FileWrites() == 1 && !settings.HasUnwrittenChanges(), "The options are in the file.");
        Check(queued->Finished() && !queued->Error() && storedRecords() == 1,
              "The queued record is stored before the session end answers.");
        {
            OptionSettings nextRun(file, assets);
            Check(!nextRun.Load() && nextRun.Values().volumes.music == 150 &&
                      nextRun.Values().windowPosition == WindowPosition{120, 80},
                  "The next run reads the volume and where the drag left the window.");
        }
        Check(SaveAtSessionEnd(settings, &window, writer, Generous).empty() && settings.FileWrites() == 1,
              "A second session end writes nothing twice.");

        // The game went on after the session end (Windows ended nothing yet): its later changes are written too.
        values = settings.Values();
        values.globalOffsetMs = -12;
        Check(!settings.Save(values), "An offset is taken after the session end.");
        Check(SaveOptionsAtExit(settings, &window).empty() && settings.FileWrites() == 2 && !settings.HasUnwrittenChanges(),
              "The exit writes what changed after the session end.");

        // The database is held longer than the wait: the options are written first, the wait ends at its limit and
        // says that records were left.
        std::shared_ptr<const RecordSave> held;
        {
            const DatabaseHold hold(database);
            static_cast<void>(writer.Enqueue(database, record));
            held = writer.Enqueue(database, record);
            values = settings.Values();
            values.keyBeamOpacity = 40;
            Check(!settings.Save(values), "The key beam is taken.");
            const auto started = std::chrono::steady_clock::now();
            const auto problems = SaveAtSessionEnd(settings, &window, writer, Short);
            const auto took = std::chrono::steady_clock::now() - started;
            Check(problems.size() == 1 && problems.front().find("records") != std::string::npos,
                  "A session end that ran out of time says that records were left.");
            Check(settings.FileWrites() == 3 && !settings.HasUnwrittenChanges(), "The options were written before the wait.");
            Check(took >= Short && took < std::chrono::seconds(2), "The wait for the records ends at its limit.");
            Check(!held->Finished(), "The record behind the held database is still queued.");
        }
        Check(writer.WaitForQueued(Generous) && held->Finished(), "The queued saves end once the database is free.");
        Check(SaveAtSessionEnd(settings, &window, writer, Generous).empty() && settings.FileWrites() == 3,
              "A later session end finds everything saved.");

        // Many session ends in a row, each with a new option value and a new record: every one is on disk when its
        // call returns.
        const std::size_t storedBefore = storedRecords();
        constexpr int Rounds = 40;
        for (int round = 0; round < Rounds; ++round)
        {
            values = settings.Values();
            values.globalOffsetMs = round;
            Check(!settings.Save(values), "A new offset is taken.");
            const auto save = writer.Enqueue(database, record);
            Check(SaveAtSessionEnd(settings, &window, writer, Generous).empty() && save->Finished() && !save->Error(),
                  "Each of many session ends saves its record.");
        }
        Check(settings.FileWrites() == 3 + Rounds && storedRecords() == storedBefore + Rounds,
              "Many session ends write each change once and keep every record.");
    }
    void TestResultRecordSaving()
    {
        const auto directory=std::filesystem::temp_directory_path()/
            ("YOUMU-result-record-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(directory);
        struct Cleanup { std::filesystem::path path; ~Cleanup(){std::error_code e;std::filesystem::remove_all(path,e);} } cleanup{directory};
        const auto database=directory/"plays.sqlite3", patternPath=directory/"fixture.ymp";
        std::ofstream(patternPath)<<"Mode: Taiko";
        NullRenderer renderer;ScreenVisual2DManager visuals;visuals.Initialize(renderer,{1280,720});
        TextCatalog texts("Client/Texts/Languages");MeshRenderSystem meshes;TextRenderSystem textRendering;AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        PatternDocument pattern;pattern.sourcePath=patternPath;pattern.mode="Taiko";
        PlaySessionOptions options;options.play.random.enabled=true;options.play.randomSeed=123;options.play.judgeLevel=JudgeLevel{65};
        auto loaded=TaikoMode(options).CreateSession(pattern);
        Check(loaded.Succeeded(),"Result persistence fixture loads its actual session summary.");
        // A session from a document has no files to name; a play loads them and so has a version a record keeps.
        loaded.session->SetChartVersion(record_results::TestChartVersion);
        auto result=loaded.session->TakeResult(PlayEndReason::Interrupted,RhythmTime{});
        ResultViewContext display;display.recordDatabase=database;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};RecordWriter writer;
        const UiFonts fonts{assets};
        const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        PlayResultSlot slot;
        ResultScene scene(std::move(result),visuals,texts,skin,*theme,writer,display,{},
                          ResultMusic{PhantomCore::Borrowed<PlayResultSlot>(slot),{}});
        // The scene borrows the services until its Shutdown, as in the game.
        const EngineServices services{meshes, textRendering, renderer, audio, windowSize};
        scene.Initialize(services);scene.BeginScene();
        InputState input;SceneManager manager;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds{5};
        bool saved{};
        while(std::chrono::steady_clock::now()<deadline)
        {
            scene.Update({0,0,0,input,audio,{}},manager);
            if(std::filesystem::exists(database))
            {
                const auto records=record_results::Records(PlayRecordStore(database).Query(record_results::Chart(patternPath),"Taiko","JudgeLevel = 65 AND Random = true",0,10));
                if(records.size()==1){saved=true;Check(records[0].options.randomSeed==123&&!records[0].completed,"Result worker saves actual options and interrupted state.");break;}
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        Check(saved,"Entering the production result scene persists exactly one local record.");
        for(int i=0;i<5;++i)scene.Update({0,0,0,input,audio,{}},manager);
        Check(record_results::Records(PlayRecordStore(database).Query(record_results::Chart(patternPath),"Taiko","",0,10)).size()==1,"Repeated result updates do not duplicate records.");
        {
            const auto save=slot.TakeSave();
            Check(save&&save->Finished()&&save->RecordId()==1,"The result screen leaves its save for song select.");
            Check(!slot.TakeSave(),"The save is taken once.");
        }
        {
            // The saved line is developer information: Debug builds show it, Release builds do not.
            const auto *line=scene.RecordStatusLine();
            Check(line!=nullptr&&line->IsVisible()==DebugBuild,"The saved record line shows only in Debug builds.");
            const auto *text=line!=nullptr?line->GetComponent<TextVisualComponent>():nullptr;
            Check(text!=nullptr&&text->Text()==texts.Get("Records.saved"),"The line says the record was saved.");
        }
        scene.Shutdown();
    }
    // A folder where the database file belongs makes every save fail until it is removed.
    // Risk report item 3: Retry opens the played chart again through PlaySessionLoader like song select, so a chart
    // that no longer opens fails on the result screen instead of throwing from the play Scene.
    void TestRetryOfBrokenChart()
    {
        const auto directory = std::filesystem::temp_directory_path() /
            ("YOUMU-retry-broken-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(directory);
        struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code e; std::filesystem::remove_all(path, e); } } cleanup{directory};
        GameplayLaunchRequest played;
        played.patternPath = directory / "gone.ymp"; // Deleted while the result was on screen.
        played.mode = "Taiko";
        GameplayLaunchStore store;
        ChartLoadWorkers workers;
        const BuiltInAssets assets = InstallTestAssets();
        GameplayRetry retry(store, played, workers, LocalOffsetFilePath(assets.ExecutableDirectory()));
        SceneManager manager;
        std::unique_ptr<IPlayResult> result; // A Retry leaves it alone.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        auto progress = retry.Advance(manager, result);
        while (progress.state == IResultLaunch::Progress::State::Loading && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
            progress = retry.Advance(manager, result);
        }
        Check(progress.state == IResultLaunch::Progress::State::Failed && !progress.error.empty(),
              "Retry of a chart that no longer opens fails with its cause.");
        Check(!store.TakeValidatedSession(), "A failed Retry hands no session to the play Scene.");
    }

    void TestResultRecordSaveFailure()
    {
        const auto directory=std::filesystem::temp_directory_path()/
            ("YOUMU-result-record-failure-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(directory);
        struct Cleanup { std::filesystem::path path; ~Cleanup(){std::error_code e;std::filesystem::remove_all(path,e);} } cleanup{directory};
        const auto database=directory/"plays.sqlite3", patternPath=directory/"fixture.ymp";
        std::ofstream(patternPath)<<"Mode: Taiko";
        NullRenderer renderer;ScreenVisual2DManager visuals;visuals.Initialize(renderer,{1280,720});
        TextCatalog texts("Client/Texts/Languages");MeshRenderSystem meshes;TextRenderSystem textRendering;AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        PatternDocument pattern;pattern.sourcePath=patternPath;pattern.mode="Taiko";
        InputState idle,enter,escape;
        InputStateTestAccess::Key(enter,VK_RETURN);
        InputStateTestAccess::Key(escape,VK_ESCAPE);
        for(const bool fixFirst:{false,true})
        {
            std::filesystem::create_directories(database);
            auto loaded=TaikoMode(PlaySessionOptions{}).CreateSession(pattern);
            Check(loaded.Succeeded(),"Record failure fixture loads its actual session summary.");
            loaded.session->SetChartVersion(record_results::TestChartVersion); // As a play of the fixture's file has.
            ResultViewContext display;display.recordDatabase=database;
            const BuiltInAssets assets = InstallTestAssets();
            SkinSetSelection skin{assets};RecordWriter writer;
            const UiFonts fonts{assets};
            const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            ResultScene scene(loaded.session->TakeResult(PlayEndReason::Interrupted,RhythmTime{}),visuals,texts,skin,*theme,writer,display);
            // The scene borrows the services until its Shutdown, as in the game.
            const EngineServices services{meshes, textRendering, renderer, audio, windowSize};
            scene.Initialize(services);scene.BeginScene();
            SceneManager manager;
            const auto &alert=scene.RecordAlert();
            // Back or Retry reaching the view would throw here: this manager has no song select and no retry.
            const auto waitForAlert=[&]{
                const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds{5};
                while(!alert.IsOpen()&&std::chrono::steady_clock::now()<deadline)
                {
                    scene.Update({0,0,0,idle,audio,{}},manager);
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
                Check(alert.IsOpen(),"A failed record save opens the shared alert.");
                scene.Update({0,0,0,idle,audio,{}},manager);
            };
            waitForAlert();
            {
                // A failed save is named on the line in every build.
                const auto *line=scene.RecordStatusLine();
                const auto *text=line!=nullptr?line->GetComponent<TextVisualComponent>():nullptr;
                Check(line!=nullptr&&line->IsVisible(),"A failed save shows its line in every build.");
                Check(text!=nullptr&&text->Text()==texts.Get("Records.saveError"),"The line says the record was not saved.");
            }
            const auto &content=alert.Content();
            Check(content.kind==AlertKind::Error &&
                  content.title==L"Record not saved"&& content.detail.starts_with(database.wstring()) &&
                  content.buttons.size()==2&& content.buttons[0].cancel,
                  "The alert names the record file and offers Close and Retry.");
            Check(content.buttons[1].primary, "The alert names the record file and offers Close and Retry.");
            if(fixFirst)
            {
                std::filesystem::remove(database);
                scene.Update({0,0,0,enter,audio,{}},manager);
                Check(!alert.IsOpen(),"Enter retries the save and closes the alert.");
                const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds{5};
                bool saved{};
                while(!saved&&std::chrono::steady_clock::now()<deadline)
                {
                    scene.Update({0,0,0,idle,audio,{}},manager);
                    saved=std::filesystem::is_regular_file(database)&&
                          record_results::Records(PlayRecordStore(database).Query(record_results::Chart(patternPath),"Taiko","",0,10)).size()==1;
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
                Check(saved&&!alert.IsOpen(),"A retry after the cause is gone saves the record once.");
            }
            else
            {
                scene.Update({0,0,0,enter,audio,{}},manager);
                Check(!alert.IsOpen(),"Retry closes the alert while it saves again.");
                waitForAlert();
                // A click on Retry chooses it as Enter does: the alert closes and the save is tried again.
                const auto *retry=alert.ButtonNode(1);
                if(retry==nullptr)
                    throw std::runtime_error("The alert has its Retry button.");
                const auto bounds=retry->BoundsInCanvas();
                const Point centre{bounds.x+bounds.width/2,bounds.y+bounds.height/2};
                // One input carried across both frames, as the window keeps it: the release follows the press.
                InputState pointer;
                InputStateTestAccess::Button(pointer,centre,true);
                scene.Update({0,0,0,pointer,audio,{}},manager);
                InputStateTestAccess::Button(pointer,centre,false);
                scene.Update({0,0,0,pointer,audio,{}},manager);
                Check(!alert.IsOpen(),"A click on Retry closes the alert while it saves again.");
                waitForAlert();
                scene.Update({0,0,0,escape,audio,{}},manager);
                Check(!alert.IsOpen(),"A repeated failure asks again, and Close (Esc) keeps the result screen.");
                std::filesystem::remove(database);
            }
            scene.Shutdown();
        }
    }
    class ReturnRoute final : public GameScene
    {
      public:
        void Initialize(const EngineServices &) override
        {
        }
        void Update(const UpdateContext &, SceneManager &) override
        {
        }
        void Render(const RenderContext &) override
        {
        }
        void Shutdown() noexcept override
        {
        }
    };
    // The production Retry loads the played chart (GameplayRetry); this fixture hands over an in-memory session.
    class FixtureRetry final : public IResultLaunch
    {
      public:
        explicit FixtureRetry(std::function<void()> prepare) : prepare_(std::move(prepare)) {}
        [[nodiscard]] Progress Advance(SceneManager &manager, std::unique_ptr<IPlayResult> &) override
        {
            prepare_();
            Check(manager.ChangeScene(RhythmTestSceneId), "Retry queues the play Scene.");
            return {Progress::State::Entered, {}};
        }
        void Cancel() noexcept override {}

      private:
        std::function<void()> prepare_;
    };
    class TransitionGame final : public SceneGameClient
    {
      public:
        explicit TransitionGame(bool &verified) : verified_(verified)
        {
        }
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig config;
            config.showWindow = false;
            config.audio.allowNoSoundFallback = false;
            config.renderRateOverrideHz = 60;
            return config;
        }

      protected:
        std::string_view InitialSceneId() const noexcept override
        {
            return RhythmTestSceneId;
        }
        void RegisterScenes(SceneManager &scenes) override
        {
            PrepareSession();
            Check(scenes.RegisterScene<RhythmTestScene>(std::string(RhythmTestSceneId),
                                                        SceneRetention::DestroyOnExit, std::ref(launch_),
                                                        std::ref(AudioPlayback()), std::ref(workers_),
                                                        std::ref(ScreenVisuals()), std::cref(skins_),
                                                        std::cref(theme_), std::cref(assets_), false,
                                                        std::ref(texts_), std::ref(pending_)),
                  "Register production gameplay Scene.");
            Check(scenes.RegisterScene(std::string(ResultSceneId),
                                       SceneRetention::DestroyOnExit,
                                       [this]
                                       {
                                           ++resultCreations_;
                                           auto pending = pending_.Take();
                                           resultData_ = pending.result.get();
                                           Check(resultData_ != nullptr, "Factory requires moved play data.");
                                           const auto played = launch_.Snapshot();
                                           ResultViewContext display{L"Retry fixture", L"Regression", true};
                                           display.backgroundPath = played.backgroundPath;
                                           display.backgroundOffsetX = played.backgroundOffsetX;
                                           display.backgroundOffsetY = played.backgroundOffsetY;
                                           return std::make_unique<ResultScene>(
                                               std::move(pending.result), ScreenVisuals(), texts_, skins_, theme_, records_,
                                               std::move(display),
                                               std::make_unique<FixtureRetry>([this] { PrepareSession(); }));
                                       }),
                  "Register production Result Scene.");
            Check(scenes.RegisterScene<ReturnRoute>(std::string(LobbySceneId),
                                                    SceneRetention::KeepAlive),
                  "Register test return route.");
            leasesAtStart_ = ScreenVisuals().LiveLeases();
            Check(resultCreations_ == 0 && pending_.Empty(), "Result construction must be deferred.");
        }
        void OnClientInitialized(const EngineServices &services) override
        {
            windowControl_ = services.windowControl;
        }
        void OnClientUpdated(const UpdateContext &context) override
        {
            if (context.input.WasKeyPressed(VK_SPACE) || context.input.WasKeyPressed(VK_ESCAPE))
                std::fprintf(stderr, "Native transition control edge: Space=%d Esc=%d scene=%s\n",
                    context.input.WasKeyPressed(VK_SPACE), context.input.WasKeyPressed(VK_ESCAPE),
                    std::string(Scenes().CurrentSceneId()).c_str());
            if (context.totalSeconds >= 12)
            {
                std::fprintf(stderr, "Result timeout: scene=%s sessions=%zu results=%zu canvases=%zu retry=%d return=%d\n",
                    std::string(Scenes().CurrentSceneId()).c_str(), sessionCreations_, resultCreations_,
                    ScreenVisuals().CanvasCount(), retryRequested_, returnRequested_);
                for (ScreenCanvasId id = 1; id <= 5; ++id)
                    if (const auto* canvas = ScreenVisuals().FindCanvas(id))
                        for (const auto name : {"Hud.Error.Cause", "Progress.CurrentTime", "Progress.TotalTime"})
                            if (const auto* node = FindNode(canvas->Root(), name))
                                if (const auto* text = node->GetComponent<TextVisualComponent>())
                                {
                                    const auto value = text->Text();
                                    std::fprintf(stderr, "Canvas %llu %s: %.*ls\n",
                                        static_cast<unsigned long long>(id), name,
                                        static_cast<int>(value.size()), value.data());
                                }
            }
            Check(context.totalSeconds < 12, "Result transition regression timed out.");
            ShareSongSelectBackground();
            if (Scenes().CurrentSceneId() == ResultSceneId && !retryRequested_)
            {
                const auto &summary = resultData_->Summary();
                Check(summary.endReason == PlayEndReason::Completed && summary.processedNotes == 1 &&
                      summary.unprocessedNotes == 0, "All notes must finalize before the three-second Result delay.");
                Check(context.totalSeconds >= 4.9, "All notes must finalize before the three-second Result delay.");
                // The play failed (its only note was missed): its failure showed before the result (FAIL-01).
                Check(summary.IsFailed() && context.totalSeconds >= 4.9 + GameplaySessionController::FailingDuration - 0.2,
                      "A failed play shows its failure before its result.");
                Check(summary.hpGauges.size() == 1 && summary.hpGauges.front().applicable &&
                      summary.hpGauges.front().percent == 0,
                      "An automatic MISS must transfer its final HP and fail the clear gate.");
                Check(!summary.IsCleared(), "An automatic MISS must transfer its final HP and fail the clear gate.");
                Check(resultCreations_ == 1 && pending_.Empty() && ScreenVisuals().CanvasCount() == 1,
                      "The moved result must survive gameplay Scene/Canvas destruction.");
                Check(!ScreenVisuals().FindCanvas(1),
                      "The moved result must survive gameplay Scene/Canvas destruction.");
                // The first attempt owns loading Canvas 1, gameplay Canvas 2 and its failure's Canvas 3.
                auto *canvas = ScreenVisuals().FindCanvas(4);
                if (!canvas)
                    throw std::runtime_error("The production Result Canvas must be active.");
                Check(canvas->ViewportSize().width == static_cast<float>(ResizedWindow.width) &&
                          canvas->ViewportSize().height == static_cast<float>(ResizedWindow.height),
                      "The Result Scene made after a resolution change is laid out for the new size.");
                const auto *background = FindNode(canvas->Root(), "Result.Sky");
                if (!background) throw std::runtime_error("The played result BG must survive gameplay destruction.");
                // A lease at the file's size finds the result's own lease of the chart BG.
                Check(background->GetComponent<SpriteVisualComponent>()->Style().normalImage.value ==
                          RequireImageLease(ScreenVisuals(), assets_.ResolveDefaultSkin(L"InGame/InputPanel.png")).Get().value,
                      "Actual Result rendering retains the played chart BG after gameplay Canvas destruction.");
                for (const auto name : {"Result.RingSlices", "Result.HpGraph", "Result.Graphs"})
                {
                    const auto *graph = FindNode(canvas->Root(), name);
                    const auto *sprite = graph ? graph->GetComponent<SpriteVisualComponent>() : nullptr;
                    Check(sprite && sprite->Style().normalImage && !graph->GetComponent<RectangleBatchVisual>(),
                          "The ring and the graphs are images drawn once, not rectangles drawn every frame.");
                }
                const auto *retry = FindNode(canvas->Root(), "Result.Retry");
                if (!retry)
                    throw std::runtime_error("The retry button must exist.");
                Check(retry->IsEnabled(), "The retry button must be enabled.");
                const auto bounds = retry->BoundsInCanvas();
                PointerInput p;
                p.available = true;
                p.position = {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
                p.leftButtonDown = p.leftButtonPressed = true;
                Visual2DInputRouter router;
                router.Process(*canvas, p);
                p.leftButtonDown = p.leftButtonPressed = false;
                p.leftButtonReleased = true;
                router.Process(*canvas, p);
                router.Reset(*canvas);
                retryRequested_ = true;
            }
            else if (Scenes().CurrentSceneId() == RhythmTestSceneId && retryRequested_ &&
                     !returnRequested_)
            {
                Check(sessionCreations_ == 2 && resultCreations_ == 1 && pending_.Empty(),
                      "Retry must construct a fresh session and destroy the old Result Canvas.");
                Check(!ScreenVisuals().FindCanvas(4),
                      "Retry must construct a fresh session and destroy the old Result Canvas.");
                // Gameplay creates its Canvas only after asynchronous resources
                // are ready. Scene entry alone is not presentation readiness.
                // Retry owns loading Canvas 5 while asynchronously preparing 6.
                auto *gameplay = ScreenVisuals().FindCanvas(6);
                if (!gameplay) return;
                Check(ScreenVisuals().CanvasCount() == 2 && FindNode(gameplay->Root(), "Hud.HP.Fill") &&
                          !FindNode(gameplay->Root(), "Hud.HP.Fill")->IsVisible(),
                      "Retry owns loading/gameplay Canvases and starts the fresh HP fill at zero.");
                Check(Scenes().ChangeScene(LobbySceneId), "Queue returning after retry.");
                returnRequested_ = true;
            }
            else if (Scenes().CurrentSceneId() == LobbySceneId && returnRequested_)
            {
                Check(ScreenVisuals().CanvasCount() == 0 && resultCreations_ == 1,
                      "Leaving Result must destroy its transient Canvas.");
                Check(sharedDuringPlay_, "The play screen leased song select's picture while it played.");
                Check(ScreenVisuals().LiveLeases() == leasesAtStart_ + 1 && ScreenVisuals().LeaseCount(songSelect_.Get()) == 1,
                      "Back at song select, only its own lease is left: play and result ended theirs.");
                verified_ = true;
                Scenes().Quit();
            }
        }

      private:
        // Song select keeps leasing the selected chart's BG through play, result and back, read at the play Scene's
        // screen fit (its loading Canvas, the first one) so both hold the same picture; while it plays the picture has
        // two leases.
        void ShareSongSelectBackground()
        {
            const bool firstPlay = Scenes().CurrentSceneId() == RhythmTestSceneId && !retryRequested_;
            const auto *loading = firstPlay ? FindCanvasWith(ScreenVisuals(), "Loading.Background") : nullptr;
            if (loading == nullptr)
                return;
            if (!songSelect_)
            {
                songSelect_ = RequireImageLease(ScreenVisuals(), assets_.ResolveDefaultSkin(L"InGame/InputPanel.png"),
                                                         ScreenImageFit(loading->ViewportSize()));
                // The resolution changes while it plays, as from the options: the Result Scene made afterwards is laid
                // out for the new size.
                Check(windowControl_ != nullptr && !windowControl_->SetClientSize(ResizedWindow),
                      "The window changes size during the play.");
            }
            sharedDuringPlay_ = sharedDuringPlay_ || ScreenVisuals().LeaseCount(songSelect_.Get()) == 2;
        }
        void PrepareSession()
        {
            PatternDocument pattern;
            pattern.name = "Automatic completion regression";
            pattern.mode = "Taiko";
            pattern.notes.push_back({.keyType = 1});
            // Normal alone: with Floating one MISS of a one-note chart would still leave Hard and Lunatic.
            PlaySessionOptions options;
            options.play.hpGauge = HpGaugeKind::Normal;
            auto loaded = TaikoMode{options}.CreateSession(pattern);
            Check(loaded.Succeeded(), "Transition fixture must load.");
            GameplayLaunchRequest request;
            request.backgroundPath = assets_.ResolveDefaultSkin(L"InGame/InputPanel.png");
            request.backgroundOffsetX = 70;
            request.backgroundOffsetY = -25;
            launch_.SetValidated(std::move(request), std::move(loaded.session));
            ++sessionCreations_;
        }
        bool &verified_;
        bool retryRequested_{};
        bool returnRequested_{};
        std::size_t sessionCreations_{};
        std::size_t resultCreations_{};
        ChartLoadWorkers workers_;
        // The assets, fonts and skin selection the fixture lends, as wWinMain and the game client do; declared before
        // the Scenes borrow them.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        // The record writer the Result Scene borrows, as the game client lends its own.
        RecordWriter records_;
        GameplayLaunchStore launch_;
        PlayResultSlot pending_;
        const IPlayResult *resultData_{};
        TextCatalog texts_{assets_};
        // Song select's lease of the BG (the base class's ScreenVisuals outlives it) and the live leases at start.
        ImageLease songSelect_;
        std::size_t leasesAtStart_{};
        // Run's window control, lent from Initialize until Shutdown; the size the window changes to during the play.
        IWindowControl *windowControl_{};
        static constexpr WindowResolution ResizedWindow{1024, 576};
        bool sharedDuringPlay_{};
    };
} // namespace
int main()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        TestRecordWriterFinishesQueuedSaves();
        TestRecordWriterLogsFailures();
        TestSessionEndSave();
        TestResultRecordSaving();
        TestResultRecordSaveFailure();
        TestRetryOfBrokenChart();
        TestFailureOverlay();
        TestControlUsageOverlay();
        TestHpCurveGeometry();
        TestUtf8Text();
        TestChartBackground();
        TestInitialWindowSize();
        TestAccuracyText();
        TestJudgementRing();
        TestAccuracyPercentFollowsNumber();
        TestAccuracyRanks();
        TestMillisecondHistogram();
        TestHistogramJudgementColors();
        TestGraphsAndView();
        TestAutoPlayPlate();
        bool verified{};
        Check(Run(std::make_unique<TransitionGame>(verified)) == 0 && verified,
              "Actual D3D12 Result transition must complete.");
        std::puts("Result ranks (21 boundary cases), graphs, two-decimal truncated display, ownership and actual deferred "
                  "transition passed.");
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    catch (...)
    {
        std::fputs("Unknown Result test failure.\n", stderr);
        return 1;
    }
}
