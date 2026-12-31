#include "../ChartFixtures.h"
#include "App/AssetPaths.h"
#include "YOUMUAssets.h"
#include "CanvasQueries.h"
#include "GameScene/RhythmTestScene/Submodules/GameplayFailView.h"
#include "GameScene/RhythmTestScene/Submodules/GameplayJudgementView.h"
#include "GameScene/RhythmTestScene/Submodules/GameplayPresenter.h"
#include "Presentation/Gameplay/PlayBackground.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/Gameplay/GameplayInputView.h"
#include "Presentation/HpGaugeColors.h"
#include "TestAssets.h"
#include "DrawPacketQueries.h"
#include "Mode/Results/IPlayResultCollector.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "Parsing/ChartParser.h"
#include "Presentation/LaneKeyBeam.h"
#include "Presentation/ModePresentation.h"
#include "Presentation/UiErrorLine.h"
#include "Taiko/TaikoMode.h"
#include "Time/RhythmTimer.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <crtdbg.h>
#include <cstdio>
#include <format>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include "../TestFailureReporting.h"

using namespace PhantomCore;

namespace
{

    void Check(const bool condition, const char *message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }
    bool Near(const float left, const float right)
    {
        return std::abs(left - right) < 0.001F;
    }
    Visual2DNode *Find(Visual2DNode &root, const std::string_view name)
    {
        if (root.Name() == name)
            return &root;
        for (const auto &child : root.Children())
            if (auto *found = Find(*child, name))
                return found;
        return nullptr;
    }
    Visual2DNode &Node(Visual2DNode &root, const std::string_view name)
    {
        auto *node = Find(root, name);
        Check(node != nullptr, "Expected judgement node missing.");
        return *node;
    }
    // Visible timing-guide hit lines (Judgement.HitLine.<n>).
    std::size_t VisibleHitLines(Visual2DNode &root)
    {
        std::size_t count = 0;
        for (std::size_t i = 0; auto *line = Find(root, "Judgement.HitLine." + std::to_string(i)); ++i)
            count += line->IsVisible() ? 1 : 0;
        return count;
    }
    Color Tint(Visual2DNode &node)
    {
        return node.GetComponent<SpriteVisualComponent>()->Style().normal;
    }
    bool SameRgb(const Color left, const Color right)
    {
        return Near(left.red, right.red) && Near(left.green, right.green) && Near(left.blue, right.blue);
    }
    std::size_t NodeCount(const Visual2DNode &root)
    {
        std::size_t count = 1;
        for (const auto &child : root.Children())
            count += NodeCount(*child);
        return count;
    }
    class AssetRenderer final : public Visual2DRenderSystem
    {
      public:
        std::size_t loads{};
        std::map<std::uint64_t, std::filesystem::path> paths;
        // The size a skin's own picture of that file name has, in place of the file's.
        std::map<std::wstring, Size> skinSizes;
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &path, ImageFit) override
        {
            // Read the real embedded/fallback PNG metadata, without a GPU.
            std::ifstream file(path, std::ios::binary);
            std::array<unsigned char, 24> header{};
            file.read(reinterpret_cast<char *>(header.data()), static_cast<std::streamsize>(header.size()));
            Check(file.gcount() == static_cast<std::streamsize>(header.size()) && header[0] == 137 && header[1] == 'P',
                  "Judgement sprite must resolve to a real PNG.");
            const auto dimension = [&header](const std::size_t offset)
            {
                return (static_cast<std::uint32_t>(header[offset]) << 24) |
                       (static_cast<std::uint32_t>(header[offset + 1]) << 16) |
                       (static_cast<std::uint32_t>(header[offset + 2]) << 8) |
                       static_cast<std::uint32_t>(header[offset + 3]);
            };
            const auto id = ++loads;
            paths[id] = path;
            const auto other = skinSizes.find(path.filename().wstring());
            sizes_[id] = other != skinSizes.end()
                             ? other->second
                             : Size{static_cast<float>(dimension(16)), static_cast<float>(dimension(20))};
            return ImageHandle{id};
        }
        std::optional<Size> GetImageSize(const ImageHandle image) const noexcept override
        {
            const auto found = sizes_.find(image.value);
            return found != sizes_.end() ? std::optional{found->second} : std::nullopt;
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
        // A Canvas drawn once into a picture: made only when a test asks, and then counted with what it was made of.
        struct CanvasPicture
        {
            std::uint32_t width{}, height{};
            std::size_t strips{}; // The Canvas's nodes named Strip (ScreenCut's).
        };
        bool makesCanvasImages{};
        std::vector<CanvasPicture> canvasPictures;
        std::size_t releasedCanvasPictures{};
        std::variant<ImageHandle, std::string> CreateCanvasImage(const Visual2DCanvas &canvas, const std::uint32_t width,
                                                                 const std::uint32_t height) override
        {
            if (!makesCanvasImages)
                return ImageHandle{};
            canvasPictures.push_back({width, height, StripsUnder(canvas.Root())});
            const auto id = CanvasPictureBase + canvasPictures.size();
            sizes_[id] = {static_cast<float>(width), static_cast<float>(height)};
            return ImageHandle{id};
        }
        void ReleaseImage(const ImageHandle image) noexcept override
        {
            releasedCanvasPictures += image.value > CanvasPictureBase;
        }
        [[nodiscard]] static bool IsCanvasPicture(const ImageHandle image) noexcept { return image.value > CanvasPictureBase; }

      private:
        static constexpr std::uint64_t CanvasPictureBase = 1'000'000;
        [[nodiscard]] static std::size_t StripsUnder(const Visual2DNode &node)
        {
            std::size_t count = node.Name() == "Strip" ? 1 : 0;
            for (const auto &child : node.Children())
                count += StripsUnder(*child);
            return count;
        }
        std::map<std::uint64_t, Size> sizes_;
    };
    NoteEvent Event(const NoteEventType type, const JudgementGrade grade, const RhythmDuration error = {})
    {
        NoteEvent event;
        event.type = type;
        event.judgement = {grade, error, 1.0};
        return event;
    }
    void CheckOverlay(Visual2DNode &root, const std::string_view word)
    {
        constexpr std::array names{"MAX",          "PERFECT",          "GREAT",          "GOOD",         "BAD", "MISS",
                                   "POOR",         "Recovery.MAX",     "Recovery.PERFECT", "Recovery.GREAT",
                                   "Recovery.GOOD"};
        for (const auto name : names)
            Check(Node(root, "Lane.Judgement." + std::string(name)).IsVisible() == (word == name),
                  "Exactly the expected judgement image must be visible.");
    }
    std::wstring LabelText(Visual2DNode &root, std::string_view name)
    {
        return std::wstring(Node(root, std::string(name)).GetComponent<TextVisualComponent>()->Text());
    }
    // The panel pieces sit edge to edge, keep the wings and the centre at their
    // authored width and sample the matching columns of the one panel image.
    void CheckTimingPanel(Visual2DNode &root, const float outerHalf)
    {
        constexpr std::array<float, 6> columns{0, 128, 192, 332, 396, 524};
        const std::array<float, 6> edges{-outerHalf, -outerHalf + 128, -70, 70, outerHalf - 128, outerHalf};
        for (std::size_t i = 0; i < 5; ++i)
        {
            auto &piece = Node(root, "Judgement.Panel." + std::to_string(i));
            const auto bounds = piece.Bounds();
            Check(Near(bounds.x, edges[i]) && Near(bounds.width, edges[i + 1] - edges[i]),
                  "Timing panel pieces must abut and keep wings and centre at their authored width.");
            Check(Near(bounds.y, 56.0F - 112.0F) && Near(bounds.height, 112.0F),
                  "The panel spans 56 above to 56 below the bar's bottom.");
            const auto &sprite = *piece.GetComponent<SpriteVisualComponent>();
            Check(Near(sprite.UvOffset().x, columns[i] / 524) &&
                      Near(sprite.UvScale().x, (columns[i + 1] - columns[i]) / 524),
                  "Each panel piece samples its own columns of Hud.TimingPanel.");
            Check(Near(sprite.Style().normal.alpha, 1.0F), "The panel PNG is drawn as authored, with no tint.");
        }
        const auto early = Node(root, "Judgement.Caption.0").Bounds();
        const auto late = Node(root, "Judgement.Caption.1").Bounds();
        Check(Near(early.x, -outerHalf + 52) && Near(late.x + late.width, outerHalf - 52) && Near(early.y, 37.0F),
              "EARLY and LATE sit in the panel's wings.");
    }
    void TestAverageError(GameplayJudgementView &view, Visual2DNode &root)
    {
        const auto average = [&root] { return LabelText(root, "Judgement.Average"); };
        Check(average() == L"—" && LabelText(root, "Judgement.AverageUnit") == L"ms",
              "Before any hit line is drawn the mean shows the explicit empty value.");
        view.Present(Event(NoteEventType::HitAccepted, JudgementGrade::Great, RhythmDuration{12'000}));
        view.Present(Event(NoteEventType::HitAccepted, JudgementGrade::Great, RhythmDuration{12'200}));
        Check(average() == L"+12.1", "A late mean of the drawn lines shows a plus sign and tenths.");
        view.Present(Event(NoteEventType::HitAccepted, JudgementGrade::Good, RhythmDuration{-43'100}));
        Check(average() == L"−6.3", "An early mean shows a typographic minus.");
        view.Update(5.2);
        Check(average() == L"—", "Lines that have faded out no longer count, so the mean empties with them.");
        view.Present(Event(NoteEventType::HitAccepted, JudgementGrade::Max, RhythmDuration{-40}));
        Check(average() == L"0.0", "A mean that rounds to zero has no sign.");
        view.Reset();
        Check(average() == L"—", "Reset removes the lines and the mean.");
        // The 51st line pushes the oldest out early; that line stops counting at once.
        view.Present(Event(NoteEventType::HitAccepted, JudgementGrade::Bad, RhythmDuration{100'000}));
        for (int i = 0; i < 50; ++i)
            view.Present(Event(NoteEventType::HitAccepted, JudgementGrade::Max, RhythmDuration{}));
        Check(average() == L"0.0", "A line being pushed out by the 50-line limit is not part of the mean.");
        view.Reset();
    }
    void TestGuideAndOverlays()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280.0F, 720.0F});
        // On the heap: tests keep their stack small (Debug borrow checks make the Canvas and view larger).
        const auto canvasOwner = std::make_unique<Visual2DCanvas>();
        Visual2DCanvas &canvas = *canvasOwner;
        auto &lane = canvas.Root().CreateChild("Lane");
        lane.Transform().SetRotationRollPitchYaw(0.0F, 0.0F, -HalfPi);
        auto &circle = CreateSprite(lane, {30.0F, 40.0F, 96.0F, 96.0F}, {}, "Circle");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto viewOwner = std::make_unique<GameplayJudgementView>(skin, fonts);
        GameplayJudgementView &view = *viewOwner;
        TextCatalog texts{assets};
        const AccuracyRange base;
        view.Initialize(visuals, canvas, circle, base, texts);
        auto &root = canvas.Root();
        auto &marker = Node(root, "Judgement.HitLine.0");
        auto &bad = Node(root, "Judgement.Band.4");
        auto &margin = Node(root, "Judgement.Margin");
        Check(!marker.IsVisible() && Near(bad.NodeSize().width, 378.0F), "Initial guide uses base BAD +/-90ms.");
        Check(Near(margin.NodeSize().width, 420.0F), "Guide includes 10ms margin on each side.");
        Check(Find(root, "Judgement.Caption.2") == nullptr, "The zero line needs no separate 0 caption.");
        CheckTimingPanel(root, 262.0F);
        const auto zero = Node(root, "Judgement.Zero").Bounds();
        Check(Near(zero.y, -20.0F) && Near(zero.height, 52.0F), "The zero line runs past both ends of the hit lines.");
        TestAverageError(view, root);
        for (std::size_t index = 0; index < base.Bands().size(); ++index)
        {
            auto &band = Node(root, "Judgement.Band." + std::to_string(index));
            const auto color = band.GetComponent<SpriteVisualComponent>()->Style().normal;
            const auto beamColor =
                LaneKeyBeam::GradeColor(static_cast<JudgementGrade>(index));
            Check(Near(color.red, beamColor.red) && Near(color.green, beamColor.green) &&
                      Near(color.blue, beamColor.blue),
                  "Each independent band must match the key-beam grade color.");
        }
        const std::array words{"MAX", "PERFECT", "GREAT", "GOOD", "BAD"};
        for (std::size_t index = 0; index < words.size(); ++index)
        {
            view.Reset();
            const auto type = index == 4 ? NoteEventType::InputRejected : NoteEventType::HitAccepted;
            view.Present(Event(type, static_cast<JudgementGrade>(index), -base.Bands()[index].halfWindow));
            CheckOverlay(root, words[index]);
            Check(marker.IsVisible() && marker.Bounds().x < 0.0F, "Early input must place the hit line to the left.");
            Check(SameRgb(Tint(marker), LaneKeyBeam::GradeColor(static_cast<JudgementGrade>(index))),
                  "A hit line takes its judgement's band colour.");
            const auto overlay = Node(root, "Lane.Judgement." + std::string(words[index])).BoundsInCanvas();
            const auto target = circle.BoundsInCanvas();
            Check(Near(overlay.x + overlay.width * 0.5F, target.x + target.width * 0.5F) &&
                      Near(overlay.y, target.y + target.height + 6.0F),
                  "The judgement word sits centred just above the judgement circle, 6 clear of it.");
            Check(overlay.height < target.height * 0.5F && overlay.width < target.width * 1.5F,
                  "Only the word is shown: no ring around the judgement circle.");
            const auto& world = Node(root, "Lane.Judgement." + std::string(words[index])).Transform().WorldMatrix();
            const auto right = TransformDirection({1, 0, 0}, world);
            Check(Near(right.x, 1.0F) && Near(right.y, 0.0F),
                  "Lettering must remain upright in the rotated lane.");
        }
        view.Reset();
        view.Present(Event(NoteEventType::HitAccepted, JudgementGrade::Good, RhythmDuration{54'500}));
        Check(marker.Bounds().x > 0.0F, "Late input must place the hit line to the right.");
        Check(Near(Tint(marker).alpha, 0.0F) && Near(marker.NodeSize().width, 0.0F),
              "A hit line starts transparent and zero wide.");
        Check(Near(marker.NodeSize().height, 48.0F) && Near(marker.Bounds().y, 6.0F),
              "A hit line is 48 tall, pivoted on the 12px colour bar's centre.");
        view.Update(0.1);
        Check(Near(Node(root, "Lane.Judgement.GOOD").GetComponent<SpriteVisualComponent>()->Style().normal.alpha,
                   0.5F),
              "Judgement overlay must fade over 200ms.");
        Check(Near(Tint(marker).alpha, 0.6F) && Near(marker.NodeSize().width, 4.0F),
              "A hit line reaches 0.6 alpha and 4px after its 100ms fade-in.");
        view.Update(0.1);
        CheckOverlay(root, "");
        view.Update(2.4);
        Check(marker.IsVisible() && Near(Tint(marker).alpha, 0.3F), "A hit line fades out linearly over 5s.");
        view.Update(2.49);
        Check(marker.IsVisible(), "A hit line remains until its 5s fade-out ends.");
        view.Update(0.02);
        Check(!marker.IsVisible(), "A hit line disappears after its fade-out.");

        view.Reset();
        view.Present(Event(NoteEventType::InputRejected, JudgementGrade::Max));
        CheckOverlay(root, "POOR");
        Check(Near(marker.Bounds().x, 0.0F), "Zero-error POOR keeps the actual input timing.");
        Check(SameRgb(Tint(marker), LaneKeyBeam::WrongInputColor()), "A POOR hit line uses the POOR beam colour.");
        view.Reset();
        view.Present(Event(NoteEventType::InputRejected, JudgementGrade::Miss));
        CheckOverlay(root, "");
        Check(VisibleHitLines(root) == 0, "Empty/out-of-range input must not show POOR or a hit line.");
        view.Present(Event(NoteEventType::TickAccepted, JudgementGrade::Unjudged));
        CheckOverlay(root, "");
        view.Present(Event(NoteEventType::TickRejected, JudgementGrade::Unjudged));
        CheckOverlay(root, "");
        Check(VisibleHitLines(root) == 0, "A wrong colour over a tick only leaves it unprocessed: no POOR word or line.");
        NoteProcessResult rejectedTick;
        rejectedTick.events.push_back(Event(NoteEventType::TickRejected, JudgementGrade::Unjudged));
        const auto rejectedColor = LaneKeyBeam::InputColor(rejectedTick);
        Check(rejectedColor.red > .9F && rejectedColor.green > .9F && rejectedColor.blue > .9F,
              "A wrong colour over a tick keeps the plain white beam, not the POOR colour.");
        view.Present(Event(NoteEventType::Missed, JudgementGrade::Miss, RhythmDuration{500'000}));
        CheckOverlay(root, "MISS");
        Check(VisibleHitLines(root) == 0, "Automatic MISS must not invent an input hit line.");
        // BAD recovery: the GOOD..MAX that answers an early BAD or a POOR shows the purple-tinted word.
        for (const auto [grade, word] : std::array<std::pair<JudgementGrade, const char *>, 4>{
                 {{JudgementGrade::Max, "Recovery.MAX"},
                  {JudgementGrade::Perfect, "Recovery.PERFECT"},
                  {JudgementGrade::Great, "Recovery.GREAT"},
                  {JudgementGrade::Good, "Recovery.GOOD"}}})
        {
            auto recovered = Event(NoteEventType::HitAccepted, grade);
            recovered.recovery = true;
            view.Present(recovered);
            CheckOverlay(root, word);
        }
        view.Present(Event(NoteEventType::InputRejected, JudgementGrade::Bad, RhythmDuration{-70'000}));
        CheckOverlay(root, "BAD");
        auto leftAtBad = Event(NoteEventType::Missed, JudgementGrade::Miss, RhythmDuration{500'000});
        leftAtBad.leftAtEarlyBad = true;
        view.Present(leftAtBad);
        CheckOverlay(root, "BAD");

        const auto count = NodeCount(root);
        const auto loads = renderer.loads;
        const AccuracyRange sync{"sync", 50, AccuracyRange::DefaultLevel50Bands(), RhythmDuration{10'000}};
        auto synced = Event(NoteEventType::HitAccepted, JudgementGrade::Good);
        synced.judgement = sync.Evaluate({}, RhythmTime{60'000});
        view.Present(synced);
        CheckOverlay(root, "GOOD");
        Check(Near(bad.NodeSize().width, 378.0F), "Syncopation must not resize the base guide.");
        view.Reset();
        view.Present(Event(NoteEventType::InputRejected, JudgementGrade::Bad, RhythmDuration{500'000}));
        Check(Near(marker.Bounds().x, margin.NodeSize().width * 0.5F), "Hit lines are clamped to the visible guide.");
        view.OnResize(400.0F);
        Check(Near(margin.NodeSize().width, 256.0F), "The panel around a wide range must fit a narrow viewport.");
        Check(Near(marker.Bounds().x, 128.0F), "Resize must preserve the timing position.");
        view.OnResize(1280.0F);
        Check(Near(bad.NodeSize().width, 378.0F), "Resize restores the fixed time scale.");
        Check(NodeCount(root) == count && renderer.loads == loads, "Repeated hits/resize must reuse nodes and images.");
        view.Reset();
        for (int i = 0; i < 50; ++i)
            view.Present(Event(NoteEventType::HitAccepted, JudgementGrade::Perfect, RhythmDuration{i * 1000}));
        view.Update(1);
        Check(VisibleHitLines(root) == 50 && Near(Tint(marker).alpha, 0.6F * (1.0F - 0.9F / 5.0F)),
              "Up to 50 hit lines stay live together.");
        view.Present(Event(NoteEventType::HitAccepted, JudgementGrade::Great, RhythmDuration{50'000}));
        Check(VisibleHitLines(root) == 51, "The oldest line fades out instead of vanishing at once.");
        view.Update(.05);
        Check(marker.IsVisible() && Tint(marker).alpha < 0.3F, "The displaced oldest line fades out quickly.");
        view.Update(.05);
        Check(!marker.IsVisible() && VisibleHitLines(root) == 50, "The displaced line expires after 100ms.");
        for (int i = 0; i < 100; ++i)
            view.Present(Event(NoteEventType::HitAccepted, JudgementGrade::Good, RhythmDuration{-i * 100}));
        Check(VisibleHitLines(root) <= 64, "A burst of hits reuses the fixed line pool.");
        view.Update(.1);
        Check(VisibleHitLines(root) == 50, "At most 50 lines remain once displaced lines have faded.");
        Check(NodeCount(root) == count && renderer.loads == loads, "Hit lines allocate no per-hit nodes/images.");
        view.Shutdown();
        view.Update(1.0);
        view.OnResize(100.0F);
        view.Present(synced);
        CheckOverlay(root, "");

        Visual2DCanvas strictCanvas;
        auto &strictCircle = CreateSprite(strictCanvas.Root(), {0.0F, 0.0F, 96.0F, 96.0F}, {}, "Circle");
        GameplayJudgementView strictView(skin, fonts);
        strictView.Initialize(visuals, strictCanvas, strictCircle, AccuracyRange{"strict", 100}, texts);
        Check(Near(Node(strictCanvas.Root(), "Judgement.Band.4").NodeSize().width, 189.0F),
              "JudgeLevel 100 must halve the base BAD band length.");
        CheckTimingPanel(strictCanvas.Root(), 202.0F);
        strictView.Shutdown();
    }
    void CheckGearTransform(Visual2DNode &root)
    {
        auto &gear = Node(root, "ScrollGear");
        Check(Near(Node(root, "ScrollGear.Border").BoundsInCanvas().y, 0),
              "The outer gear bottom must touch the screen's horizontal centre.");
        std::vector<std::pair<Visual2DNode *, Rect>> descendants;
        const auto collect = [&](const auto &self, Visual2DNode &parent) -> void
        {
            for (const auto &child : parent.Children())
            {
                descendants.emplace_back(child.get(), child->BoundsInCanvas());
                self(self, *child);
            }
        };
        collect(collect, gear);
        for (const auto name : {"ScrollGear.Border", "ScrollGear.Lane", "InputPresentation"})
            Check(Node(root, name).Parent() == &gear, "Every gear branch must share the same transform parent.");
        const auto hud = Node(root, "Hud.GameProgress").BoundsInCanvas();
        const auto position = gear.Position();
        gear.SetPosition({position.x + 37, position.y + 29});
        for (const auto &[node, before] : descendants)
        {
            const auto after = node->BoundsInCanvas();
            Check(Near(after.x - before.x, 37) && Near(after.y - before.y, 29) && Near(after.width, before.width),
                  "One gear transform must move all nested keys, lane parts, notes and judgements together.");
            Check(Near(after.height, before.height),
                  "One gear transform must move all nested keys, lane parts, notes and judgements together.");
        }
        const auto unchangedHud = Node(root, "Hud.GameProgress").BoundsInCanvas();
        Check(Near(hud.x, unchangedHud.x) && Near(hud.y, unchangedHud.y),
              "Screen HUD must stay independent of the gear transform.");
        gear.SetPosition(position);
    }
    std::size_t VisibleChildren(const Visual2DNode &panel, const std::string_view name)
    {
        std::size_t count = 0;
        for (const auto &child : panel.Children())
            if (child->Name() == name)
                count += child->IsVisible() ? 1 : 0;
        return count;
    }
    // The lights a press adds on a key: the primary key's cross (Input.Key.PressFlash) and the auxiliary keys' smaller
    // light under it (Input.Key.SubPressFlash). The nodes looked at are Left Kat's, the first of each name.
    void TestKeyPressFlashes()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const auto canvasOwner = std::make_unique<Visual2DCanvas>();
        auto &panel = CreateSprite(canvasOwner->Root(), {0.0F, 0.0F, 152.0F, 152.0F}, {}, "Input.Panel");
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        GameplayInputView view;
        view.Initialize(visuals, skin, panel);
        ModeInputLayout layout = TaikoMode{}.InputLayout();
        layout.bindings[0].keys = {'D', 'F', 'G', 0};
        auto &cross = Node(panel, "Input.Key.PressFlash");
        auto &light = Node(panel, "Input.Key.SubPressFlash");
        auto &glow = Node(panel, "Input.Key.Glow");
        const auto update = [&](const std::initializer_list<std::uint16_t> held,
                                const std::initializer_list<std::uint16_t> pressed, const double seconds) {
            PlayKeyState state;
            for (const auto key : held)
                state.held.Insert(key);
            for (const auto key : pressed)
                state.pressed.Insert(key);
            view.Update(layout, state, seconds);
        };
        const auto shows = [](Visual2DNode &node, const float alpha) {
            return node.IsVisible() && Near(Tint(node).alpha, alpha);
        };
        Check(!cross.IsVisible() && !light.IsVisible(), "No flash shows before a press.");
        const auto lightBounds = light.Bounds();
        const auto crossBounds = cross.Bounds();
        Check(Near(lightBounds.x + lightBounds.width * 0.5F, crossBounds.x + crossBounds.width * 0.5F) &&
                  Near(lightBounds.y + lightBounds.height * 0.5F, crossBounds.y + crossBounds.height * 0.5F),
              "Both flashes are centred on the key.");

        update({'D'}, {'D'}, 0.0);
        Check(shows(cross, 1.0F) && !light.IsVisible(), "The primary key alone shows only the cross.");
        update({}, {}, 1.0);
        Check(!cross.IsVisible() && !glow.IsVisible(), "A released key keeps no light once its flash has faded.");

        update({'F'}, {'F'}, 0.0);
        Check(shows(light, 1.0F) && !cross.IsVisible() && glow.IsVisible(),
              "An auxiliary key alone shows only the smaller light over the lit key.");
        update({'F'}, {}, 0.05);
        Check(shows(light, 0.5F), "The smaller light fades linearly over the cross's duration.");
        update({'F', 'G'}, {'G'}, 0.0);
        Check(shows(light, 1.0F), "Another auxiliary key pressed while one is held turns the light on again.");
        update({'F', 'G'}, {}, 0.2);
        Check(!light.IsVisible() && glow.IsVisible(), "A held key stays lit after the flash has faded.");

        update({'D', 'F'}, {'D', 'F'}, 0.0);
        Check(shows(cross, 1.0F) && shows(light, 1.0F), "Presses of one frame show both flashes.");
        Check(cross.ZIndex() > light.ZIndex(), "The cross lies over the smaller light.");
        Check(VisibleChildren(panel, "Input.Key.PressFlash") == 1 &&
                  VisibleChildren(panel, "Input.Key.SubPressFlash") == 1,
              "A press flashes only its own key.");
        update({}, {}, 1.0);

        const auto nodes = NodeCount(panel);
        for (int press = 0; press < 10'000; ++press)
        {
            const std::uint16_t key = press % 2 == 0 ? 'F' : 'G';
            update({key}, {key}, 0.008);
            Check(shows(light, 1.0F), "Each of quickly repeated presses turns the light on fully.");
            update({}, {}, 0.008);
            Check(shows(light, 0.92F), "The light keeps fading after the release.");
        }
        Check(NodeCount(panel) == nodes, "Repeated presses make no node.");

        update({}, {}, 1.0);
        layout.bindings[0].keys = {0, 'F', 0, 0};
        update({'F'}, {'F'}, 0.0);
        Check(shows(light, 1.0F) && !cross.IsVisible(),
              "With no primary key an auxiliary key still shows the smaller light.");
        view.Shutdown();
        update({'F'}, {'F'}, 0.0);
    }
    void TestGameplayProgress()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        // A late normal head must not hide an earlier long note's later tail.
        pattern.notes = {{{1, {1, 4}}, 1}, {{0, {}}, 11, 1}, {{2, {}}, 11, 2}};
        auto loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "Progress fixture must load.");
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        // On the heap: the test's stack is near its limit (Debug borrow checks make the presenter and view larger).
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
        // Any built-in picture serves as the chart background here.
        const auto chartBackground = Result(skin, L"Background.Sky");
        presenter.ConfigureBackground(70, -25);
        // The Scene's PlayBackground leases the BG and hands it over before the play screen exists.
        const ImageLease backgroundLease = RequireImageLease(visuals, chartBackground);
        const ImageHandle expectedBackground = backgroundLease.Get();
        presenter.SetBackgroundImage(expectedBackground, visuals.GetImageSize(expectedBackground));
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        AutomationPlayback automation(*loaded.session);
        auto &root = visuals.FindCanvas(1)->Root();
        const auto *backgroundSprite = Node(root, "Background").GetComponent<SpriteVisualComponent>();
        Check(backgroundSprite && backgroundSprite->Style().normalImage.value == expectedBackground.value,
              "Applying the background colour must preserve the chart image handle.");
        visuals.Update(0);
        const auto backgroundPackets = visuals.FindCanvas(1)->BuildDrawList();
        Check(std::ranges::any_of(backgroundPackets, [&](const auto &packet) {
                  return PacketImage(packet).value == expectedBackground.value;
              }), "The chart background must reach the draw list after a visual update.");
        auto &inputPanel = Node(root, "Input.Panel");
        std::size_t keyIndex = 0;
        for (const auto &child : inputPanel.Children())
        {
            if (child->Name() != "Input.Key.PressFlash")
                continue;
            const auto color = child->GetComponent<SpriteVisualComponent>()->Style().normal;
            const bool whiteRedGreen = color.red == 1.0F && color.green == 1.0F;
            Check(whiteRedGreen && color.blue == 1.0F,
                  "Key flashes must be white light without the Don/Kat ambient color.");
            ++keyIndex;
        }
        Check(keyIndex == 4, "All four key flashes must exist.");
        // Left Kat: the first assigned key (D) shows KeyLight and the cross; another assigned key (F) KeyLight without
        // the cross (TestKeyPressFlashes has its smaller light).
        const auto firstChild = [&](const std::string_view name) -> Visual2DNode & {
            for (const auto &child : inputPanel.Children())
                if (child->Name() == name)
                    return *child;
            throw std::runtime_error("Missing input panel node.");
        };
        auto &leftKatGlow = firstChild("Input.Key.Glow");
        auto &leftKatFlash = firstChild("Input.Key.PressFlash");
        const auto pressOnly = [&](const std::uint16_t key) {
            PlayKeyState state;
            state.held.Insert(key);
            state.pressed.Insert(key);
            presenter.UpdateInputPresentation(state, 0.0);
        };
        auto &leftKatFace = firstChild("Input.Key.Face");
        pressOnly('F');
        Check(leftKatGlow.IsVisible(), "Another assigned key must show KeyLight.");
        Check(!leftKatFlash.IsVisible(), "Another assigned key must not show the primary key's cross.");
        const auto auxiliaryGlow = Tint(leftKatGlow);
        const auto auxiliaryFace = Tint(leftKatFace);
        pressOnly('D');
        Check(leftKatGlow.IsVisible(), "The first assigned key must show KeyLight.");
        Check(leftKatFlash.IsVisible(), "The first assigned key must show the key press flash with KeyLight.");
        const auto primaryGlow = Tint(leftKatGlow);
        const auto primaryFace = Tint(leftKatFace);
        Check(SameRgb(auxiliaryGlow, primaryGlow) && auxiliaryGlow.alpha == 1.0F && primaryGlow.alpha == 1.0F,
              "Primary and auxiliary keys must light the key with the same KeyLight colour and opacity.");
        Check(SameRgb(auxiliaryFace, primaryFace), "Primary and auxiliary keys must tint the key face the same way.");
        auto &progress = Node(root, "Hud.GameProgress");
        auto &track = Node(root, "Progress.Track");
        auto &fill = Node(root, "Progress.Fill");
        auto &marker = Node(root, "Progress.Marker");
        auto &currentText = *Node(root, "Progress.CurrentTime").GetComponent<TextVisualComponent>();
        const auto &totalText = *Node(root, "Progress.TotalTime").GetComponent<TextVisualComponent>();
        Check(totalText.Text() == L"0:04", "Total time includes the last long tail, without judgement grace.");
        const auto checkFraction = [&](const float expected)
        {
            Check(Near(fill.Bounds().width, track.Bounds().width * expected), "Progress fill must follow play time.");
            Check(Near(marker.Bounds().x + marker.Bounds().width * 0.5F,
                       track.Bounds().x + track.Bounds().width * expected),
                  "Marker must follow the fill endpoint.");
            Check(Near(fill.GetComponent<SpriteVisualComponent>()->UvScale().x, expected),
                  "Fill texture must be cropped with progress.");
        };
        presenter.UpdatePresentation(RhythmTime{-2'000'000}, automation);
#if defined(_DEBUG)
        const auto &timerDebug = *Node(root, "Debug.NoteState").GetComponent<TextVisualComponent>();
        Check(timerDebug.Text().find(L"DEBUG Timer: -2000000 us (-2000.000 ms)") == 0,
              "Debug must display the signed chart timer including negative pre-roll.");
#else
        Check(Find(root, "Debug.NoteState") == nullptr, "Release must not create a debug timer label.");
#endif
        checkFraction(0);
        Check(!fill.IsVisible() && currentText.Text() == L"0:00", "Pre-roll must not show negative elapsed time.");
        presenter.UpdatePresentation(RhythmTime{2'000'000}, automation);
        checkFraction(.5F);
        CheckGearTransform(root);
        Check(fill.IsVisible() && currentText.Text() == L"0:02", "The current time label must be dynamic.");

        RhythmTimer timer;
        timer.Start(0, 1'000'000);
        timer.Pause(1'000'000);
        presenter.UpdatePresentation(timer.Now(3'000'000), automation);
#if defined(_DEBUG)
        Check(timerDebug.Text().find(L"DEBUG Timer: 1000000 us (1000.000 ms)") == 0,
              "Debug must display the frozen timer rather than render elapsed time.");
        presenter.UpdatePresentation(RhythmTime{999'000}, automation);
        Check(timerDebug.Text().find(L"DEBUG Timer: 999000 us (999.000 ms)") == 0,
              "A 1ms seek must immediately update the displayed debug time.");
        presenter.UpdatePresentation(timer.Now(3'000'000), automation);
#endif
        checkFraction(.25F);
        timer.Resume(3'000'000);
        presenter.UpdatePresentation(timer.Now(4'000'000), automation);
        checkFraction(.5F);
        for (const auto viewport : std::array<Size, 4>{{{1920, 1080}, {2560, 1080}, {800, 900}, {100, 720}}})
        {
            const auto width = static_cast<std::uint32_t>(viewport.width);
            const auto height = static_cast<std::uint32_t>(viewport.height);
            visuals.OnResize(width, height);
            presenter.OnResize();
            const auto bg = Node(root, "Background").Bounds();
            const auto logicalWidth = viewport.width / viewport.height * 720;
            // The 16:9 sky covers the viewport at its own size whatever the offset; the offset then moves it.
            const float cover = std::max(logicalWidth / 1920, 720.0F / 1080);
            Check(Near(bg.width, 1920 * cover) && Near(bg.height, 1080 * cover),
                  "Chart backgrounds cover the viewport at their own size, as osu! places them.");
            const auto &backdrop = Node(root, "Backdrop");
            const auto edge = backdrop.Bounds();
            Check(Near(edge.x, -logicalWidth / 2) && Near(edge.width, logicalWidth) && Near(edge.y, -360),
                  "The black backdrop fills every viewport behind the moved chart background.");
            Check(Near(edge.height, 720) && DrawsBelow(backdrop, Node(root, "Background")),
                  "The black backdrop fills every viewport behind the moved chart background.");
            Check(Near(bg.x + bg.width / 2, 70) && Near(bg.y + bg.height / 2, -25),
                  "Background offsets must follow the engine's +Y-up coordinate system.");
            checkFraction(.5F);
            CheckGearTransform(root);
            Check(Near(progress.Bounds().width, viewport.width / viewport.height * 720) && Near(progress.Bounds().y, -360),
                  "The progress strip spans the bottom edge at the actual logical viewport width.");
            Check(marker.Bounds().x >= 0 && marker.Bounds().x + marker.Bounds().width <= progress.NodeSize().width,
                  "Marker must remain inside the bar after resize.");
        }
        {
            // A BG that could not be read (no image) on the last, 100-wide viewport: the plain sky panel fills the
            // screen and the authored (70, -25) offset does not apply.
            presenter.SetBackgroundImage({}, {});
            const auto bg = Node(root, "Background").Bounds();
            Check(Near(bg.x, -50) && Near(bg.width, 100), "Without a BG image the offset does not move the plain panel.");
            Check(Near(bg.y, -360) && Near(bg.height, 720), "Without a BG image the offset does not move the plain panel.");
        }
        presenter.UpdatePresentation(RhythmTime{4'000'000}, automation);
        checkFraction(1);
        presenter.UpdatePresentation(RhythmTime{9'000'000}, automation);
        checkFraction(1);
        Check(currentText.Text() == totalText.Text(), "Post-roll must keep the completed time and progress.");
        loaded.session->Reset();
        presenter.ApplyFeedback(GameplayVisualReset{});
        presenter.UpdatePresentation(RhythmTime{-1}, automation);
        checkFraction(0);
        presenter.Shutdown();
        Check(visuals.FindCanvas(1) == nullptr, "Shutdown must destroy the progress Canvas.");

        // Test the view's constant allocation/resource boundary independently
        // of note/measure visual pools that legitimately change during play.
        Visual2DCanvas canvas;
        const auto viewOwner = std::make_unique<GameplayProgressView>();
        GameplayProgressView &view = *viewOwner;
        pattern.timing = {{{1, {}}, TimingDirectiveType::Bpm, 240},
                          {{1, {}}, TimingDirectiveType::DelayMilliseconds, 500}};
        loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "Compiled BPM/delay progress fixture must load.");
        view.Initialize(visuals, skin, fonts, canvas.Root(), *loaded.session);
        view.SetLayout({0, 0, 1200, view.Height()});
        const auto nodes = NodeCount(canvas.Root());
        const auto loads = renderer.loads;
        const auto end = MakeTimeline(pattern).Compile({2, {}});
        view.Update(end / 2);
        Check(Near(Node(canvas.Root(), "Progress.Fill").GetComponent<SpriteVisualComponent>()->UvScale().x, .5F),
              "Progress must use compiled BPM/delay timing rather than authored beat count.");
        for (int index = 0; index < 1000; ++index)
            view.Update(RhythmTime{index * 5000});
        Check(nodes == NodeCount(canvas.Root()) && loads == renderer.loads,
              "Progress updates must not create nodes or reload images.");
        view.Shutdown();
        view.Update(RhythmTime{1});
        view.SetLayout({0, 0, 1, 1});

        const auto checkZeroDuration = [&](const bool empty, const double offset)
        {
            Visual2DCanvas edgeCanvas;
            PlaySession emptySession;
            pattern.notes = {{{0, {}}, 1}};
            pattern.timing.clear();
            pattern.patternOffsetMilliseconds = offset;
            loaded = TaikoMode{}.CreateSession(pattern);
            Check(loaded.Succeeded(), "Zero/negative note fixture must load.");
            view.Initialize(visuals, skin, fonts, edgeCanvas.Root(), empty ? emptySession : *loaded.session);
            view.SetLayout({0, 0, 1200, view.Height()});
            const auto noteTime = loaded.session->Gear().Lanes().front().Notes().front().Timing();
            view.Update(noteTime - RhythmDuration{1});
            Check(!Node(edgeCanvas.Root(), "Progress.Fill").IsVisible(), "Zero-duration progress starts empty.");
            view.Update(noteTime);
            const auto fraction =
                Node(edgeCanvas.Root(), "Progress.Fill").GetComponent<SpriteVisualComponent>()->UvScale().x;
            Check(std::isfinite(fraction) && Near(fraction, empty ? 0.0F : 1.0F),
                  "Empty charts stay empty; nonpositive endpoints finish at the note time without division by zero.");
            view.Shutdown();
        };
        checkZeroDuration(true, 0);
        checkZeroDuration(false, 0);
        checkZeroDuration(false, -200);
    }
    void TestSlowNotesDoNotExpandAllVisuals()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 180;
        constexpr int don = 1, kinds = 2; // Dons and kats by turns.
        for (std::int64_t i = 0; i < 5000; ++i)
            pattern.notes.push_back({{i / 16, {i % 16, 16}}, don + static_cast<int>(i % kinds)});
        auto loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "Large visibility fixture must compile.");
        loaded.session->SetNoteScrollMultiplier(5000, .001);
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        // On the heap: tests keep their stack small (Debug borrow checks make the presenter larger).
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        AutomationPlayback automation(*loaded.session);
        auto &root = visuals.FindCanvas(1)->Root();
        presenter.UpdatePresentation({}, automation);
        Check(Node(root, "Hud.Accuracy").GetComponent<TextVisualComponent>()->Text() == L"--.--%",
              "Before the first finalized note the accuracy HUD shows the two-decimal placeholder.");
        // Bound lane visibility independently of the fixed, reusable HUD pool.
        Check(NodeCount(Node(root, "ScrollGear.Lane")) < 400 && Find(root, "Lane.Note.5000"),
              "One slow future note must remain visible without creating thousands of ordinary offscreen notes.");
        const auto checkOrder = [&]
        {
            auto &first = Node(root, "Lane.Note.1");
            auto &second = Node(root, "Lane.Note.2");
            auto &notes = Node(root, "Lane.Notes");
            Check(first.Parent() == &notes && second.Parent() == &notes && first.ZIndex() > second.ZIndex(),
                  "Earlier notes and their entire long-note subtrees must render in front of later notes.");
            Check(notes.ZIndex() > Node(root, "Lane.KeyBeam").ZIndex() &&
                      notes.ZIndex() > Node(root, "Lane.JudgementCircle").ZIndex() &&
                      Node(root, "Lane.JudgementCircle").ZIndex() > Node(root, "Lane.KeyBeam").ZIndex(),
                  "Notes must render above the judgement circle, which remains above the key beam.");
        };
        checkOrder();
        for (const auto &note : loaded.session->Gear().Lanes().front().Notes())
        {
            auto *const shown = Find(root, std::format("Lane.Note.{}", note.Id()));
            const NotePresentationInfo *const info = loaded.session->FindNotePresentation(note.Id());
            if (shown != nullptr && info != nullptr)
                Check(SameRgb(Tint(Node(*shown, "AmbientHead")), NoteColor("Taiko", info->visualKind)),
                      "A note's head is tinted with its mode's colour.");
        }
        Check(Node(root, "Lane.Note.1").ZIndex() > Node(root, "Lane.Note.5000").ZIndex(),
              "A very slow future note must remain behind earlier notes despite its unusual visibility.");
        loaded.session->SetNoteScrollMultiplier(5000, 1);
        presenter.UpdatePresentation({}, automation);
        Check(!Find(root, "Lane.Note.5000"), "Changing a note speed must refresh the visibility projection.");
        presenter.UpdatePresentation(loaded.session->Gear().Lanes().front().Notes().back().Timing(), automation);
        Check(NodeCount(Node(root, "ScrollGear.Lane")) < 400 && Find(root, "Lane.Note.5000"), "Forward seek must query the end of the score.");
        presenter.UpdatePresentation({}, automation);
        Check(Find(root, "Lane.Note.1") && !Find(root, "Lane.Note.5000"),
              "Backward seek must restore only visible notes.");
        checkOrder();
        visuals.OnResize(2560, 1080);
        presenter.OnResize();
        presenter.UpdatePresentation({}, automation);
        Check(NodeCount(Node(root, "ScrollGear.Lane")) < 400, "A wide viewport must retain bounded visibility work.");
        presenter.Shutdown();
    }

    void TestMeasureLinesShareNoteMotion()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.notes = {{{1, {}}, 1}};
        const auto effects = ChartParser{}.ParseEffect(
            "[Speed]\n1,0/1,#NoteSpeed,Value=0.25\n"
            "1,0/1,Area,3,0/1,#ScrollSpeed,From=1,To=2,Curve=Linear\n",
            "bar-motion.yme");
        Check(effects.Succeeded(), "Bar motion effects must parse.");
        auto loaded = TaikoMode{}.CreateSession(pattern, effects.document);
        Check(loaded.Succeeded(), "Bar motion session must load.");
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        // On the heap: tests keep their stack small (Debug borrow checks make the presenter larger).
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        AutomationPlayback automation(*loaded.session);
        auto &root = visuals.FindCanvas(1)->Root();
        for (const auto viewport : {Size{1280, 720}, Size{1920, 1080}, Size{2560, 1080}})
        {
            visuals.OnResize(static_cast<std::uint32_t>(viewport.width), static_cast<std::uint32_t>(viewport.height));
            presenter.OnResize();
            for (const auto us : {0, 500'000, 1'500'000, 2'000'000})
            {
                presenter.UpdatePresentation(RhythmTime{us}, automation);
                const auto &note = Node(root, "Lane.Note.1");
                const auto centre = note.Position();
                const auto &lane = Node(root, "ScrollGear.Lane");
                const auto aligned =
                    std::ranges::count_if(lane.Children(),
                                          [&](const auto &child)
                                          {
                                              const auto position = child->Position();
                                              const bool visibleMeasureLine =
                                                  child->Name() == "Lane.MeasureLine" && child->IsVisible();
                                              return visibleMeasureLine && Near(position.x, centre.x) &&
                                                     Near(position.y, centre.y);
                                          });
                Check(aligned == 1,
                      "Coincident note and bar must stay centred together under Scroll/Note speeds and resize.");
                for (const auto &child : lane.Children())
                {
                    if (child->Name() != "Lane.MeasureLine" || !child->IsVisible())
                        continue;
                    const auto &style = child->GetComponent<SpriteVisualComponent>()->Style();
                    Check(renderer.paths.at(style.normalImage.value).filename() == L"MeasureLine.png" &&
                              Near(style.normal.red, 1) && Near(style.normal.alpha, 1),
                          "A measure line is the skin's picture in its own colours.");
                    Check(Near(child->NodeSize().height, 2) && Near(child->NodeSize().width, lane.NodeSize().width),
                          "The Default Skin's line is 2 px thick across the whole lane.");
                }
            }
        }
        presenter.Shutdown();
    }

    // Measures of a sixty-fourth: hundreds of lines on the lane, in a picture of another size than the default one.
    void TestManyMeasureLines()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 180;
        constexpr std::int64_t measures = 4000;
        pattern.timing.push_back({.position = {0, {}}, .type = TimingDirectiveType::MeasureLength, .ratio = {1, 64}});
        pattern.notes = {{{measures, {}}, 1}};
        const auto effects = ChartParser{}.ParseEffect("[Speed]\n1,0/1,#OverallSpeed,Value=0.1\n", "lines.yme");
        Check(effects.Succeeded(), "The many-lines effects parse.");
        auto loaded = TaikoMode{}.CreateSession(pattern, effects.document);
        Check(loaded.Succeeded(), "The many-lines session loads.");
        AssetRenderer renderer;
        renderer.skinSizes[L"MeasureLine.png"] = {40, 12}; // Narrower than the lane and 8 px thick on it.
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        AutomationPlayback automation(*loaded.session);
        const auto &lane = Node(visuals.FindCanvas(1)->Root(), "ScrollGear.Lane");
        const auto loads = renderer.loads;
        std::size_t most = 0, nodes = 0;
        constexpr int frames = 1000;
        const auto start = std::chrono::steady_clock::now();
        for (int frame = 0; frame < frames; ++frame)
        {
            presenter.UpdatePresentation(RhythmTime{frame * 10'000LL}, automation);
            std::size_t shown = 0, made = 0;
            for (const auto &child : lane.Children())
            {
                if (child->Name() != "Lane.MeasureLine")
                    continue;
                ++made;
                if (!child->IsVisible())
                    continue;
                ++shown;
                Check(Near(child->NodeSize().height, 8) && Near(child->NodeSize().width, lane.NodeSize().width),
                      "The picture's height is the thickness; the length stays the lane's width.");
            }
            most = std::max(most, shown);
            nodes = std::max(nodes, made);
        }
        const auto milliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        Check(most > 100 && nodes == most, "Lines are reused: there are as many as were ever shown at once.");
        Check(renderer.loads == loads, "Drawing lines reads no picture again.");
        std::cout << std::format("Many measure lines: {} frames in {:.0f} ms, at most {} lines.", frames, milliseconds, most)
                  << std::endl;
        presenter.Shutdown();
    }

    // #OverallSpeed (FMT-01.20, FMT-01.22): the value now scales every gap on the lane at once. It multiplies the play
    // option and the note speed; an instant change moves every gap in one frame, an Area moves them by its curve.
    void TestOverallSpeedSpacing()
    {
        // The gap between two notes a sixteenth apart at 120 BPM (3.5 s and 3.75 s), at each time.
        const auto gaps = [](const std::string &yme, const double option, const std::vector<RhythmTime> &times) {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            pattern.notes = {{{1, {3, 4}}, 1}, {{1, {7, 8}}, 2}};
            const auto effects = ChartParser{}.ParseEffect(yme, "overall.yme");
            Check(effects.Succeeded(), "The Overall speed fixture parses.");
            PlaySessionOptions options;
            options.play.scrollSpeed = option;
            auto loaded = TaikoMode(options).CreateSession(pattern, effects.document);
            Check(loaded.Succeeded(), "The Overall speed session loads.");
            AssetRenderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280, 720});
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1280, 720}};
            const BuiltInAssets assets = InstallTestAssets();
            TextCatalog texts{assets};
            SkinSetSelection skin{assets};
            const UiFonts fonts{assets};
            const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
            GameplayPresenter &presenter = *presenterOwner;
            presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
            AutomationPlayback automation(*loaded.session);
            auto &root = visuals.FindCanvas(1)->Root();
            std::vector<float> found;
            for (const auto time : times)
            {
                presenter.UpdatePresentation(time, automation);
                found.push_back(Node(root, "Lane.Note.2").Position().y - Node(root, "Lane.Note.1").Position().y);
            }
            presenter.Shutdown();
            return found;
        };
        const RhythmTime before{2'999'000}, change{3'000'000}, areaMiddle{2'500'000}, after{3'250'000};
        const float plain = gaps("", 1, {before}).front();
        Check(plain > 0, "Two notes have a gap.");
        const auto close = [plain](const float gap, const double ratio) { return std::abs(gap - plain * ratio) < .05F; };
        Check(close(gaps("[Speed]\n1,0/1,#OverallSpeed,Value=2\n", 1, {before}).front(), 2),
              "Overall 2 doubles every gap.");
        Check(close(gaps("[Speed]\n1,0/1,#OverallSpeed,Value=2\n1,0/1,#NoteSpeed,Value=0.5\n", 1.5, {before}).front(),
                    1.5),
              "Overall speed multiplies the play option and the note speed (1.5 x 2 x 0.5).");
        const auto instant = gaps("[Speed]\n2,1/2,#OverallSpeed,Value=2\n", 1, {before, change});
        Check(close(instant[0], 1) && close(instant[1], 2), "An instant change moves every gap in one frame.");
        const auto area = gaps("[Speed]\n2,0/1,Area,2,1/2,#OverallSpeed,From=1,To=2,Curve=Linear\n", 1,
                               {areaMiddle, after});
        Check(close(area[0], 1.5) && close(area[1], 2), "An Area moves the gaps by its curve and keeps To.");
        std::cout << "Overall speed: instant, Area, option and note speed products passed." << std::endl;
    }

    // Short stress: the slowest Overall speed widens the view twenty times and a change every sixteenth flips the
    // gaps; the lane keeps a bounded node count and the frames stay cheap.
    void TestOverallSpeedStress()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 180;
        constexpr int notes = 5000;
        for (std::int64_t i = 0; i < notes; ++i)
            pattern.notes.push_back({{i / 16, {i % 16, 16}}, 1 + static_cast<int>(i % 2)});
        std::string yme = "[Speed]\n1,0/1,#OverallSpeed,Value=0.05\n";
        for (int i = 16; i < 2000; ++i)
            yme += std::format("{},{}/16,#OverallSpeed,Value={}\n", i / 16 + 1, i % 16, i % 2 == 0 ? 2 : .5);
        const auto effects = ChartParser{}.ParseEffect(yme, "overall-stress.yme");
        Check(effects.Succeeded(), "The Overall stress fixture parses.");
        auto loaded = TaikoMode{}.CreateSession(pattern, effects.document);
        Check(loaded.Succeeded() && loaded.session->MinimumOverallSpeed() == .05,
              "The slowest Overall speed bounds the view.");
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        AutomationPlayback automation(*loaded.session);
        auto &root = visuals.FindCanvas(1)->Root();
        const auto &lane = Node(root, "ScrollGear.Lane");
        std::size_t largest = 0;
        const auto start = std::chrono::steady_clock::now();
        constexpr int frames = 1500;
        for (int frame = 0; frame < frames; ++frame)
        {
            presenter.UpdatePresentation(RhythmTime{frame * 10'000LL}, automation);
            largest = std::max(largest, NodeCount(lane));
        }
        const auto milliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        Check(largest < 6000, "The slowest Overall speed keeps the lane's node count bounded.");
        std::cout << std::format("Overall speed stress: {} frames in {:.0f} ms, at most {} lane nodes.", frames,
                                 milliseconds, largest)
                  << std::endl;
        presenter.Shutdown();
    }

#ifdef _DEBUG
    // Allocations this thread makes while the hook is set (Debug CRT); other threads' do not count.
    // style-allow(global-mutable): the CRT hook is a plain function, so its count lives here.
    thread_local long threadAllocations = 0;
    int CountAllocation(const int type, void *, std::size_t, int, long, const unsigned char *, int)
    {
        if (type == _HOOK_ALLOC)
            ++threadAllocations;
        return TRUE;
    }
    [[nodiscard]] long AllocationsOf(const auto &action)
    {
        threadAllocations = 0;
        const _CRT_ALLOC_HOOK previous = _CrtSetAllocHook(CountAllocation);
        action();
        _CrtSetAllocHook(previous);
        return threadAllocations;
    }
#endif

    // The play screen of one session with a renderer that only reads image sizes.
    class NoteScreen final
    {
      public:
        explicit NoteScreen(PlaySession &session) : session_(session), automation_(session)
        {
            visuals_.Initialize(renderer_, {1280, 720});
            presenter_->Initialize({meshes_, textRendering_, renderer_, audio_, windowSize_}, session);
        }
        ~NoteScreen() { presenter_->Shutdown(); }
        NoteScreen(const NoteScreen &) = delete;
        NoteScreen &operator=(const NoteScreen &) = delete;

        void Show(const RhythmTime time) { presenter_->UpdatePresentation(time, automation_); }
        void Press(const char key, const RhythmTime at)
        {
            presenter_->ApplyFeedback({.keyPressed = true, .result = session_.ProcessInput(key, InputEdge::Pressed, at)});
            static_cast<void>(session_.ProcessInput(key, InputEdge::Released, at));
        }
        void Advance(const RhythmTime to) { presenter_->ApplyFeedback({.result = session_.Update(to)}); }
        void Retry()
        {
            session_.Reset();
            presenter_->ApplyFeedback(GameplayVisualReset{});
        }
        [[nodiscard]] Visual2DNode &Root() { return visuals_.FindCanvas(1)->Root(); }
        [[nodiscard]] std::size_t Loads() const noexcept { return renderer_.loads; }
        [[nodiscard]] std::wstring File(Visual2DNode &node) const
        {
            return renderer_.paths.at(node.GetComponent<SpriteVisualComponent>()->Style().normalImage.value).filename();
        }
        [[nodiscard]] Size ImageSize(Visual2DNode &node) const
        {
            return *renderer_.GetImageSize(node.GetComponent<SpriteVisualComponent>()->Style().normalImage);
        }

      private:
        PlaySession &session_;
        AssetRenderer renderer_;
        ScreenVisual2DManager visuals_;
        MeshRenderSystem meshes_;
        TextRenderSystem textRendering_;
        AudioSystem audio_;
        FixedWindowSize windowSize_{{1280, 720}};
        BuiltInAssets assets_ = InstallTestAssets();
        TextCatalog texts_{assets_};
        SkinSetSelection skin_{assets_};
        UiFonts fonts_{assets_};
        // On the heap: tests keep their stack small (Debug borrow checks make the presenter larger).
        std::unique_ptr<GameplayPresenter> presenter_ =
            std::make_unique<GameplayPresenter>(visuals_, texts_, skin_, fonts_);
        AutomationPlayback automation_;
    };

    // What the head of a note shows, and where.
    struct ShownHead
    {
        std::wstring head, overlay;
        Color tint;
        Rect bounds, overlayBounds;
        bool operator==(const ShownHead &other) const
        {
            const auto same = [](const Rect left, const Rect right) {
                const bool place = Near(left.x, right.x) && Near(left.y, right.y);
                return place && Near(left.width, right.width) && Near(left.height, right.height);
            };
            const bool art = head == other.head && overlay == other.overlay;
            const bool places = same(bounds, other.bounds) && same(overlayBounds, other.overlayBounds);
            return art && places && SameRgb(tint, other.tint);
        }
    };
    ShownHead HeadOf(NoteScreen &screen, const std::string_view name)
    {
        auto &note = Node(screen.Root(), name);
        auto &head = Node(note, "AmbientHead");
        auto &overlay = Node(note, "UntintedOverlay");
        return {screen.File(head), screen.File(overlay), Tint(head), head.BoundsInCanvas(), overlay.BoundsInCanvas()};
    }
    Point CentreOf(const Rect bounds)
    {
        return {bounds.x + bounds.width * 0.5F, bounds.y + bounds.height * 0.5F};
    }

    // A big or purple note with one hit left is drawn as the small note of that hit, in the nodes it already has.
    void TestLastHitHeads()
    {
        constexpr RhythmTime target{1'000'000}, between{1'020'000};
        struct Case
        {
            int type;
            char first, last, wrong;
            NoteVisualKind whole, half;
        };
        for (const Case &note : {Case{3, 'C', 'M', 'D', NoteVisualKind::BigDon, NoteVisualKind::Don},
                                 Case{4, 'D', 'K', 'C', NoteVisualKind::BigKat, NoteVisualKind::Kat},
                                 Case{5, 'C', 'D', 'M', NoteVisualKind::Purple, NoteVisualKind::Kat},
                                 Case{5, 'D', 'C', 'K', NoteVisualKind::Purple, NoteVisualKind::Don}})
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            pattern.notes = {{{0, {1, 2}}, note.type}, {{0, {3, 4}}, note.type}, {{0, {7, 8}}, 1}, {{1, {0, 1}}, 2}};
            auto loaded = TaikoMode{}.CreateSession(pattern);
            Check(loaded.Succeeded(), "Last-hit fixture must load.");
            NoteScreen screen(*loaded.session);
            screen.Show(between);
            const auto whole = HeadOf(screen, "Lane.Note.1");
            const auto second = HeadOf(screen, "Lane.Note.2");
            Check(whole.head == L"bignote.png" && whole.overlay == L"bigcircleoverlay.png" &&
                      SameRgb(whole.tint, NoteColor("Taiko", note.whole)),
                  "A note no hit has reached is a big one in its own colour.");
            auto &root = Node(screen.Root(), "Lane.Note.1");
            const auto id = root.Id();
            const auto headId = Node(root, "AmbientHead").Id();
            const auto nodes = NodeCount(screen.Root()), loads = screen.Loads();

            screen.Press(note.first, target - RhythmDuration{70'000});
            screen.Show(between);
            Check(HeadOf(screen, "Lane.Note.1") == whole, "An early BAD leaves the big note.");
            screen.Press(note.first, target);
            screen.Show(between);
            const auto half = HeadOf(screen, "Lane.Note.1");
            Check(half.head == L"note.png" && half.overlay == L"noteoverlay.png" &&
                      SameRgb(half.tint, NoteColor("Taiko", note.half)),
                  "The first hit leaves the small note of the hit that remains.");
            // The same art, size and tint as a note that is small from the start.
            const auto smallName = note.half == NoteVisualKind::Don ? "Lane.Note.3" : "Lane.Note.4";
            const auto small = HeadOf(screen, smallName);
            Check(half.head == small.head && half.overlay == small.overlay && SameRgb(half.tint, small.tint),
                  "The small look is the ordinary small note's.");
            Check(Near(half.bounds.width, small.bounds.width) && Near(half.bounds.height, small.bounds.height) &&
                      half.bounds.width < whole.bounds.width,
                  "The small look has the ordinary small note's size.");
            for (const Rect bounds : {half.bounds, half.overlayBounds})
                Check(Near(CentreOf(bounds).x, CentreOf(whole.bounds).x) && Near(CentreOf(bounds).y, CentreOf(whole.bounds).y),
                      "The note's centre does not move.");
            Check(HeadOf(screen, "Lane.Note.2") == second, "The next big note stays as it was.");
            Check(Node(screen.Root(), "Lane.Note.1").Id() == id && Node(root, "AmbientHead").Id() == headId,
                  "The change of look keeps the note's nodes.");
            Check(NodeCount(screen.Root()) == nodes && screen.Loads() == loads, "It makes no node and reads no image.");

            screen.Press(note.wrong, target + RhythmDuration{10'000});
            screen.Show(between);
            Check(HeadOf(screen, "Lane.Note.1") == half, "A refused last hit leaves the small note.");
            loaded.session->RewindJudgements(target - RhythmDuration{80'000});
            screen.Show(between);
            Check(HeadOf(screen, "Lane.Note.1") == whole, "A rewind to before the first hit brings the big note back.");

            screen.Press(note.first, target);
            screen.Press(note.last, target + RhythmDuration{10'000});
            screen.Show(between);
            Check(!root.IsVisible(), "The last hit ends the note.");
            screen.Retry();
            screen.Show(between);
            Check(Node(screen.Root(), "Lane.Note.1").IsVisible() && HeadOf(screen, "Lane.Note.1") == whole,
                  "A retry shows the big note.");
            screen.Press(note.first, target);
            screen.Advance(target + RhythmDuration{100'000});
            screen.Show(target + RhythmDuration{100'000});
            const auto *missed = Find(screen.Root(), "Lane.Note.1");
            Check(missed == nullptr || !missed->IsVisible(), "A note missed at its last hit leaves the lane like any other.");
        }
    }

    // Short stress: a dense chart of big and purple notes, every one hit once, shown, and hit again. Each frame moves
    // to the next hit, so looks change all the time; nodes and image reads stay bounded and a change allocates nothing.
    void TestLastHitStress()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 180;
        constexpr int bigDon = 3, bigKinds = 3; // Big don, big kat and purple by turns.
        constexpr std::int64_t notes = 5000;
        for (std::int64_t i = 0; i < notes; ++i)
            pattern.notes.push_back({{i / 16, {i % 16, 16}}, bigDon + static_cast<int>(i % bigKinds)});
        auto loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "The dense big-note fixture must load.");
        NoteScreen screen(*loaded.session);
        const auto &timedNotes = loaded.session->Gear().Lanes().front().Notes();
        const auto measure = [&](const bool hitFirst)
        {
            screen.Retry();
            screen.Show({});
            const auto loads = screen.Loads();
            const auto &lane = Node(screen.Root(), "ScrollGear.Lane");
            std::size_t largest = 0, changed = 0;
            std::chrono::duration<double, std::milli> shown{}, longest{};
            for (std::size_t i = 0; i < timedNotes.size(); ++i)
            {
                const RhythmTime at = timedNotes[i].Timing();
                const bool kat = i % bigKinds == 1, purple = i % bigKinds == 2;
                if (hitFirst)
                    screen.Press(kat ? 'D' : 'C', at);
                const auto start = std::chrono::steady_clock::now();
                screen.Show(at);
                const std::chrono::duration<double, std::milli> frame = std::chrono::steady_clock::now() - start;
                shown += frame;
                longest = std::max(longest, frame);
                largest = std::max(largest, NodeCount(lane));
                changed += HeadOf(screen, std::format("Lane.Note.{}", i + 1)).head == L"note.png" ? 1 : 0;
                if (!hitFirst)
                    screen.Press(kat ? 'D' : 'C', at);
                screen.Press(kat || purple ? 'K' : 'M', at);
            }
            Check(loaded.session->Statistics().combo == timedNotes.size(), "Every note took both hits.");
            Check(screen.Loads() == loads, "Changing looks reads no image.");
            std::cout << std::format("Last-hit stress ({}): {} notes, {:.3f} ms per frame, longest {:.2f} ms, at most {} "
                                     "lane nodes.", hitFirst ? "looks change" : "looks kept", timedNotes.size(),
                                     shown.count() / static_cast<double>(timedNotes.size()), longest.count(), largest)
                      << std::endl;
            return std::pair{largest, changed};
        };
        const auto [keptNodes, keptChanges] = measure(false);
        const auto [changedNodes, changes] = measure(true);
        Check(keptChanges == 0 && changes == timedNotes.size(), "Every note was shown small between its hits.");
        Check(keptNodes == changedNodes && changedNodes < 400, "Changing looks adds no node.");

#ifdef _DEBUG
        // The same frame with and without a change of look.
        screen.Retry();
        const RhythmTime at = timedNotes[8].Timing();
        loaded.session->RewindJudgements(at);
        screen.Show(at);
        const auto allocations = [&] { return AllocationsOf([&] { screen.Show(at); }); };
        static_cast<void>(allocations());
        const long steady = allocations();
        for (int round = 0; round < 3; ++round)
        {
            static_cast<void>(loaded.session->ProcessInput('C', InputEdge::Pressed, at));
            Check(allocations() <= steady, "A frame that makes a note small allocates no more than any other.");
            Check(HeadOf(screen, "Lane.Note.9").head == L"note.png", "The frame changed the look.");
            loaded.session->RewindJudgements(at);
            Check(allocations() <= steady, "A frame that makes it big again allocates no more either.");
            Check(HeadOf(screen, "Lane.Note.9").head == L"bignote.png", "The frame changed the look back.");
        }
#endif
    }

#ifdef _DEBUG
    // The play screen asks what shows and the session whether the play is over at every frame: from the start, through
    // Lunatic, Hard and Normal with Easy behind it, past the last note, neither they nor the result's gauge allocate.
    void TestHpAskedEveryFrame()
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        constexpr std::int64_t notes = 40;
        for (std::int64_t i = 0; i < notes; ++i)
            pattern.notes.push_back({{i / 4, {i % 4, 4}}, 1});
        auto loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "The HP fixture must load.");
        PlaySession &session = *loaded.session;
        PlayHp hp = CreateSessionHp(session);
        session.SetHp(&hp);
        constexpr int frames = 1000;
        const auto asked = [&hp]
        {
            const NoteProcessResult nothingJudged;
            std::size_t answers = 0;
            const long made = AllocationsOf(
                [&]
                {
                    for (int frame = 0; frame < frames; ++frame)
                    {
                        hp.Consume(nothingJudged, false);
                        answers += hp.Shown().has_value() + hp.Judged().has_value() + !hp.RanOut();
                        answers += !hp.States().empty() + !hp.JudgedHistory().empty();
                    }
                });
            Check(made == 0, "Asking for the HP allocates nothing.");
            return answers;
        };
        static_cast<void>(asked());
        std::set<HpGaugeKind> shown{hp.Shown()->gauge.kind};
        bool layered = false;
        for (const auto &note : session.Gear().Lanes().front().Notes())
        {
            static_cast<void>(session.Update(note.Timing() + RhythmDuration{400'000}));
            Check(asked() == frames * std::size_t{5}, "Every gauge and its curve are there.");
            shown.insert(hp.Shown()->gauge.kind);
            layered |= hp.Shown()->behind.has_value();
        }
        Check(session.FinalizedNoteCount() == notes && shown.size() == 4 && layered, "The play went through every gauge.");
        session.SetHp(nullptr);
    }
#endif

    void TestCountOnlyHeadsAndCounters()
    {
        for (const int type : {11, 13, 15, 16})
        {
            AssetRenderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280, 720});
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            pattern.patternOffsetMilliseconds = 500;
            pattern.notes = {{{0, {}}, type, 1, {}, {"HitCount=3"}}, {{0, {1, 2}}, type, 2}};
            auto loaded = TaikoMode{}.CreateSession(pattern);
            Check(loaded.Succeeded(), "Ungraded head feedback fixture must load.");
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1280, 720}};
            const BuiltInAssets assets = InstallTestAssets();
            TextCatalog texts{assets};
            SkinSetSelection skin{assets};
            const UiFonts fonts{assets};
            // On the heap: tests keep their stack small (Debug borrow checks make the presenter larger).
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
            presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
            AutomationPlayback automation(*loaded.session);
            auto &root = visuals.FindCanvas(1)->Root();
            presenter.UpdatePresentation({}, automation);
            auto &counter = Node(root, "Hud.Hits.1");
            const auto &remaining = *Node(counter, "RemainingHits").GetComponent<TextVisualComponent>();
            Check(!counter.IsVisible(), "A hit counter must stay hidden before the first accepted hit.");
            for (int index = 0; index < 3; ++index)
            {
                const char key = type == 16 && index == 1 ? 'D' : 'C';
                presenter.ApplyFeedback({.keyPressed = true,
                                         .result = loaded.session->ProcessInput(
                                             key, InputEdge::Pressed, RhythmTime{900'000 + index * 100'000})});
                if (index < 2 || type == 11 || type == 13)
                    CheckOverlay(root, "");
                Check(VisibleHitLines(root) == 0, "Count-only hits must not create a timing hit line.");
                const auto beam = Node(root, "Lane.KeyBeam").GetComponent<SpriteVisualComponent>()->Style().normal;
                Check(Near(beam.red, 1) && Near(beam.green, 1) && Near(beam.blue, 1),
                      "Count-only hits must use the ungraded white key beam.");
                presenter.UpdatePresentation(RhythmTime{900'000 + index * 100'000}, automation);
                const bool active = index < 2 || type == 11 || type == 13;
                Check(counter.IsVisible() == active, "Every active counted note must show its remaining hits.");
                if (active)
                    Check(remaining.Text() == std::to_wstring(2 - index),
                          "Each accepted hit must decrement the counter.");
            }
            if (type == 11 || type == 13)
            {
                Check(!Find(root, "Hud.Focus.1"), "Roll counters must not replace the moving roll head.");
                presenter.ApplyFeedback(
                    {.keyPressed = true,
                     .result = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{1'200'000})});
                presenter.UpdatePresentation(RhythmTime{1'200'000}, automation);
                Check(counter.IsVisible() && remaining.Text() == L"0",
                      "Extra roll hits must not underflow the counter.");
            }
            presenter.ApplyFeedback({.result = loaded.session->Update(RhythmTime{1'500'000})});
            CheckOverlay(root, "MAX");
            presenter.UpdatePresentation(RhythmTime{1'500'000}, automation);
            Check(!counter.IsVisible(), "The hit counter must disappear at completion.");
            loaded.session->Reset();
            presenter.ApplyFeedback(GameplayVisualReset{});
            presenter.UpdatePresentation(RhythmTime{500'000}, automation);
            Check(!Node(root, "Hud.Hits.1").IsVisible() &&
                      loaded.session->Gear().Lanes().front().Notes().front().Progress() == NoteProgress{0, 3},
                  "Reset must clear roll/balloon/DengDeng progress and hide its counter.");
            presenter.ApplyFeedback({.result = loaded.session->Update(RhythmTime{1'500'000})});
            CheckOverlay(root, "MISS");
            presenter.Shutdown();
        }
    }

    void TestDengDengWrongOrderFeedback()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.notes = {{{0, {}}, 16, 1, {}, {"HitCount=3"}}, {{0, {1, 2}}, 16, 2}};
        auto loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "Wrong-order presentation fixture must load.");
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        // On the heap: tests keep their stack small (Debug borrow checks make the presenter larger).
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        AutomationPlayback automation(*loaded.session);
        auto &root = visuals.FindCanvas(1)->Root();
        for (const char first : {'C', 'D'})
        {
            loaded.session->Reset();
            presenter.ApplyFeedback(GameplayVisualReset{});
            const char other = first == 'C' ? 'D' : 'C';
            const std::array<char, 5> keys{first, first, other, other, first};
            const std::array<std::size_t, 5> counts{1, 1, 2, 2, 3};
            for (std::size_t index = 0; index < keys.size(); ++index)
            {
                presenter.ApplyFeedback(
                    {.keyPressed = true,
                     .result = loaded.session->ProcessInput(keys[index], InputEdge::Pressed,
                                                            RhythmTime{10'000 * static_cast<std::int64_t>(index)})});
                CheckOverlay(root, index == 4 ? "MAX" : "");
                Check(VisibleHitLines(root) == 0, "Wrong-order presses must not display a timing hit line.");
                const auto beam = Node(root, "Lane.KeyBeam").GetComponent<SpriteVisualComponent>()->Style().normal;
                Check(Near(beam.red, 1) && Near(beam.green, 1) && Near(beam.blue, 1),
                      "Wrong-order DengDeng input must remain white, never POOR/red.");
                Check(loaded.session->Gear().Lanes().front().Notes().front().Progress() ==
                          NoteProgress{counts[index], 3},
                      "The displayed count must stay unchanged on repeated actions.");
            }
        }
        presenter.Shutdown();
    }

    void TestScreenErrorLine()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        UiErrorLine line(visuals, skin, fonts);
        Check(line.Canvas() == nullptr, "The error line must not create its Canvas before a diagnostic.");
        line.Present({L"Effect file", L"quality-regression.yme:4", L"[HitSound] invalid value"}, 1280, 720);
        auto &root = line.Canvas()->Root();
        const auto text = [&](const char *name) { return std::wstring(Node(root, name).GetComponent<TextVisualComponent>()->Text()); };
        Check(line.IsShown() && text("Hud.Error.Kind") == L"Effect file" &&
              text("Hud.Error.Location") == L"quality-regression.yme:4",
              "An effect diagnostic names its kind, file and line, and cause.");
        Check(text("Hud.Error.Cause") == L"[HitSound] invalid value" &&
              Node(root, "Hud.Error.LocationChip").IsVisible(),
              "An effect diagnostic names its kind, file and line, and cause.");
        const auto plate = Node(root, "Hud.Error").BoundsInCanvas();
        Check(Near(plate.y + plate.height, 360 - UiErrorLine::Top) && Near(plate.x + plate.width * .5F, 0) &&
                  plate.width < UiErrorLine::MaximumWidth,
              "The strip hangs 20 below the top edge, centred, as wide as its text.");
        line.Present({L"Audio", {}, std::wstring(400, L'x')}, 1280, 720);
        Check(!Node(root, "Hud.Error.LocationChip").IsVisible() &&
                  Near(Node(root, "Hud.Error").BoundsInCanvas().width, UiErrorLine::MaximumWidth),
              "A cause without a file hides the chip, and a long cause stops at the maximum width on one line.");
        visuals.OnResize(405, 720);
        line.OnResize(405, 720);
        Check(Node(root, "Hud.Error").BoundsInCanvas().width <= 405 - UiErrorLine::ScreenMargin * 2 + .01F,
              "A narrow screen keeps the screen margin.");
        line.Present({}, 1280, 720);
        Check(!line.IsShown(), "A cleared diagnostic hides the line.");
        line.Shutdown();
    }
    void TestHighlightJudgementCircle()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        for (int measure = 0; measure < 4; ++measure)
            pattern.notes.push_back({{measure, {}}, 1});
        EffectDocument effects;
        effects.commands.push_back({.position = {1, {}}, .kind = MakeEffectKind(EffectCommandType::Highlight), .beginValue = 1, .endValue = 1});
        effects.commands.push_back({.position = {2, {}}, .kind = MakeEffectKind(EffectCommandType::Highlight), .beginValue = 0, .endValue = 0});
        auto loaded = TaikoMode{}.CreateSession(pattern, effects);
        Check(loaded.Succeeded(), "Highlight fixture must load.");
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        // On the heap: tests keep their stack small (Debug borrow checks make the presenter larger).
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        AutomationPlayback automation(*loaded.session);
        auto &root = visuals.FindCanvas(1)->Root();
        const auto timeline = MakeTimeline(pattern);
        const auto start = timeline.Compile({1, {}}), end = timeline.Compile({2, {}});
        const auto gold = [&] { return Node(root, "Lane.JudgementCircle.Highlight").GetComponent<SpriteVisualComponent>()->Style().normal.alpha; };
        presenter.UpdatePresentation(start - RhythmDuration{10'000}, automation);
        Check(!Node(root, "Lane.JudgementCircle.Highlight").IsVisible() && !Node(root, "Lane.Highlight.Glow").IsVisible(),
              "Outside Highlight the judgement circle is unchanged.");
        presenter.UpdatePresentation(start + RhythmDuration{125'000}, automation);
        Check(gold() > .4F && gold() < .7F, "Highlight fades in over 250 ms of song time.");
        presenter.UpdatePresentation(start + RhythmDuration{250'000}, automation);
        Check(Near(gold(), 1) && Node(root, "Lane.Highlight.Glow").IsVisible() && Node(root, "Lane.JudgementCircle.HighlightRing").IsVisible(),
              "Full Highlight shows the gold circle, the glow and the ring.");
        // 120 BPM: a beat is 500 ms. Just after a beat the pulse is near 1; late in the beat near 0.
        presenter.UpdatePresentation(start + RhythmDuration{510'000}, automation);
        const auto beat = Node(root, "Lane.JudgementCircle.HighlightRing").NodeSize().width;
        presenter.UpdatePresentation(start + RhythmDuration{900'000}, automation);
        Check(Node(root, "Lane.JudgementCircle.HighlightRing").NodeSize().width < beat,
              "The ring is largest on the beat and shrinks before the next one.");
        presenter.UpdatePresentation(end - RhythmDuration{10'000}, automation);
        presenter.UpdatePresentation(end + RhythmDuration{125'000}, automation);
        Check(gold() > 0 && gold() < 1, "Highlight fades out after its end.");
        presenter.UpdatePresentation(start - RhythmDuration{1}, automation);
        Check(!Node(root, "Lane.JudgementCircle.Highlight").IsVisible(), "A backward seek lands on the new state without fading.");
        const auto glow = Node(root, "Lane.Highlight").ClipRect();
        Check(glow.has_value() && Near(glow->height, Node(root, "ScrollGear.Lane").NodeSize().height),
              "The glow is clipped to the lane, never over the input panel.");
        presenter.Shutdown();
    }
    void TestPresenterEventPriority()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280.0F, 720.0F});
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 180;
        PatternNote note;
        note.keyType = 1;
        pattern.notes.push_back(note);
        auto loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "Presenter fixture must build.");
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        // On the heap: tests keep their stack small (Debug borrow checks make the presenter larger).
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        AutomationPlayback automation(*loaded.session);
        auto &root = visuals.FindCanvas(1)->Root();
        NoteProcessResult rollover;
        rollover.events.push_back(Event(NoteEventType::Missed, JudgementGrade::Miss));
        rollover.events.push_back(Event(NoteEventType::HitAccepted, JudgementGrade::Max));
        rollover.events.push_back(Event(NoteEventType::Completed, JudgementGrade::Max));
        presenter.ApplyFeedback({.keyPressed = true, .result = rollover});
        CheckOverlay(root, "MAX");
        presenter.ApplyFeedback(GameplayVisualReset{});
        CheckOverlay(root, "");
        NoteProcessResult empty;
        empty.events.push_back(Event(NoteEventType::InputRejected, JudgementGrade::Miss));
        empty.events.push_back(Event(NoteEventType::Missed, JudgementGrade::Miss));
        presenter.ApplyFeedback({.keyPressed = true, .result = empty});
        CheckOverlay(root, "");
        const auto beam = Node(root, "Lane.KeyBeam").GetComponent<SpriteVisualComponent>()->Style().normal;
        Check(Near(beam.red, 1.0F) && Near(beam.green, 1.0F) && Near(beam.blue, 1.0F),
              "Out-of-range input must only produce the white key beam.");
        Check(Near(beam.alpha, 1.0F), "The default key beam opacity draws the beam as before.");
        // The player's opacity scales the beam of every mode, through its fade.
        presenter.ConfigureKeyBeamOpacity(40);
        presenter.ApplyFeedback({.keyPressed = true, .result = empty});
        const auto dimmed = [&] { return Node(root, "Lane.KeyBeam").GetComponent<SpriteVisualComponent>()->Style().normal; };
        Check(Near(dimmed().alpha, 0.4F) && Near(dimmed().red, 1.0F), "A 40% key beam starts at 40% alpha.");
        presenter.AdvanceEffects(0.1);
        Check(Near(dimmed().alpha, 0.2F), "The fade keeps the chosen opacity as its ceiling.");
        presenter.ConfigureKeyBeamOpacity(0);
        presenter.ApplyFeedback({.keyPressed = true, .result = empty});
        Check(Near(dimmed().alpha, 0.0F), "A 0% key beam is invisible.");
        presenter.ConfigureKeyBeamOpacity(100);
        // Background brightness darkens the background toward black (osu!'s dim) and leaves its alpha.
        const auto backgroundColor = [&] { return Node(root, "Background").GetComponent<SpriteVisualComponent>()->Style().normal; };
        const auto plain = backgroundColor();
        presenter.ConfigureBackgroundBrightness(25);
        Check(Near(backgroundColor().red, plain.red * .25F) && Near(backgroundColor().blue, plain.blue * .25F) &&
                  Near(backgroundColor().alpha, 1.0F),
              "A 25% background brightness scales the background colour to a quarter.");
        presenter.ConfigureBackgroundBrightness(0);
        Check(Near(backgroundColor().red, 0.0F) && Near(backgroundColor().green, 0.0F), "0% draws the background black.");
        presenter.ConfigureBackgroundBrightness(100);
        Check(Near(backgroundColor().red, plain.red), "100% restores the background as it was.");
        NoteProcessResult wrong;
        wrong.events.push_back(Event(NoteEventType::InputRejected, JudgementGrade::Perfect));
        presenter.ApplyFeedback({.keyPressed = false, .result = wrong});
        CheckOverlay(root, "");
        presenter.ApplyFeedback({.keyPressed = true, .result = wrong});
        CheckOverlay(root, "POOR");
        presenter.Shutdown();
    }
    // A roll that ends early, because the next note is within GOOD, is still drawn up to its tail like a tick roll, and
    // its judgement text and combo come at the early end.
    void TestEarlyEndedRollStaysVisible()
    {
        for (const int type : {11, 12, 13, 14})
        {
            AssetRenderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280, 720});
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            // 0-0.5 s with a Don on the tail; the tick roll's one tick is its head.
            pattern.notes = {{{0, {}}, type, 1, {}, {type % 2 == 1 ? "HitCount=1" : "TickDivision=1"}},
                             {{0, {1, 4}}, type, 2},
                             {{0, {1, 4}}, 1}};
            for (std::size_t i = 0; i < pattern.notes.size(); ++i)
                pattern.notes[i].sourceOrder = i;
            auto loaded = TaikoMode{}.CreateSession(pattern);
            Check(loaded.Succeeded(), "Early roll fixture must load.");
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1280, 720}};
            const BuiltInAssets assets = InstallTestAssets();
            TextCatalog texts{assets};
            SkinSetSelection skin{assets};
            const UiFonts fonts{assets};
            const auto presenter = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
            presenter->Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
            AutomationPlayback automation(*loaded.session);
            auto &root = visuals.FindCanvas(1)->Root();
            static_cast<void>(loaded.session->ProcessInput('C', InputEdge::Pressed, {}));
            // The Don's GOOD begins 54.5 ms before the tail.
            constexpr RhythmTime early{445'500}, shown{499'999}, tail{500'000};
            presenter->ApplyFeedback({.result = loaded.session->Update(early)});
            const auto &roll = loaded.session->Gear().Lanes().front().Notes().front();
            Check(roll.State() == NoteState::Completed, "The roll must have ended before its tail.");
            for (const auto time : {early, shown})
            {
                presenter->UpdatePresentation(time, automation);
                const auto *node = Find(root, "Lane.Note.1");
                Check(node != nullptr && node->IsVisible(), "An early ended roll must stay visible up to its tail.");
            }
            Check(loaded.session->Statistics().combo == 1, "The combo counts the roll at its early end.");
            presenter->UpdatePresentation(tail, automation);
            const auto *gone = Find(root, "Lane.Note.1");
            Check(gone == nullptr || !gone->IsVisible(), "It goes at its tail.");
            const auto *next = Find(root, "Lane.Note.2");
            Check(next != nullptr && next->IsVisible(), "The note on the tail waits to be hit.");
            presenter->Shutdown();
        }
    }

    void TestRollCompletionAndProcessedTicks()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.baseBpm = 120;
        pattern.notes = {{{0, {}}, 12, 1, {}, {"TickDivision=16"}}, {{0, {1, 4}}, 12, 2}};
        auto loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "Tick presentation fixture must load.");
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        // On the heap: tests keep their stack small (Debug borrow checks make the presenter larger).
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        AutomationPlayback automation(*loaded.session);
        auto &root = visuals.FindCanvas(1)->Root();
        const auto visibleTicks = [&]
        {
            std::size_t count = 0;
            const auto visit = [&](const auto &self, const Visual2DNode &node) -> void
            {
                if (node.Name() == "LongNote.Tick" && node.IsVisible())
                    ++count;
                for (const auto &child : node.Children())
                    self(self, *child);
            };
            visit(visit, root);
            return count;
        };
        presenter.UpdatePresentation(RhythmTime{}, automation);
        Check(visibleTicks() == 4, "All body ticks, including the aligned tail, must start visible.");
        presenter.ApplyFeedback(
            {.keyPressed = true, .result = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{})});
        presenter.ApplyFeedback(
            {.keyPressed = true,
             .result = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{75'000})});
        presenter.UpdatePresentation(RhythmTime{75'000}, automation);
        Check(visibleTicks() == 3, "An early accepted tick must disappear before its scheduled time.");
        presenter.ApplyFeedback(
            {.keyPressed = true,
             .result = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{250'000})});
        presenter.ApplyFeedback(
            {.keyPressed = true,
             .result = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{375'000})});
        presenter.UpdatePresentation(RhythmTime{375'000}, automation);
        Check(visibleTicks() == 1, "The unprocessed tail tick must remain visible after the other ticks.");
        presenter.ApplyFeedback(
            {.keyPressed = true,
             .result = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{500'000})});
        presenter.UpdatePresentation(RhythmTime{500'000}, automation);
        Check(visibleTicks() == 0, "An accepted tail tick must disappear immediately.");
        presenter.ApplyFeedback({.result = loaded.session->Update(RhythmTime{500'000})});
        CheckOverlay(root, "MAX");
        presenter.AdvanceEffects(.2);
        CheckOverlay(root, "");
        loaded.session->Reset();
        presenter.ApplyFeedback(GameplayVisualReset{});
        presenter.UpdatePresentation(RhythmTime{}, automation);
        Check(visibleTicks() == 4, "Reset must restore consumed tick sprites, including the tail.");
        // The untouched tail tick keeps its window past the tail, so the MISS shows at that window's late edge.
        const auto settle = RhythmTime{500'000} +
            loaded.session->Gear().Lanes().front().Notes().front().Profile().HalfWindow(JudgementGrade::Good);
        presenter.ApplyFeedback({.result = loaded.session->Update(RhythmTime{500'000})});
        CheckOverlay(root, "");
        presenter.ApplyFeedback({.result = loaded.session->Update(settle)});
        CheckOverlay(root, "MISS");
        presenter.UpdatePresentation(settle, automation);
        Check(visibleTicks() == 0, "Expired/missed ticks must also be hidden.");
        presenter.Shutdown();
        pattern.notes.back().position = {0, {1, 1}};
        pattern.notes.front().extraData = {"TickDivision=8"};
        pattern.timing.push_back({{0, {1, 2}}, TimingDirectiveType::DelayMilliseconds, -750});
        loaded = TaikoMode{}.CreateSession(pattern);
        Check(loaded.Succeeded(), "Negative-delay tick fixture must load.");
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        automation = AutomationPlayback(*loaded.session);
        auto &delayedRoot = visuals.FindCanvas(2)->Root();
        const auto visibleDelayedTicks = [&]
        {
            return std::ranges::count_if(Node(delayedRoot, "Lane.Note.1").Children(), [](const auto &child)
                                         { return child->Name() == "LongNote.Tick" && child->IsVisible(); });
        };
        const auto minimumTickY = [&]
        {
            float minimum = std::numeric_limits<float>::infinity();
            for (const auto &child : Node(delayedRoot, "Lane.Note.1").Children())
                if (child->Name() == "LongNote.Tick" && child->IsVisible())
                    minimum = std::min(minimum, child->Bounds().y);
            return minimum;
        };
        presenter.ApplyFeedback(
            {.keyPressed = true, .result = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{})});
        presenter.UpdatePresentation(RhythmTime{200'000}, automation);
        const auto firstY = minimumTickY();
        Check(visibleDelayedTicks() == 5,
              "Overwritten ticks must not be presented or judged; the active tail remains.");
        presenter.ApplyFeedback(
            {.keyPressed = true,
             .result = loaded.session->ProcessInput('C', InputEdge::Pressed, RhythmTime{200'000})});
        presenter.UpdatePresentation(RhythmTime{200'000}, automation);
        Check(std::isfinite(firstY) && minimumTickY() > firstY && visibleDelayedTicks() == 4,
              "Surviving processed ticks must disappear after overwritten ticks have been excluded.");
        presenter.Shutdown();
    }
    std::string Number(Visual2DNode &root, std::string_view name)
    {
        // HUD numbers are ASCII digits and signs, so each character narrows without loss.
        const auto text = Node(root, std::string(name)).GetComponent<TextVisualComponent>()->Text();
        std::string number;
        number.reserve(text.size());
        for (const wchar_t character : text)
            number.push_back(static_cast<char>(character));
        return number;
    }
    // The failure's view (FAIL-01): what it shows at each moment, with the screen's two halves and without them, and
    // that showing and hiding it again and again leaves nothing behind.
    void TestFailView()
    {
        const auto sprite = [](const Visual2DNode &node) { return node.GetComponent<SpriteVisualComponent>(); };
        const auto alpha = [&sprite](const Visual2DNode &node) { return sprite(node)->Style().normal.alpha; };
        for (const bool pictures : {true, false})
        {
            AssetRenderer renderer;
            renderer.makesCanvasImages = pictures;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280.0F, 720.0F});
            const BuiltInAssets assets = InstallTestAssets();
            const SkinSetSelection skin{assets};
            // The play screen's stand-in: a Canvas of the window's size.
            Visual2DCanvas screen{{1280.0F, 720.0F}};
            screen.SetViewportSize({1280.0F, 720.0F});
            GameplayFailView view(visuals, skin);
            Check(FindOnCanvases(visuals, "Gameplay.Fail") == nullptr && visuals.CanvasCount() == 0,
                  "A play that does not fail makes nothing for a failure.");
            const auto node = [&visuals](const std::string_view name) -> const Visual2DNode &
            {
                const auto *found = FindOnCanvases(visuals, name);
                if (found == nullptr)
                    throw std::runtime_error("A node of the failure is missing: " + std::string(name));
                return *found;
            };
            const auto shown = [&node](const std::string_view name)
            {
                for (const auto *at = &node(name); at != nullptr; at = at->Parent())
                    if (!at->IsVisible())
                        return false;
                return true;
            };
            const auto bitsShown = [&visuals]
            {
                const auto &root = *FindOnCanvases(visuals, "Gameplay.Fail");
                return std::ranges::count_if(root.Children(), [](const auto &child)
                { return child->Name() == "Gameplay.Fail.Bit" && child->IsVisible(); });
            };

            view.Present(0.0);
            const auto leases = visuals.LiveLeases();
            Check(visuals.CanvasCount() == 1 && shown("Gameplay.Fail"), "The failure shows on a Canvas of its own.");
            Check(!shown("Gameplay.Fail.Upper") && !shown("Gameplay.Fail.Slash") && !shown("Gameplay.Fail.WordUpper"),
                  "At first only the screen itself shows.");
            Check(alpha(node("Gameplay.Fail.Dim")) == 0.0F && alpha(node("Gameplay.Fail.Fade")) == 0.0F, "Nothing is dark yet.");
            // The play screen shows the moment the play failed: its picture is taken once, and the halves follow at the
            // next presentation.
            view.Capture(screen);
            view.Capture(screen);
            Check(renderer.canvasPictures.size() == (pictures ? 1U : 0U), "The screen's picture is taken once.");
            view.Present(0.05);
            if (pictures)
            {
                constexpr std::size_t Strips = 1280 / ScreenCut::StripPixels;
                Check(renderer.canvasPictures.size() == 3 && renderer.canvasPictures[0].width == 1280 &&
                          renderer.canvasPictures[0].height == 720,
                      "The screen's picture and its two halves are pictures of the window's size.");
                // One strip for each two pixels across: every strip of a line through the middle has some height.
                Check(renderer.canvasPictures[0].strips == 0 && renderer.canvasPictures[1].strips == Strips &&
                          renderer.canvasPictures[2].strips == Strips,
                      "Each half is the screen's picture in strips that end at the line.");
                Check(shown("Gameplay.Fail.Upper") && shown("Gameplay.Fail.Lower") && shown("Gameplay.Fail.Behind"),
                      "With its pictures made, the screen's halves take the screen's place.");
                const auto upper = sprite(node("Gameplay.Fail.Upper"))->Style().normalImage, lower = sprite(node("Gameplay.Fail.Lower"))->Style().normalImage;
                Check(AssetRenderer::IsCanvasPicture(upper) && AssetRenderer::IsCanvasPicture(lower) && upper.value != lower.value,
                      "The halves show the two pictures.");
                Check(alpha(node("Gameplay.Fail.Dim")) == 0.0F && sprite(node("Gameplay.Fail.Upper"))->Style().normal.red < 1.0F,
                      "The halves themselves are dimmed.");
            }
            else
                Check(!shown("Gameplay.Fail.Upper") && !shown("Gameplay.Fail.Behind") && alpha(node("Gameplay.Fail.Dim")) > 0.1F,
                      "Without pictures the screen stays as it is, dimmed.");

            view.Present(0.15);
            Check(shown("Gameplay.Fail.Slash") && !shown("Gameplay.Fail.UpperLine") && bitsShown() == 0,
                  "The streak crosses the screen before anything is cut.");
            Check(alpha(node("Gameplay.Fail.Flash")) == 0.0F, "The flash has not come yet.");
            view.Present(0.19);
            Check(alpha(node("Gameplay.Fail.Flash")) > 0.05F && alpha(node("Gameplay.Fail.Flash")) <= 0.16F,
                  "The whole screen lights up once, by a sixth at most.");
            view.Present(0.30);
            Check(shown("Gameplay.Fail.UpperLine") && shown("Gameplay.Fail.LowerLine") && shown("Gameplay.Fail.Slash"),
                  "The line stays where the streak went.");
            const auto place = [&node](const std::string_view name) { return node(name).Bounds(); };
            if (pictures)
                Check(std::abs(place("Gameplay.Fail.Upper").x + 640.0F) < 3.1F && std::abs(place("Gameplay.Fail.Upper").y + 360.0F) < 3.1F,
                      "While the cut stands still the halves creep three units at most.");
            view.Present(0.34);
            Check(alpha(node("Gameplay.Fail.Flash")) == 0.0F, "The flash is over.");
            view.Present(0.70);
            Check(!shown("Gameplay.Fail.Slash") && bitsShown() > 0, "The streak is gone and bits fly off the line.");
            // A turned part is its pivot and, under it, the picture.
            const auto picture = [&node](const std::string_view name) -> const Visual2DNode &
            { return *node(name).Children().front(); };
            Check(shown("Gameplay.Fail.WordUpper") && alpha(picture("Gameplay.Fail.WordUpper")) < 0.5F, "The word begins to show.");
            if (pictures)
            {
                const Rect upper = place("Gameplay.Fail.Upper"), lower = place("Gameplay.Fail.Lower");
                Check(upper.y > lower.y + 50.0F && upper.x < lower.x - 100.0F,
                      "The halves slide apart: the upper one up and back along the line, the lower one down and on.");
            }
            view.Present(1.30);
            Check(bitsShown() == 0 && alpha(picture("Gameplay.Fail.WordUpper")) == 1.0F,
                  "The bits are gone and the word stands whole.");
            Check(alpha(picture("Gameplay.Fail.UpperLine")) == 0.0F, "The line has faded.");
            if (pictures)
            {
                // Without the shake the two halves have moved the same way, mirrored.
                const Rect upper = place("Gameplay.Fail.Upper"), lower = place("Gameplay.Fail.Lower");
                Check(Near(upper.x + 640.0F, -(lower.x + 640.0F)) && Near(upper.y + 360.0F, -(lower.y + 360.0F)),
                      "The halves move apart by the same way.");
                // From the cut to the end, shaking or not, each half stays on the straight line it ends on.
                const float endX = upper.x + 640.0F, endY = upper.y + 360.0F, end = std::hypot(endX, endY);
                Check(endX < -100.0F && endY > 100.0F, "The upper half goes up and to the left.");
                const auto along = [&](const std::string_view name)
                {
                    const float x = place(name).x + 640.0F, y = place(name).y + 360.0F;
                    Check(std::abs(x * endY - y * endX) / end < 0.01F, "A half goes in a straight line.");
                    return (x * endX + y * endY) / end;
                };
                float before{};
                for (int frame = 20; frame <= 130; ++frame)
                {
                    view.Present(frame / 100.0);
                    const float apart = along("Gameplay.Fail.Upper") - along("Gameplay.Fail.Lower");
                    Check(apart >= before - 0.01F, "The halves never come back together.");
                    before = apart;
                }
            }
            Check(alpha(node("Gameplay.Fail.Fade")) == 0.0F, "It is not dark yet.");
            view.Present(1.70);
            Check(alpha(node("Gameplay.Fail.Fade")) > 0.5F && alpha(node("Gameplay.Fail.Fade")) < 1.0F, "At the end it goes dark.");
            view.Present(9.0);
            Check(alpha(node("Gameplay.Fail.Fade")) == 1.0F, "Past its end the failure stays dark.");

            view.Hide();
            Check(!shown("Gameplay.Fail") && visuals.LiveLeases() == leases, "Hidden, the failure lets the screen's pictures go.");
            Check(renderer.releasedCanvasPictures == renderer.canvasPictures.size(), "Each of them is released.");
            // Shown and hidden again and again: the same Canvas, nodes and leases, and no picture kept.
            const auto nodes = NodeCount(*FindOnCanvases(visuals, "Gameplay.Fail"));
            constexpr int Rounds = 300;
            const auto begin = std::chrono::steady_clock::now();
            for (int round = 0; round < Rounds; ++round)
            {
                view.Present(0.0);
                view.Capture(screen);
                for (const double seconds : {0.02, 0.25, 0.60, 1.00, 1.79})
                    view.Present(seconds);
                view.Hide();
            }
            const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;
            Check(visuals.CanvasCount() == 1 && visuals.LiveLeases() == leases, "Failing again and again makes no Canvas and keeps no lease.");
            Check(NodeCount(*FindOnCanvases(visuals, "Gameplay.Fail")) == nodes, "It makes no node either.");
            Check(renderer.releasedCanvasPictures == renderer.canvasPictures.size(), "Every picture made was released.");
            std::printf("Failure view, %s: %d failures shown and hidden in %.1f ms (%zu pictures)\n",
                        pictures ? "with pictures" : "without pictures", Rounds, spent.count(), renderer.canvasPictures.size());
            view.Shutdown();
            Check(visuals.CanvasCount() == 0 && visuals.LiveLeases() == 0, "Shutdown lets everything go.");
        }
    }

    void TestStatisticsHud()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        auto parsed = ChartParser{}.ParsePattern(
            "[Metadata]\nName: HUD\nBase BPM: 120\n[Difficulty]\nMode: Taiko\n"
            "[Time Signature]\n[Pattern]\n0/1,1,0\n1/4,1,0\n1/2,1,0\n", "hud.ymp");
        auto loaded = TaikoMode{}.CreateSession(parsed.document);
        Check(loaded.Succeeded(), "HUD fixture must load.");
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        // On the heap: tests keep their stack small (Debug borrow checks make the presenter larger).
        const auto presenterOwner = std::make_unique<GameplayPresenter>(visuals, texts, skin, fonts);
        GameplayPresenter &presenter = *presenterOwner;
        presenter.Initialize({meshes, textRendering, renderer, audio, windowSize}, *loaded.session);
        AutomationPlayback automation(*loaded.session);
        auto &root = visuals.FindCanvas(1)->Root();
        const auto hit = [&](char key, std::int64_t time)
        {
            static_cast<void>(loaded.session->ProcessInput(key, InputEdge::Pressed, RhythmTime{time}));
            static_cast<void>(loaded.session->ProcessInput(key, InputEdge::Released, RhythmTime{time}));
        };
        const auto numberNodes = [&] { return NodeCount(Node(root, "Hud.JudgeCountsPanel")) + NodeCount(Node(root, "Hud.ScorePanel")); };
        const auto nodes = numberNodes(), loads = renderer.loads;
        presenter.UpdatePresentation({}, automation);
        Check(Number(root, "Hud.Combo") == "0" && Number(root, "Hud.Score") == "0",
              "New attempts show zero combo/score.");
        Check(Find(Node(root, "Input.Panel"), "Hud.Combo") != nullptr,
              "Combo must belong to the key layout and inherit its transform.");
        const auto combo = Node(root, "Hud.Combo").Bounds();
        for (const auto &child : Node(root, "Input.Panel").Children())
            if (child->Name() == "Input.Key.Face")
                Check(combo.y + combo.height <= child->Bounds().y,
                      "Combo must fit beneath the existing key faces.");
        hit('C', 0);
        presenter.UpdatePresentation({}, automation);
        Check(Number(root, "Hud.Score") == "33333333" && Number(root, "Hud.Combo") == "1" &&
                  Number(root, "Hud.JudgementCount0") == "1",
              "One perfect note out of three earns one third of the maximum score, one combo and one MAX.");
        hit('D', 500'000);
        hit('C', 500'000);
        static_cast<void>(loaded.session->Update(RhythmTime{1'200'000}));
        presenter.UpdatePresentation(RhythmTime{1'200'000}, automation);
        Check(Number(root, "Hud.Score") == "33333333" && Number(root, "Hud.Combo") == "0" &&
              Number(root, "Hud.JudgementCount5") == "1",
              "POOR and automatic MISS update exact score/counts and break combo.");
        Check(Number(root, "Hud.JudgementCount7") == "1",
              "POOR and automatic MISS update exact score/counts and break combo.");
        loaded.session->RewindJudgements(RhythmTime{500'000});
        presenter.UpdatePresentation(RhythmTime{500'000}, automation);
        Check(Number(root, "Hud.Score") == "33333333" && Number(root, "Hud.Combo") == "1" &&
              Number(root, "Hud.JudgementCount5") == "0", "Rewind immediately restores all visible HUD values.");
        Check(Number(root, "Hud.JudgementCount7") == "0", "Rewind immediately restores all visible HUD values.");
        for (const auto width : {405U, 1280U, 1920U})
        {
            visuals.OnResize(width, 720);
            presenter.OnResize();
            for (std::size_t i = 0; i < 8; ++i)
            {
                const auto bounds = Node(root, "Hud.JudgementCount" + std::to_string(i)).BoundsInCanvas();
                Check(bounds.x >= -static_cast<float>(width) * .5F &&
                          bounds.x + bounds.width <= static_cast<float>(width) * .5F,
                      "Counters must wrap within narrow and wide viewports.");
                if (width >= 1280)
                    Check(bounds.x >= static_cast<float>(width) * .5F - 496 && bounds.y + bounds.height <= -232,
                          "The bottom-right count panel must leave the central processing area free.");
            }
        }
        loaded.session->Reset();
        presenter.UpdatePresentation({}, automation);
        Check(Number(root, "Hud.Score") == "0" && Number(root, "Hud.Combo") == "0" &&
                  Number(root, "Hud.JudgementCount0") == "0", "Reset clears every visible statistic.");
        Check(numberNodes() == nodes && renderer.loads == loads,
              "Updates/resizes reuse every number node and image independently of note pooling.");
        const auto accuracy = Node(root, "Hud.Accuracy").BoundsInCanvas();
        const auto panel = Node(root, "Hud.ScorePanel").BoundsInCanvas();
        const auto score = Node(root, "Hud.Score").BoundsInCanvas();
        const bool panelAtTopRight = Near(panel.y + panel.height, 360 - 24) && Near(panel.x + panel.width, 960);
        const bool accuracyInPanel = accuracy.x >= panel.x && accuracy.y >= panel.y;
        Check(panelAtTopRight && accuracyInPanel && accuracy.width > 100,
              "Accuracy keeps a fixed 100.00% width inside the top-right panel (osu! layout).");
        Check(Near(accuracy.x + accuracy.width, score.x + score.width) && accuracy.y + accuracy.height <= score.y,
              "Accuracy is right-aligned on the line right below the score.");
        presenter.Shutdown();
    }
    void TestHpGauge()
    {
        AssetRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280.0F, 720.0F});
        Visual2DCanvas canvas;
        const auto baseline = NodeCount(canvas.Root());
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        GameplayHpView view;
        view.Initialize(visuals, skin, canvas.Root());
        view.SetLayout(1280, 160);
        auto &frame = Node(canvas.Root(), "Hud.HP.Frame");
        auto &fill = Node(canvas.Root(), "Hud.HP.Fill");
        auto &marker = Node(canvas.Root(), "Hud.HP.ClearMarker");
        auto &lock = Node(canvas.Root(), "Hud.HP.Lock");
        auto &behind = Node(canvas.Root(), "Hud.HP.FillBehind");
        Check(NodeCount(canvas.Root()) == baseline + 5 && frame.Children().size() == 4,
              "HP consists of the frame, the fill, the one behind it, the clear marker and the lock.");
        const auto shown = [](const HpGaugeKind kind, const double percent)
        { return HpShown{{.kind = kind, .percent = percent}, std::nullopt}; };
        Check(Near(frame.Bounds().x, -640) && Near(frame.Bounds().y, 176) && Near(frame.Bounds().width, 490),
              "The HP frame starts at the left screen edge, 16 above the gear.");
        Check(Near(frame.Bounds().height, 24), "The HP frame starts at the left screen edge, 16 above the gear.");
        Check(!fill.IsVisible() && !lock.IsVisible(), "A gauge without a value shows no fill and no lock.");
        const auto image = [&](Visual2DNode &node)
        { return renderer.paths.at(node.GetComponent<SpriteVisualComponent>()->Style().normalImage.value).filename().wstring(); };
        const auto nodes = NodeCount(canvas.Root());
        const auto tint = [&] { return fill.GetComponent<SpriteVisualComponent>()->Style().normal; };
        const auto sameColour = [](const Color &left, const Color &right) {
            return Near(left.red, right.red) && Near(left.green, right.green) && Near(left.blue, right.blue);
        };
        // Gauges with a clear line: below it Easy is the plain picture in green, Normal and the gauge of an old record
        // the skin's Low picture; from it all three are the skin's Clear picture.
        for (const HpGaugeKind kind : {HpGaugeKind::Easy, HpGaugeKind::Normal, HpGaugeKind::Legacy})
            for (const auto percent : {30.0, 59.9, 60.0, 100.0, 0.0})
            {
                view.Update({shown(kind, percent), false});
                const auto *sprite = fill.GetComponent<SpriteVisualComponent>();
                Check(Near(fill.Bounds().x, 32) && Near(fill.Bounds().width, 454 * static_cast<float>(percent / 100)) &&
                          Near(sprite->UvScale().x, static_cast<float>(percent / 100)),
                      "The fill is cropped from the left to the live gauge value, never stretched.");
                const bool easyBelow = kind == HpGaugeKind::Easy && percent < 60.0;
                const std::wstring picture = percent >= 60.0 ? L"FillClear.png" : easyBelow ? L"Fill.png" : L"FillLow.png";
                Check(percent == 0 || image(fill) == picture, "The fill changes at the clear line.");
                Check(sameColour(tint(), easyBelow ? ui_colors::theme::EasyGauge : ui_colors::White),
                      "Only Easy below its clear line has a colour put on the fill.");
                Check(marker.IsVisible() && Near(marker.Bounds().x + marker.Bounds().width / 2, 32 + 454 * .6F),
                      "The clear marker sits at the gauge's clear line.");
            }
        // Hard and Lunatic: the plain picture in the gauge's colour, and no clear line.
        for (const HpGaugeKind kind : {HpGaugeKind::Hard, HpGaugeKind::Lunatic})
            for (const auto percent : {10.0, 64.0, 100.0})
            {
                view.Update({shown(kind, percent), false});
                Check(image(fill) == L"Fill.png" && sameColour(tint(), HpGaugeColor(kind)),
                      "Hard and Lunatic show the plain fill in their colour.");
                Check(!marker.IsVisible() && Near(fill.Bounds().width, 454 * static_cast<float>(percent / 100)),
                      "They have no clear marker.");
            }
        {
            namespace theme = ui_colors::theme;
            const auto colour = [](const HpGaugeKind kind) { return HpGaugeColor(kind); };
            Check(sameColour(colour(HpGaugeKind::Hard), theme::HardGauge) && sameColour(colour(HpGaugeKind::Lunatic), theme::LunaticGauge),
                  "Hard is red and Lunatic purple.");
            Check(sameColour(colour(HpGaugeKind::Easy), theme::EasyGauge) && sameColour(colour(HpGaugeKind::Normal), theme::Curve),
                  "On the result screen Easy's curve is green and Normal's the graph's own colour.");
            Check(!sameColour(theme::EasyGauge, theme::HardGauge) && !sameColour(theme::EasyGauge, theme::LunaticGauge),
                  "The gauges' colours differ.");
        }
        // The gauge behind: under the fill, seen through, in its own colour below its clear line and gold from it.
        struct Layered
        {
            double percent, behind;
            const wchar_t *picture;
            Color colour;
        };
        for (const auto &[percent, reach, picture, colour] :
             {Layered{20, 38, L"Fill.png", ui_colors::theme::EasyGauge}, Layered{45, 66, L"FillClear.png", ui_colors::White},
              Layered{72, 86, L"FillClear.png", ui_colors::White}, Layered{0, 60, L"FillClear.png", ui_colors::White}})
        {
            HpShown layered = shown(HpGaugeKind::Normal, percent);
            layered.behind = HpGaugeState{.kind = HpGaugeKind::Easy, .percent = reach};
            view.Update({layered, false});
            const Color behindTint = behind.GetComponent<SpriteVisualComponent>()->Style().normal;
            Check(behind.IsVisible() && image(behind) == picture && sameColour(behindTint, colour), "Easy behind it has its own colour.");
            Check(Near(behindTint.alpha, HpGaugeBehindOpacity) && Near(tint().alpha, 1), "Only the gauge behind is seen through.");
            Check(Near(behind.Bounds().width, 454 * static_cast<float>(reach / 100)) && Near(behind.Bounds().x, 32) &&
                      Near(fill.Bounds().width, 454 * static_cast<float>(percent / 100)),
                  "Each fill is cropped at its own gauge.");
            const auto &children = frame.Children();
            const auto place = [&](const Visual2DNode &node)
            { return std::ranges::find_if(children, [&node](const auto &child) { return &*child == &node; }) - children.begin(); };
            Check(place(behind) < place(fill) && behind.ZIndex() == fill.ZIndex(), "It is drawn first, under the fill.");
            Check(fill.IsVisible() == (percent > 0) && marker.IsVisible(), "The clear marker is the shown gauge's.");
        }
        view.Update({shown(HpGaugeKind::Hard, 50), false});
        Check(!behind.IsVisible(), "Without a gauge behind there is one fill.");
        view.Update({shown(HpGaugeKind::Normal, 60), true});
        Check(marker.IsVisible() && image(fill) == L"FillClear.png" && lock.IsVisible(),
              "The lock appears once HP is disabled.");
        view.SetLayout(800, 160);
        Check(Near(frame.Bounds().x, -400) && Near(fill.Bounds().width, 454 * .6F) && lock.IsVisible(),
              "Resizing preserves HP and the lock without allocating new nodes.");
        Check(NodeCount(canvas.Root()) == nodes, "Resizing preserves HP and the lock without allocating new nodes.");
        view.Shutdown();
    }

    // Reads a chart BG per size step on a pretend worker, like the D3D12 renderer: the handle is there at once, a live
    // image at a step serves smaller steps without a read of its own, and a handle draws once its read finished.
    class SteppedRenderer final : public Visual2DRenderSystem
    {
      public:
        bool holdReads{};    // New reads stay pending until FinishReads.
        bool failNextRead{}; // The next new read fails on the worker.
        bool failNextOpen{}; // The next file does not open.
        std::vector<std::uint32_t> reads; // Steps read from the file.
        std::vector<std::uint32_t> loads; // Steps asked for (one handle each).
        std::vector<std::uint64_t> released;
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &path, const ImageFit fit) override
        {
            if (std::exchange(failNextOpen, false))
                return std::string("Missing picture.");
            const std::uint32_t step = ImageFitStep(fit);
            Read read{path, step, ImagePreparation::Ready};
            if (!Covered(path, step))
            {
                reads.push_back(step);
                if (std::exchange(failNextRead, false))
                    read.status = std::string("Broken picture.");
                else if (holdReads)
                    read.status = ImagePreparation::Pending;
            }
            loads.push_back(step);
            live_.emplace(++id_, std::move(read));
            return ImageHandle{id_};
        }
        ImagePreparationStatus ImageStatus(const ImageHandle image) const override
        {
            const auto found = live_.find(image.value);
            return found == live_.end() ? ImagePreparationStatus{std::string("Unknown image.")} : found->second.status;
        }
        // The worker finishes every read under way.
        void FinishReads()
        {
            for (auto &[id, read] : live_)
                if (IsPending(read))
                    read.status = ImagePreparation::Ready;
        }
        // Handles whose read is still under way.
        [[nodiscard]] std::size_t Reading() const
        {
            return static_cast<std::size_t>(
                std::ranges::count_if(live_, [](const auto &entry) { return IsPending(entry.second); }));
        }
        std::optional<Size> GetImageSize(const ImageHandle image) const noexcept override
        {
            return live_.contains(image.value) ? std::optional{Size{1920, 1080}} : std::nullopt;
        }
        void ReleaseImage(const ImageHandle image) noexcept override
        {
            if (live_.erase(image.value) != 0)
                released.push_back(image.value);
        }
        [[nodiscard]] std::size_t LiveHandles() const noexcept { return live_.size(); }
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point, std::uint32_t) override {}
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &, Size, const Float4x4 &) override {}
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t,
                                                                                      std::uint32_t) override
        {
            return {};
        }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override {}

      private:
        struct Read
        {
            std::filesystem::path path;
            std::uint32_t step{};
            ImagePreparationStatus status;
        };
        [[nodiscard]] static bool IsPending(const Read &read)
        {
            return read.status == ImagePreparationStatus{ImagePreparation::Pending};
        }
        [[nodiscard]] bool Covered(const std::filesystem::path &path, const std::uint32_t step) const
        {
            return std::ranges::any_of(live_, [&](const auto &entry) {
                const Read &read = entry.second;
                return read.path == path && read.step >= step && read.status == ImagePreparationStatus{ImagePreparation::Ready};
            });
        }
        std::uint64_t id_{};
        std::map<std::uint64_t, Read> live_;
    };

    // The play Scene's BG is read at song select's fit for the window (one handle, no new read), read again only when
    // the window needs a larger step (the old image stays until the new one is read), and a read under way ends with
    // the Scene. Each holder leases the picture it shows: the Scene's leases end with it, song select's stay.
    void TestPlayBackgroundScreenSteps()
    {
        SteppedRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {640, 360});
        const std::filesystem::path path = L"chart-bg.png";
        const Size small{640, 360};
        // Song select read the BG for this window: the 1024 step, smaller than the 1920x1080 file.
        ImageLease selected = RequireImageLease(visuals, path, ScreenImageFit(small));
        const auto registrations = visuals.ImageCount();
        PlayBackground background(visuals, path);
        background.Initialize(small);
        Check(background.Image().value == 0 && !background.Settled(), "Nothing is shown before the first Update.");
        Check(background.Update() && background.Image().value == selected.Get().value && background.Settled(),
              "The first Update shows the handle song select holds.");
        Check(renderer.loads == std::vector<std::uint32_t>{1024} && renderer.reads == std::vector<std::uint32_t>{1024} &&
                  visuals.ImageCount() == registrations,
              "The play BG adds no read and no registration to song select's.");
        Check(visuals.LeaseCount(selected.Get()) == 2, "The Scene leases song select's picture once more.");
        // The window grows during play: one read at the larger step, the old image shown until it is read.
        renderer.holdReads = true;
        background.SetWindow({1280, 720});
        Check(!background.Update() && !background.Update(), "The larger read is still under way.");
        Check(background.Image().value == selected.Get().value && renderer.Reading() == 1 && renderer.LiveHandles() == 2,
              "The image on screen stays while the larger one is read.");
        renderer.FinishReads();
        renderer.holdReads = false;
        Check(background.Update(), "The larger read replaces the image once it is there.");
        const auto grown = background.Image();
        Check(grown.value != selected.Get().value && renderer.released.empty() && visuals.GetImageSize(selected.Get()),
              "Song select still leases its picture: the Scene's lease ending does not release it.");
        Check(renderer.reads == std::vector<std::uint32_t>{1024, 2048} && renderer.loads.size() == 2 &&
                  visuals.ImageCount() == registrations + 1,
              "One read and one registration of the Scene's own for the larger step.");
        // A smaller window keeps the read.
        background.SetWindow(small);
        for (int frame = 0; frame < 10; ++frame)
            Check(!background.Update(), "A smaller window does not read again.");
        Check(renderer.loads.size() == 2 && background.Image().value == grown.value, "A smaller window keeps the image.");
        // Resizing back and forth: each larger step once, the Scene's older reads released, no read left under way.
        const std::array<Size, 4> windows{Size{2560, 1440}, small, Size{7680, 4320}, Size{1280, 720}};
        for (int round = 0; round < 200; ++round)
        {
            background.SetWindow(windows[static_cast<std::size_t>(round) % windows.size()]);
            static_cast<void>(background.Update());
        }
        Check(renderer.reads == std::vector<std::uint32_t>{1024, 2048, 4096, 8192} && renderer.loads.size() == 4,
              "Repeated resizes read each larger step once.");
        Check(renderer.LiveHandles() == 2 && visuals.ImageCount() == registrations + 1 && renderer.Reading() == 0,
              "Repeated resizes keep song select's handle and one of the Scene's, and no read under way.");
        // A larger read that fails on the worker keeps the image and warns nothing; its handle is released.
        const auto current = background.Image();
        renderer.failNextRead = true;
        background.SetWindow({15360, 8640});
        Check(!background.Update() && background.Image().value == current.value && !background.Warning(),
              "A failed larger read keeps the image shown, without a warning.");
        Check(renderer.LiveHandles() == 2 && visuals.ImageCount() == registrations + 1,
              "A failed larger read leaves no handle of its own.");
        // The Scene ends while a larger read is under way: the read ends with it and its own handle is released.
        renderer.holdReads = true;
        background.SetWindow({30720, 17280});
        Check(!background.Update() && renderer.Reading() == 1, "A larger read is under way as the Scene ends.");
        background.Reset();
        renderer.holdReads = false;
        Check(renderer.Reading() == 0 && renderer.LiveHandles() == 1,
              "The Scene's end ends its read and releases its own handle.");
        Check(visuals.GetImageSize(selected.Get()) && visuals.ImageCount() == registrations,
              "The Scene's end keeps song select's handle.");
        // Re-entry (and Retry, which keeps the Scene) for song select's window borrow its handle again.
        const auto loadsBefore = renderer.loads.size();
        PlayBackground reentered(visuals, path);
        reentered.Initialize(small);
        Check(reentered.Update() && reentered.Image().value == selected.Get().value &&
                  renderer.loads.size() == loadsBefore,
              "A re-entered play Scene shows song select's handle without a read.");
        reentered.Reset();
        Check(visuals.GetImageSize(selected.Get()) && renderer.LiveHandles() == 1,
              "Song select's lease outlives the Scene's.");
        // (b) Song select read at a larger window that then shrank (no new read); the Scene registers a smaller step
        // that shares song select's picture, and releases it at its end.
        selected.Reset(); // Song select's recent list lets it go.
        ImageLease large = RequireImageLease(visuals, path, ScreenImageFit({2560, 1440}));
        const auto readsBefore = renderer.reads.size();
        PlayBackground afterShrink(visuals, path);
        afterShrink.Initialize(small);
        Check(afterShrink.Update() && afterShrink.Image().value != large.Get().value, "The Scene leases the smaller step.");
        Check(renderer.reads.size() == readsBefore, "The smaller step is served by song select's larger picture.");
        afterShrink.Reset();
        large.Reset();
        Check(renderer.LiveHandles() == 0, "After the Scene and song select release theirs, no handle is left (b).");
        // (c) The window grows during play and shrinks before song select comes back, which then registers the
        // smaller step again: the Scene's larger handle left with the Scene.
        ImageLease first = RequireImageLease(visuals, path, ScreenImageFit(small));
        PlayBackground grownPlay(visuals, path);
        grownPlay.Initialize(small);
        Check(grownPlay.Update() && grownPlay.Image().value == first.Get().value, "The Scene shares song select's picture.");
        grownPlay.SetWindow({2560, 1440});
        Check(grownPlay.Update() && grownPlay.Image().value != first.Get().value, "A grow reads the larger step.");
        grownPlay.SetWindow(small);
        Check(!grownPlay.Update(), "A shrink keeps the read.");
        grownPlay.Reset();
        ImageLease back = RequireImageLease(visuals, path, ScreenImageFit(small));
        Check(back.Get().value == first.Get().value && renderer.LiveHandles() == 1,
              "Song select comes back to its own picture.");
        first.Reset();
        back.Reset();
        Check(renderer.LiveHandles() == 0 && renderer.Reading() == 0,
              "After the Scene and song select release theirs, no handle is left (c).");
        // A BG that cannot be read warns once its read settles; the loading bar counts it either way. The file may
        // fail to open, or open and then fail on the worker.
        for (const bool opens : {false, true})
        {
            (opens ? renderer.failNextRead : renderer.failNextOpen) = true;
            PlayBackground broken(visuals, L"broken-bg.png");
            broken.Initialize(small);
            Check(broken.Progress().ready == 0 && broken.Progress().total == 1, "A BG still reading counts as not ready.");
            Check(!broken.Update() && broken.Settled(), "A BG that cannot be read settles.");
            Check(broken.Warning() && broken.Image().value == 0, "A BG that cannot be read warns and shows nothing.");
            Check(broken.Progress().ready == 1, "A settled BG counts as ready on the loading bar.");
            Check(renderer.LiveHandles() == 0 && !broken.Update(), "A BG that cannot be read holds no handle and is not read again.");
        }
        // A cold BG (nobody holds it) shows only once its read finished, and counts on the loading bar from then.
        renderer.holdReads = true;
        PlayBackground cold(visuals, path);
        cold.Initialize(small);
        Check(!cold.Update() && !cold.Settled(), "A BG being read is not settled.");
        Check(cold.Image().value == 0 && cold.Progress().ready == 0, "A BG being read is not shown and not counted.");
        renderer.FinishReads();
        renderer.holdReads = false;
        Check(cold.Update() && cold.Settled(), "A BG settles once it is read.");
        Check(cold.Image().value != 0 && cold.Progress().ready == 1, "A BG shows and counts once it is read.");
        Check(!cold.Update(), "A shown BG does not change again.");
        cold.Reset();
        Check(renderer.LiveHandles() == 0, "The cold BG's handle leaves with it.");
    }
} // namespace

int main()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        TestGuideAndOverlays();
        TestGameplayProgress();
        TestKeyPressFlashes();
        TestHpGauge();
        TestFailView();
        TestStatisticsHud();
        TestSlowNotesDoNotExpandAllVisuals();
        TestMeasureLinesShareNoteMotion();
        TestManyMeasureLines();
        TestOverallSpeedSpacing();
        TestOverallSpeedStress();
        TestLastHitHeads();
        TestLastHitStress();
#ifdef _DEBUG
        TestHpAskedEveryFrame();
#endif
        TestCountOnlyHeadsAndCounters();
        TestDengDengWrongOrderFeedback();
        TestScreenErrorLine();
        TestHighlightJudgementCircle();
        TestPresenterEventPriority();
        TestRollCompletionAndProcessedTicks();
        TestEarlyEndedRollStaysVisible();
        TestPlayBackgroundScreenSteps();
        std::puts("Gameplay progress and judgement guide/marker/overlay tests passed.");
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    catch (...)
    {
        std::fputs("Unknown judgement test failure.\n", stderr);
        return 1;
    }
}
