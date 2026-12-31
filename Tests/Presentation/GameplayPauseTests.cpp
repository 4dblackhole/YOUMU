#include "../ChartFixtures.h"
#include "../CommandChecks.h"
#include "../RecordStoreResults.h"
#include "../TestFailureReporting.h"
#include "AudioResults.h"
#include "CanvasQueries.h"
#include "DrawPacketQueries.h"
#include "EngineWindow.h"
#include "GameFlow/AutoPlayLaunch.h"
#include "GameFlow/GameplaySessionController.h"
#include "GameFlow/ReplayLaunch.h"
#include "GameFlow/Submodules/ReplayInputSource.h"
#include "GameFlow/YOUMUSceneIds.h"
#include "GameScene/RhythmTestScene/RhythmTestScene.h"
#include "GameScene/RhythmTestScene/Submodules/GameplayLoadingSettings.h"
#include "GameScene/RhythmTestScene/Submodules/GameplayPauseMenu.h"
#include "GameScene/RhythmTestScene/Submodules/GameplaySkipButton.h"
#include "GameScene/RhythmTestScene/Submodules/LoadingStartWait.h"
#include "GameScene/RhythmTestScene/Submodules/PlayPresentation.h"
#include "Mode/Submodules/SessionHpGauge.h"
#include "Note/Submodules/RuleBasedNote.h"
#include "Note/Submodules/TapInputRule.h"
#include "Parsing/LoadCancellation.h"
#include "Presentation/BackgroundLayout.h"
#include "Records/RecordReplayCheck.h"
#include "ScopedTestFolder.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "Taiko/TaikoMode.h"
#include "TestAssets.h"
#include "TestAudioBackends.h"
#include "YOUMUAssets.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <variant>

using namespace PhantomCore;

namespace PhantomCore
{
struct InputStateTestAccess
{
    static void Begin(InputState &input) { input.BeginUpdate(); }
    static void Press(InputState &input, std::uint16_t key, std::int64_t ticks) { input.SetKey(key, true, ticks); }
    static void Release(InputState &input, std::uint16_t key, std::int64_t ticks) { input.SetKey(key, false, ticks); }
    static void Pointer(InputState &input, float x, float y) { input.SetMousePosition(static_cast<std::int32_t>(x), static_cast<std::int32_t>(y), true); }
    static void Button(InputState &input, bool down) { input.SetMouseButton(MouseButton::Left, down, 1); }
    static void Move(InputState &input, std::int32_t x, std::int32_t y) { input.AddMouseDelta(x, y, 1); }
    static void Wheel(InputState &input, float delta) { input.AddMouseWheel(delta, 1); }
};
} // namespace PhantomCore


namespace
{
    [[nodiscard]] auto ResumeLeadIn(const std::optional<GameplayPauseCommand::Any> &command)
    {
        return std::get<GameplayPauseCommand::Resume>(command.value()).leadIn.count();
    }

    void Check(bool value, const char *message)
    {
        if (!value)
        {
            std::fprintf(stderr, "CHECK FAILED: %s\n", message);
            throw std::runtime_error(message);
        }
    }
    class NullRenderer final : public Visual2DRenderSystem
    {
      public:
        // Sized: every image loads with a handle of its own and reports this pixel size.
        std::optional<Size> imageSize;
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &, ImageFit) override
        {
            return imageSize ? ImageHandle{++loadedImages_} : ImageHandle{};
        }
        std::optional<Size> GetImageSize(ImageHandle) const noexcept override
        {
            return imageSize;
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
        std::uint64_t loadedImages_{};
    };
    const Visual2DNode *Find(const Visual2DNode &node, std::string_view name)
    {
        if (node.Name() == name)
            return &node;
        for (const auto &child : node.Children())
            if (const auto *found = Find(*child, name))
                return found;
        return nullptr;
    }
    // Whether the renderer has read every image the sprites under node draw (a leased image draws nothing before).
    [[nodiscard]] bool EveryImageRead(const Visual2DNode &node, const Visual2DRenderSystem &rendering)
    {
        const auto *const sprite = node.GetComponent<SpriteVisualComponent>();
        const ImageHandle image = sprite != nullptr ? sprite->Style().normalImage : ImageHandle{};
        if (image.value != 0 && rendering.ImageStatus(image) != ImagePreparationStatus{ImagePreparation::Ready})
            return false;
        return std::ranges::all_of(node.Children(),
                                   [&rendering](const auto &child) { return EveryImageRead(*child, rendering); });
    }
    // A PNG's pixel size from its header.
    [[nodiscard]] Size PngSize(const std::filesystem::path &path)
    {
        std::ifstream file(path, std::ios::binary);
        std::array<unsigned char, 24> header{};
        file.read(reinterpret_cast<char *>(header.data()), header.size());
        Check(file.gcount() == 24, "A skin image must be a PNG.");
        const auto word = [&header](std::size_t at) {
            return static_cast<float>((header[at] << 24) | (header[at + 1] << 16) | (header[at + 2] << 8) | header[at + 3]);
        };
        return {word(16), word(20)};
    }
    // Each row has its name image, and the shipped Default Skin images fit the layout at their 1080p size (x 2/3): the
    // row and stepper art is as wide as the layout and every name ends before its row's stepper.
    void CheckPauseRowImages(const Visual2DCanvas &canvas, const SkinSetSelection &skin)
    {
        for (std::size_t row = 0; row < 4; ++row)
        {
            const auto *frame = Find(canvas.Root(), "Pause.Row." + std::to_string(row));
            Check(frame && Find(*frame, "Pause.Name"), "Every pause row draws its name image.");
        }
        const auto logical = [&skin](const char *key) {
            const auto size = PngSize(skin.Image("InGame", key));
            return Size{size.width * 2 / 3, size.height * 2 / 3};
        };
        const auto *resume = Find(canvas.Root(), "Pause.Row.0");
        const auto *selector = resume ? Find(*resume, "Pause.Selector") : nullptr;
        if (!selector)
            throw std::runtime_error("Resume has its stepper.");
        const float stepperLeft = selector->BoundsInCanvas().x - resume->BoundsInCanvas().x;
        Check(std::abs(logical("Pause.Row").width - 306) < .5F && std::abs(logical("Pause.Stepper").width - 136) < .5F &&
                  std::abs(selector->NodeSize().width - 136) < .001F,
              "The row and stepper art match the 306-wide row and the 136-wide stepper.");
        for (const auto *key : {"Pause.Resume", "Pause.Rewind", "Pause.Retry", "Pause.Retire", "Pause.Resume.Selected",
                                "Pause.Rewind.Selected", "Pause.Retry.Selected", "Pause.Retire.Selected"})
        {
            const auto name = logical(key);
            Check(name.height <= 52 && 22 + name.width + 8 <= stepperLeft, "Every name image ends before its row's stepper.");
        }
    }
    // The SKIP button shows only while available, at the right under the lane at the image's 1080p size, and a left
    // press on it (not beside it) reports the skip. It hides as soon as SKIP is no longer possible.
    void TestSkipButton()
    {
        NullRenderer renderer;
        renderer.imageSize = Size{302, 81};
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        GameplaySkipButton button(visuals, skin);
        InputState input;
        Check(!button.Update(input, false, 1280, 720).pressed && !button.Visible() && visuals.CanvasCount() == 0,
              "No SKIP button (or Canvas) while SKIP is not possible.");
        Check(!button.Update(input, true, 1280, 720).pressed && button.Visible(), "The SKIP button shows while SKIP is possible.");
        auto *canvas = visuals.FindCanvas(1);
        const auto *node = canvas ? Find(canvas->Root(), "Gameplay.Skip") : nullptr;
        if (!node)
            throw std::runtime_error("SKIP button missing.");
        const auto bounds = node->BoundsInCanvas();
        // Canvas positions are from the screen's centre with +Y up.
        Check(std::abs(bounds.width - 302.0F * 2 / 3) < .01F && std::abs(bounds.height - 54) < .01F,
              "SKIP is the image at its 1080p size.");
        Check(std::abs(bounds.x + bounds.width - (640 - 41.5F)) < .01F && std::abs(bounds.y + bounds.height - 8) < .01F,
              "SKIP's top is 352 down and its right edge 41.5 in from the right.");
        const auto pressAt = [&](float x, float y)
        {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Pointer(input, x, y);
            InputStateTestAccess::Button(input, true);
            const bool pressed = button.Update(input, true, 1280, 720).pressed;
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Button(input, false);
            static_cast<void>(button.Update(input, true, 1280, 720));
            return pressed;
        };
        // The window's origin is its top-left with +Y down.
        const float centreX = 640 + bounds.x + bounds.width / 2, centreY = 360 - (bounds.y + bounds.height / 2);
        Check(!pressAt(640 + bounds.x - 10, centreY), "A press beside the button does not skip.");
        Check(pressAt(centreX, centreY), "A left press on the button skips.");
        // A hold: the button counts as held from a press on it until the pointer lets go or leaves.
        const auto pointerAt = [&](const float x, const float y, const bool down)
        {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Pointer(input, x, y);
            InputStateTestAccess::Button(input, down);
            return button.Update(input, true, 1280, 720);
        };
        static_cast<void>(pointerAt(centreX, centreY, false));
        const auto down = pointerAt(centreX, centreY, true);
        const auto still = pointerAt(centreX + 5, centreY, true);
        Check(down.pressed && down.held, "A press on the button holds it.");
        Check(!still.pressed && still.held, "The button stays held while the left button stays down on it.");
        const auto left = pointerAt(640 + bounds.x - 10, centreY, true), back = pointerAt(centreX, centreY, true);
        Check(!left.held && !back.held, "Leaving the button ends the hold, and coming back does not start one.");
        static_cast<void>(pointerAt(centreX, centreY, false));
        Check(pointerAt(centreX, centreY, true).held && !pointerAt(centreX, centreY, false).held,
              "Letting the left button go ends the hold.");
        const auto *fill = Find(canvas->Root(), "Gameplay.Skip.Hold");
        if (!fill)
            throw std::runtime_error("SKIP hold fill missing.");
        Check(!fill->IsVisible() && node->Transform().Scale().x == 1.0F, "Without a hold the button is as it is.");
        button.ShowHold(0.5);
        const auto half = fill->ClipRect();
        if (!half)
            throw std::runtime_error("The SKIP hold fill must be cut to the hold.");
        Check(fill->IsVisible(), "A hold shows the fill.");
        Check(half->x == 0.0F && std::abs(half->width - bounds.width / 2) < .01F &&
                  std::abs(half->height - bounds.height) < .01F,
              "Half a hold fills the left half of the button.");
        const float halfScale = node->Transform().Scale().x;
        Check(halfScale > 1.0F && halfScale < 1.0F + GameplaySkipButton::HoldGrowth &&
                  node->Transform().Scale().y == halfScale,
              "A hold grows the button slightly.");
        const auto grown = node->BoundsInCanvas();
        Check(std::abs(grown.x + grown.width / 2 - (bounds.x + bounds.width / 2)) < .01F &&
                  std::abs(grown.y + grown.height / 2 - (bounds.y + bounds.height / 2)) < .01F,
              "The button grows about its centre.");
        button.ShowHold(1.0);
        Check(std::abs(fill->ClipRect().value_or(Rect{}).width - bounds.width) < .01F &&
                  std::abs(node->Transform().Scale().x - (1.0F + GameplaySkipButton::HoldGrowth)) < .0001F,
              "A full hold fills the whole button at its largest.");
        // The fill is the button's image drawn in two colours, so it keeps the button's shape and its label.
        const auto *sprite = fill->GetComponent<SpriteVisualComponent>();
        if (sprite == nullptr || !sprite->Duotone())
            throw std::runtime_error("The SKIP hold fill must be the button's image in two colours.");
        const ImageDuotone &colours = *sprite->Duotone();
        Check(colours.dark.red == GameplaySkipButton::HoldFill.dark.red &&
                  colours.light.blue == GameplaySkipButton::HoldFill.light.blue,
              "The fill is the hold's two colours.");
        Check(colours.darkLevel < colours.lightLevel && colours.opaqueAlpha < 1.0F,
              "The fill tells dark from light between two levels and is solid on a translucent strip.");
        button.ShowHold(0.0);
        Check(!fill->IsVisible() && node->Transform().Scale().x == 1.0F, "An ended hold shows the button as it was.");
        Check(!button.Update(input, false, 1280, 720).pressed && !button.Visible(), "The button hides once SKIP is gone.");
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Pointer(input, centreX, centreY);
        InputStateTestAccess::Button(input, true);
        Check(!button.Update(input, false, 1280, 720).pressed, "A press while SKIP is not possible does nothing.");
        button.Shutdown();
        Check(visuals.CanvasCount() == 0, "The SKIP Canvas is owned and released.");
    }
    // The rests SKIP may leave (PAUSE-01.12), from note times alone: the 4.5 s boundary, Accelerate, a long note's
    // tail, lanes that overlap, the end of the chart, several rests and the lookup's open ends.
    // The drift log on its own: the difference of every update goes in, the line to write comes out.
    void TestAudioDriftLog()
    {
        using std::chrono::microseconds;
        using std::chrono::milliseconds;
        constexpr microseconds Frame{1'000};
        const RhythmTime chart{83'214'000};
        // Longer than the hold, and too short for it.
        constexpr microseconds Stays = 2 * AudioDriftLog::Hold, Passes = AudioDriftLog::Hold - 2 * Frame;
        AudioDriftLog log;
        microseconds clock{5'000'000};
        // Gives the same difference for `duration`, an update every millisecond, and collects the lines.
        const auto hold = [&](const microseconds ahead, const microseconds duration) {
            std::vector<std::string> lines;
            for (microseconds passed{}; passed <= duration; passed += Frame, clock += Frame)
                if (auto line = log.Observe(ahead, chart, clock))
                    lines.push_back(std::move(*line));
            return lines;
        };
        // A drift is 10 ms that stays 2.5 s, longer than the two seconds the engine smooths its clock over.
        static_assert(AudioDriftLog::Step == milliseconds{10} && AudioDriftLog::Hold == milliseconds{2'500});
        static_assert(AudioDriftLog::MaxLines == 8);
        Check(hold(microseconds{-9'999}, Stays).empty() && hold(microseconds{9'999}, Stays).empty(),
              "A difference under 10 ms is not a drift, however long it stays.");
        // One update that is off, and a spell shorter than the hold, with the clock back in place after each.
        Check(hold(milliseconds{-50}, microseconds{0}).empty() && hold(milliseconds{0}, milliseconds{10}).empty(),
              "One clock read that is off writes nothing.");
        Check(hold(milliseconds{-50}, Passes).empty() && hold(milliseconds{0}, milliseconds{10}).empty(),
              "A difference that goes away before the hold writes nothing.");
        // What the smoothed clock does after a late wake: most of a wake off for two seconds, then back.
        Check(hold(microseconds{-10'400}, milliseconds{2'000}).empty() && hold(microseconds{-1'300}, Stays).empty(),
              "A clock that is 10 ms off for the two seconds the engine smooths over writes nothing.");
        // The mixer fell 155 ms behind (the process stood still) and stays there.
        Check(hold(milliseconds{-155}, Passes).empty(), "Nothing is written before the hold is over.");
        auto lines = hold(milliseconds{-155}, Stays);
        Check(lines.size() == 1 &&
                  lines.front() == "audio drift: music and scheduled sounds are 155.0 ms behind chart time at 83.214 s",
              "A drift that stays is written once, with how far and where in the chart.");
        Check(hold(microseconds{-164'999}, Stays).empty() && hold(microseconds{-145'001}, Stays).empty(),
              "Staying within 10 ms of what was written writes nothing more.");
        // It falls behind again, comes back, then runs ahead.
        lines = hold(milliseconds{-310}, Stays);
        Check(lines.size() == 1 && lines.front().find("310.0 ms behind") != std::string::npos, "A second step is a second line.");
        lines = hold(milliseconds{-3}, Stays);
        Check(lines.size() == 1 && lines.front().find("3.0 ms behind") != std::string::npos, "Coming back is written too.");
        lines = hold(microseconds{12'500}, Stays);
        Check(lines.size() == 1 && lines.front().find("12.5 ms ahead of chart time") != std::string::npos,
              "Sound ahead of the chart is told as ahead.");
        // A clock that keeps wandering: the lines stop at the limit, and the last one says so.
        std::size_t written = 4;
        std::string last;
        for (int step = 1; step <= 100; ++step)
            for (auto &line : hold(milliseconds{step % 2 == 0 ? 0 : 40}, Stays))
            {
                ++written;
                last = std::move(line);
            }
        Check(written == static_cast<std::size_t>(AudioDriftLog::MaxLines) &&
                  last.ends_with("; later drift of this run of the clock is not written"),
              "A drift that keeps changing stops at the line limit and says that it stops.");
        // The clocks are tied anew (Resume, Rewind): the count and the difference start over.
        log.Reset();
        Check(hold(milliseconds{-3}, Stays).empty(), "After a new start a small difference writes nothing.");
        lines = hold(milliseconds{-20}, Stays);
        Check(lines.size() == 1 && !lines.front().ends_with("not written"), "After a new start a drift is written again.");
        // Stress: ten million updates of a difference that flips every update never stays for the hold.
        log.Reset();
        std::size_t flipping{};
        for (int update = 0; update < 10'000'000; ++update, clock += Frame)
            flipping += log.Observe(milliseconds{update % 2 == 0 ? 60 : 0}, chart, clock).has_value() ? 1 : 0;
        Check(flipping == 0, "A difference that flips every update is clock noise, not a drift.");
        std::puts("The audio drift log writes a drift that stays, once per 10 ms step, up to its limit (10,000,000 flipping updates).");
    }

    void TestSkipSpans()
    {
        constexpr auto us = [](const std::int64_t value) { return RhythmTime{value}; };
        // A tap at `time` whose judgement ends 100 ms later.
        constexpr auto tap = [](const std::int64_t time) { return SkipNote{RhythmTime{time}, RhythmTime{time + 100'000}}; };
        Check(SkipSpans::HoldTime == std::chrono::milliseconds{500} && SkipSpans::LeadIn == RhythmDuration{2'000'000} &&
                  SkipSpans::MinimumGain == RhythmDuration{2'000'000},
              "A rest is left by a 0.5 s hold, 2 s before the next note, when that saves more than 2 s.");
        Check(SkipSpans(std::vector<SkipNote>{}, 1.0).All().empty() && SkipSpans({tap(0)}, 1.0).All().empty(),
              "No notes or one early note leave nothing to skip.");
        {
            // From the end of the first note's judgement (0.1 s): 4.5 s exactly is not enough, one microsecond more is.
            const SkipSpans exact({tap(0), tap(4'600'000)}, 1.0), over({tap(0), tap(4'600'001)}, 1.0);
            Check(exact.MinimumRest() == RhythmDuration{4'500'000} && exact.All().empty(),
                  "A rest of exactly 4.5 s offers no skip.");
            Check(over.All().size() == 1 && over.All()[0].held, "A rest longer than 4.5 s can be left by a hold.");
            Check(over.All()[0].begin == us(100'000) && over.All()[0].target == us(2'600'001),
                  "A rest is left from the end of the last judgement to 2 s before the next note.");
            Check(over.At(us(100'000)) == nullptr && over.At(us(100'001)) == &over.All()[0],
                  "The clock is inside a rest after its start.");
            Check(over.At(us(2'600'000)) == &over.All()[0] && over.At(us(2'600'001)) == nullptr,
                  "The clock is inside a rest before its target.");
        }
        {
            // The hold takes Accelerate times 0.5 s of the chart: 5 s at 2.0 and 4.25 s at 0.5.
            const SkipSpans fastExact({tap(0), tap(5'100'000)}, 2.0), fastOver({tap(0), tap(5'100'001)}, 2.0);
            const SkipSpans slowExact({tap(0), tap(4'350'000)}, 0.5), slowOver({tap(0), tap(4'350'001)}, 0.5);
            Check(fastExact.Hold() == RhythmDuration{1'000'000} && fastExact.All().empty() && fastOver.All().size() == 1,
                  "With Accelerate 2.0 a rest must be longer than 5 s of the chart.");
            Check(slowExact.Hold() == RhythmDuration{250'000} && slowExact.All().empty() && slowOver.All().size() == 1,
                  "With Accelerate 0.5 a rest must be longer than 4.25 s of the chart.");
            Check(fastOver.All()[0].target == us(3'100'001) && slowOver.All()[0].target == us(2'350'001),
                  "The target is 2 s of the chart before the next note at any Accelerate.");
        }
        {
            // A long note from 0 s to 3 s: the rest starts at its tail, so a note 7 s in is not far enough.
            const SkipNote longNote{us(0), us(3'000'000)};
            Check(SkipSpans({longNote, tap(7'000'000)}, 1.0).All().empty(),
                  "A rest is measured from a long note's tail, not its head.");
            const SkipSpans after({longNote, tap(7'500'001)}, 1.0);
            Check(after.All().size() == 1 && after.All()[0].begin == us(3'000'000),
                  "A rest after a long note starts when its tail is judged.");
        }
        {
            // Two lanes, given lane by lane: a long note in the second lane runs over the first lane's taps, and the
            // rest starts when the later of the two lanes is done.
            const SkipSpans lanes({tap(0), tap(1'000'000), tap(12'000'000), {us(500'000), us(6'000'000)}}, 1.0);
            Check(lanes.All().size() == 1 && lanes.All()[0].begin == us(6'000'000) &&
                      lanes.All()[0].target == us(10'000'000),
                  "With several lanes a rest starts at the latest end of judgement among them.");
            // A note of the other lane inside the first lane's gap leaves two short rests: nothing to skip.
            Check(SkipSpans({tap(0), tap(8'000'000), tap(4'000'000)}, 1.0).All().empty(),
                  "A note in another lane breaks the rest.");
        }
        {
            // An intro and two rests in one chart; nothing after the last note.
            const SkipSpans song({tap(3'000'000), tap(9'000'000), tap(10'000'000), tap(20'000'000)}, 1.0);
            const auto spans = song.All();
            Check(spans.size() == 3, "A chart has its intro and every long rest.");
            Check(!spans[0].held && spans[0].target == us(1'000'000), "The intro comes first and takes one press.");
            Check(spans[1].held && spans[1].target == us(7'000'000), "The first rest follows, by a hold.");
            Check(spans[2].held && spans[2].target == us(18'000'000), "The second rest is last, by a hold.");
            Check(song.At(us(-2'000'000)) == &spans[0] && song.At(us(1'000'000)) == nullptr,
                  "The intro holds the clock until its target.");
            Check(song.At(us(5'000'000)) == &spans[1] && song.At(us(9'500'000)) == nullptr,
                  "The first rest holds the clock; the notes after it do not.");
            Check(song.At(us(12'000'000)) == &spans[2] && song.At(us(25'000'000)) == nullptr,
                  "The second rest holds the clock, and nothing does after the last note.");
            Check(SkipSpans({tap(2'999'999), tap(5'000'000)}, 1.0).All().empty(),
                  "A first note before 3 s has no intro to skip.");
        }
        {
            // The spans of a real session: a Buzz from 2 s to 3.5 s, then a note at 12 s.
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.notes.push_back({.position = {1, {}},
                                     .keyType = static_cast<int>(TaikoNoteType::Buzz),
                                     .actionType = static_cast<int>(TaikoPatternAction::LongNoteStart),
                                     .extraData = {"Action=Don", "TickDivision=8"}});
            pattern.notes.push_back({.position = {1, {3, 4}},
                                     .keyType = static_cast<int>(TaikoNoteType::Buzz),
                                     .actionType = static_cast<int>(TaikoPatternAction::LongNoteEnd)});
            pattern.notes.push_back({.position = {6, {}}, .keyType = 1});
            for (std::size_t i = 0; i < pattern.notes.size(); ++i)
                pattern.notes[i].sourceOrder = i;
            const auto loaded = TaikoMode(PlaySessionOptions{}).CreateSession(pattern);
            Check(loaded.Succeeded(), "The long note fixture must load.");
            const SkipSpans session(*loaded.session, 1.0);
            Check(session.All().size() == 1 && session.All()[0].target == us(10'000'000),
                  "A session with a long note and a far note has one rest.");
            Check(session.All()[0].begin >= us(3'500'000) && session.All()[0].begin < us(4'000'000),
                  "A session's rest starts at the end of its long note's judgement.");
        }
    }
    void TestMenu()
    {
        NullRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        GameplayPauseMenu menu(visuals, texts, skin, fonts);
        menu.Show(1280, 720, false, 12);
        Check(!menu.HandleKey(VK_RETURN), "Preparation must block Resume.");
        menu.Show(1280, 720, true, 12);
        for (int i = 0; i < 20; ++i)
            static_cast<void>(menu.HandleKey(VK_RIGHT));
        auto choice = menu.HandleKey(VK_RETURN);
        Check(Asks<GameplayPauseCommand::Resume>(choice) && ResumeLeadIn(choice) == 3'000'000,
              "Resume must cap at three seconds.");
        for (int i = 0; i < 20; ++i)
            static_cast<void>(menu.HandleKey(VK_LEFT));
        Check(ResumeLeadIn(menu.HandleKey(VK_RETURN)) == 0, "Resume can be set down to zero seconds.");
        // The choice belongs to the menu: hiding and showing it again keeps 0 seconds selected.
        menu.Hide();
        menu.Show(1280, 720, true, 12);
        Check(ResumeLeadIn(menu.HandleKey(VK_RETURN)) == 0,
              "A zero-second Resume stays selected when the menu reopens.");
        static_cast<void>(menu.HandleKey(VK_RIGHT));
        Check(ResumeLeadIn(menu.HandleKey(VK_RETURN)) == 500'000, "Resume steps up from zero by half a second.");
        static_cast<void>(menu.HandleKey(VK_DOWN));
        for (int i = 0; i < 20; ++i)
            static_cast<void>(menu.HandleKey(VK_LEFT));
        const auto rewind = menu.HandleKey(VK_RETURN);
        Check(Asks<GameplayPauseCommand::Rewind>(rewind) && std::get<GameplayPauseCommand::Rewind>(*rewind).measures == 1,
              "Rewind must use measure counts with a minimum of one.");
        Check(std::get<GameplayPauseCommand::Rewind>(*rewind).leadIn == RhythmDuration{500'000},
              "Rewind carries the value the Resume row shows.");
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas)
            throw std::runtime_error("Pause Canvas missing.");
        const auto *firstRow = Find(canvas->Root(), "Pause.Row.0");
        const auto *secondRow = Find(canvas->Root(), "Pause.Row.1");
        if (!firstRow || !secondRow)
            throw std::runtime_error("The Penpot action rows must exist.");
        const auto firstBounds = firstRow->BoundsInCanvas(), secondBounds = secondRow->BoundsInCanvas();
        Check(std::abs(firstBounds.width - 306) < .001F && std::abs(firstBounds.height - 52) < .001F &&
                  std::abs(firstBounds.y - secondBounds.y - 62) < .001F,
              "Pause rows are 306x52 (the 293 card and its slant) with 10 between Resume and Rewind.");
        const auto *panelNode = Find(canvas->Root(), "Pause.Panel");
        Check(panelNode && std::abs(panelNode->NodeSize().width - 293) < .001F, "The pause card is 293 wide (2/3 of 440).");
        CheckPauseRowImages(*canvas, skin);
        const auto *title = Find(canvas->Root(), "Pause.Title");
        const auto *preparing = Find(canvas->Root(), "Pause.Preparing");
        Check(title && title->GetComponent<TextVisualComponent>()->Text() == L"PAUSED" && preparing,
              "The PAUSED title sits above the rows and the preparing band hides once Resume is available.");
        Check(!preparing->IsVisible() && title->BoundsInCanvas().y >= firstBounds.y + firstBounds.height,
              "The PAUSED title sits above the rows and the preparing band hides once Resume is available.");
        const auto clickSelector = [&](std::string_view name)
        {
            const auto *button = Find(canvas->Root(), name);
            if (!button)
                throw std::runtime_error("Selector button must exist.");
            const auto bounds = button->BoundsInCanvas();
            PointerInput pointer;
            pointer.available = true;
            pointer.position = {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
            pointer.leftButtonDown = pointer.leftButtonPressed = true;
            Visual2DInputRouter clicks;
            clicks.Process(*canvas, pointer);
            menu.Show(1280, 720, true, 12);
            pointer.leftButtonDown = pointer.leftButtonPressed = false;
            pointer.leftButtonReleased = true;
            clicks.Process(*canvas, pointer);
            clicks.Reset(*canvas);
            return menu.Update({});
        };
        auto adjusted = clickSelector("Pause.0.Next");
        Check(!adjusted && menu.Choice().leadIn.count() == 1'000'000,
              "A Resume selector click must adjust the value without resuming the game.");
        adjusted = clickSelector("Pause.1.Next");
        Check(!adjusted && menu.Choice().measures == 2,
              "A Rewind selector click must adjust the value without rewinding the game.");
        adjusted = clickSelector("Pause.1.Previous");
        Check(!adjusted && menu.Choice().measures == 1,
              "The previous selector must apply the same lower bound as keyboard adjustment.");
        const auto *retire = Find(canvas->Root(), "Pause.3");
        if (!retire)
            throw std::runtime_error("Retire row missing.");
        const auto b = retire->BoundsInCanvas();
        PointerInput p;
        p.available = true;
        p.position = {b.x + b.width / 2, b.y + b.height / 2};
        Visual2DInputRouter router;
        p.leftButtonDown = p.leftButtonPressed = true;
        router.Process(*canvas, p);
        p.leftButtonDown = p.leftButtonPressed = false;
        p.leftButtonReleased = true;
        router.Process(*canvas, p);
        router.Reset(*canvas);
        InputState input;
        Check(Asks<GameplayPauseCommand::Retire>(menu.Update(input)),
              "Mouse Retire must emit the same action as keyboard focus.");
        for (const int row : {0, 2})
        {
            const auto *button = Find(canvas->Root(), "Pause." + std::to_string(row));
            if (!button)
                throw std::runtime_error("Pause action hit target must exist.");
            const auto bounds = button->BoundsInCanvas();
            p = {};
            p.available = true;
            p.position = {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
            p.leftButtonDown = p.leftButtonPressed = true;
            router.Process(*canvas, p);
            // Repeated Show while held must preserve the click capture.
            menu.Show(1280, 720, true, 12);
            p.leftButtonDown = p.leftButtonPressed = false;
            p.leftButtonReleased = true;
            router.Process(*canvas, p);
            const auto released = menu.Update(input);
            Check(row == 0 ? Asks<GameplayPauseCommand::Resume>(released) : Asks<GameplayPauseCommand::Retry>(released),
                  "A button release must immediately emit its action.");
            router.Reset(*canvas);
        }
        texts.SetLanguage(Language::English);
        static_cast<void>(menu.Update(input));
        // The rows' names are images: the only texts are the title and the two values, without descriptions.
        const auto packets = canvas->BuildDrawList();
        const auto drawnTexts = std::ranges::count_if(
            packets, [](const auto &packet) { return PacketText(packet) != nullptr && !PacketText(packet)->value.empty(); });
        Check(drawnTexts == 3 && std::ranges::none_of(packets, [](const auto &packet) {
                  return PacketText(packet) && (PacketText(packet)->value == L"Resume" || PacketText(packet)->value == L"Start over");
              }),
              "The pause menu draws no row names or descriptions as text.");
        menu.Show(1280, 720, false, 12);
        const auto *waiting = Find(canvas->Root(), "Pause.Preparing");
        Check(waiting && waiting->IsVisible() && !Find(canvas->Root(), "Pause.0")->IsEnabled(),
              "While preparing, the band shows and only Resume/Rewind with their steppers are disabled.");
        Check(!Find(canvas->Root(), "Pause.1.Next")->IsEnabled() && Find(canvas->Root(), "Pause.2")->IsEnabled(),
              "While preparing, the band shows and only Resume/Rewind with their steppers are disabled.");
        menu.SetPreparationFailed(true);
        const auto *resumeSelector = Find(*Find(canvas->Root(), "Pause.Row.0"), "Pause.Selector");
        const auto *resumeValue = resumeSelector ? Find(*resumeSelector, "Pause.Value") : nullptr;
        const bool resumeValueReadable =
            resumeValue && resumeValue->GetComponent<TextVisualComponent>()->Text() == L"1.0s";
        Check(!Find(canvas->Root(), "Pause.Preparing")->IsVisible() && !Find(canvas->Root(), "Pause.0")->IsEnabled() &&
              resumeValueReadable,
              "A failed preparation keeps Resume/Rewind off without the band and keeps their values readable.");
        Check(Asks<GameplayPauseCommand::Retry>(menu.HandleKey(VK_RETURN)),
              "A failed preparation selects Retry, which reloads the files.");
        menu.SetPreparationFailed(false);
        menu.Show(1280, 720, true, 12);
        menu.OnResize(720, 1280);
        const auto *panel = Find(canvas->Root(), "Pause.Panel");
        Check(panel != nullptr && panel->BoundsInCanvas().width <= canvas->LogicalSize().width - 31.9F,
              "The complete menu, including selectors, must fit narrow viewports.");
        menu.OnResize(2560, 1080);
        menu.Hide();
        Check(!menu.HandleKey(VK_RETURN), "Hidden menus cannot accept keys.");
        menu.Shutdown();
        Check(visuals.CanvasCount() == 0, "Pause Canvas must be owned and released.");
    }
    // The scene starts the menu from the Option.ini choice; only a value changed in the menu is saved again.
    // Korean shows the values as "n초" and "n마디"; English and Japanese keep "ns"/"n bars".
    void TestSavedChoiceAndValueText()
    {
        NullRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        TextCatalog texts(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() /
                          "Client/Texts/Languages");
        Check(texts.Diagnostics().empty(), "The shipped language files must parse.");
        texts.SetLanguage(Language::Korean);
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        GameplayPauseMenu menu(visuals, texts, skin, fonts);
        GameplayPauseChoice saved;
        saved.leadIn = RhythmDuration{};
        saved.measures = 30;
        menu.SetChoice(saved);
        menu.Show(1280, 720, true, 12);
        Check(menu.Choice().leadIn.count() == 0 && menu.Choice().measures == 12 && !menu.ChoiceChanged(),
              "A saved choice opens the menu, with Rewind capped at this chart's measure count.");
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas)
            throw std::runtime_error("Pause Canvas missing.");
        const auto valueText = [&](std::string_view row)
        {
            const auto *rowNode = Find(canvas->Root(), row);
            const auto *selector = rowNode ? Find(*rowNode, "Pause.Selector") : nullptr;
            const auto *value = selector ? Find(*selector, "Pause.Value") : nullptr;
            if (!value)
                throw std::runtime_error("Pause value text missing.");
            return std::wstring(value->GetComponent<TextVisualComponent>()->Text());
        };
        Check(valueText("Pause.Row.0") == L"0.0초" && valueText("Pause.Row.1") == L"12마디",
              "Korean shows the Resume and Rewind values as n초 and n마디, without 앞으로.");
        static_cast<void>(menu.HandleKey(VK_RIGHT));
        Check(menu.ChoiceChanged() && menu.Choice().leadIn.count() == 500'000 &&
                  valueText("Pause.Row.0") == L"0.5초",
              "Changing a value in the menu marks the choice for saving.");
        static_cast<void>(menu.HandleKey(VK_LEFT));
        Check(menu.ChoiceChanged() && menu.Choice().leadIn.count() == 0,
              "A value changed back stays marked; the scene compares it with Option.ini before writing.");
        InputState input;
        for (const auto language : {Language::English, Language::Japanese})
        {
            texts.SetLanguage(language);
            static_cast<void>(menu.Update(input));
            Check(valueText("Pause.Row.0") == L"0.0s" && valueText("Pause.Row.1") == L"12 bars",
                  "English and Japanese keep the English value wording, without back.");
        }
        menu.Shutdown();
    }
    std::vector<AudioPlaybackSettings> musicStarts, sampleSettings;
    std::vector<double> stretchRequests;
    std::vector<std::uint64_t> musicSchedules;
    std::int64_t musicScheduleTicks{};
    std::size_t sampleStarts{}, clipLoads{}, musicResumes{};
    std::size_t liveClips{}; // Sound files the engine holds open now.
    bool failNextMusicStart{};
    bool failSampleLoads{};
    // The music file opens but does not decode (Poll reports it), as a broken or unsupported file does.
    bool failMusicLoads{};
    // Polls of failing music that still report Loading first: the failure appears between two polls, as the end of a
    // load does.
    int musicLoadingPolls{};
    int sampleDelayMs{};
    std::chrono::steady_clock::time_point samplesReadyAt{};
    // A music file that takes this long to decode; CancelLoading (the engine's DiscardClip) ends it at once.
    int musicDecodeMs{};
    std::size_t musicDecodeCancels{};
    // Every sample voice in the order it was asked for: where on the mixer's clock it starts (none: at once), and where
    // the mixer was when it was stopped.
    struct SampleStart
    {
        std::optional<std::uint64_t> clock;
        std::optional<std::uint64_t> stoppedAt;
        // Whether the mixer reached it before it was stopped.
        [[nodiscard]] bool Heard() const noexcept { return !clock || !stoppedAt || *clock <= *stoppedAt; }
    };
    std::vector<SampleStart> samplePlays;
    IAudioBackend *sampleMixer{}; // The running engine's backend; set by CreateClip.
    struct ClipState
    {
        bool music{};
        std::chrono::steady_clock::time_point readyAt{};
    };
    void WaitForGameplay(GameplaySessionController &controller, const UpdateContext &ctx)
    {
        const auto target = controller.Time();
        const auto start = std::chrono::steady_clock::now();
        InputState empty;
        while (controller.CurrentState() != PlayState::Gameplay)
        {
            const auto elapsed = std::chrono::steady_clock::now() - start;
            Check(elapsed < std::chrono::seconds{2}, "Prepared music did not enter Gameplay.");
            Check(controller.Time() == target, "Preparing audio must not advance the gameplay clock.");
            ctx.audio.Update();
            controller.Update({0.001,
                               ctx.totalSeconds + std::chrono::duration<double>(elapsed).count(),
                               ctx.updateIndex,
                               empty,
                               ctx.audio,
                               {}});
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
    }
    class Voice final : public TestAudioVoice
    {
      public:
        explicit Voice(std::shared_ptr<ClipState> state, std::optional<std::size_t> sample = std::nullopt)
            : state_(std::move(state)), sample_(sample)
        {
        }
        std::optional<std::string> Stop() override
        {
            if (sample_ && IsPlaying())
                samplePlays[*sample_].stoppedAt = sampleMixer->DspClock();
            return TestAudioVoice::Stop();
        }
        AudioPreparationStatus PreparationState() override
        {
            return std::chrono::steady_clock::now() < state_->readyAt
                       ? AudioPreparationState::Loading : AudioPreparationState::Ready;
        }
        std::optional<std::string> Restart(const AudioPlaybackSettings &settings, IAudioBusBackend *) override
        {
            if (state_->music)
            {
                if (failNextMusicStart)
                {
                    failNextMusicStart = false;
                    return "Injected music preparation failure.";
                }
                Check(std::chrono::steady_clock::now() >= state_->readyAt && settings.startPaused &&
                          !settings.startDspClock,
                      "The target seek must wait for Play's internal seek and retain its paused voice.");
                musicStarts.back() = settings;
                state_->readyAt = std::chrono::steady_clock::now() + std::chrono::milliseconds{40};
            }
            return std::nullopt;
        }
        std::optional<std::string> SetPaused(bool paused) override
        {
            if (!paused && state_->music)
            {
                Check(std::chrono::steady_clock::now() >= state_->readyAt,
                      "Music must finish its async seek before being unpaused.");
                ++musicResumes;
            }
            return std::nullopt;
        }
        std::optional<std::string> SetDelay(std::uint64_t start, std::optional<std::uint64_t>) override
        {
            if (state_->music)
            {
                musicSchedules.push_back(start);
                LARGE_INTEGER counter{};
                QueryPerformanceCounter(&counter);
                musicScheduleTicks = counter.QuadPart;
            }
            return std::nullopt;
        }

      private:
        std::shared_ptr<ClipState> state_;
        std::optional<std::size_t> sample_; // Its place in samplePlays.
    };
    class Clip final : public TestAudioClip
    {
      public:
        explicit Clip(bool music) : TestAudioClip(120'000'000), state_(std::make_shared<ClipState>())
        {
            state_->music = music;
            if (!music && sampleDelayMs)
                samplesReadyAt = state_->readyAt = std::chrono::steady_clock::now() + std::chrono::milliseconds{sampleDelayMs};
            if (music && musicDecodeMs)
                state_->readyAt = std::chrono::steady_clock::now() + std::chrono::milliseconds{musicDecodeMs};
            ++clipLoads;
            ++liveClips;
        }
        ~Clip() override { --liveClips; }
        bool CancelLoading() noexcept override
        {
            if (!state_->music || std::chrono::steady_clock::now() >= state_->readyAt)
                return false;
            state_->readyAt = std::chrono::steady_clock::now();
            ++musicDecodeCancels;
            return true;
        }
        Clip(const Clip &) = delete;
        Clip &operator=(const Clip &) = delete;
        std::optional<std::string> PrepareTimeStretch(double rate) override
        {
            Check(state_->music, "Only BGM should be time-stretched for pitch preservation.");
            stretchRequests.push_back(rate);
            return std::nullopt;
        }
        AudioClipStatus Poll() override
        {
            if (!state_->music && failSampleLoads)
                return std::string("Injected hit sound load failure.");
            if (state_->music && failMusicLoads)
            {
                if (musicLoadingPolls > 0)
                {
                    --musicLoadingPolls;
                    return AudioClipLoadState::Loading;
                }
                return std::string("Injected music decode failure.");
            }
            return std::chrono::steady_clock::now() < state_->readyAt ? AudioClipLoadState::Loading
                                                                      : AudioClipLoadState::Ready;
        }
        std::variant<std::unique_ptr<IAudioVoiceBackend>, std::string> Play(const AudioPlaybackSettings &settings,
                                                                            IAudioBusBackend *) override
        {
            if (state_->music)
            {
                if (failNextMusicStart)
                {
                    failNextMusicStart = false;
                    return "Injected music preparation failure.";
                }
                Check(settings.startPaused && !settings.startDspClock,
                      "Music must stay inaudible until source preparation completes.");
                musicStarts.push_back(settings);
                state_->readyAt = std::chrono::steady_clock::now() + std::chrono::milliseconds{40};
            }
            else
            {
                Check(std::chrono::steady_clock::now() >= state_->readyAt,
                      "Input samples must be ready before their first playback request.");
                ++sampleStarts;
                sampleSettings.push_back(settings);
                samplePlays.push_back({settings.startDspClock, std::nullopt});
                return std::make_unique<Voice>(state_, samplePlays.size() - 1);
            }
            return std::make_unique<Voice>(state_);
        }

      private:
        std::shared_ptr<ClipState> state_;
    };

    std::variant<std::unique_ptr<IAudioClipBackend>, std::string> CreateClip(IAudioBackend &backend,
                                                                             const std::filesystem::path &path,
                                                                             AudioLoadMode load)
    {
        sampleMixer = &backend;
        Check(!path.empty(), "A song without music must not open a file without a name.");
        const bool music = path.filename() == "probe-music.mp3";
        if (music)
            Check(load == AudioLoadMode::StreamAsyncAccurate,
                  "Gameplay music must prepare accurate seek data once.");
        return std::make_unique<Clip>(music);
    }
    PatternDocument Pattern()
    {

        PatternDocument p;
        p.mode = "Taiko";
        p.timing.push_back({{2, {}}, TimingDirectiveType::MeasureLength, 0, {3, 4}});
        p.timing.push_back({{3, {}}, TimingDirectiveType::Bpm, 240});
        p.timing.push_back({{4, {}}, TimingDirectiveType::MeasureLength, 0, {1, 1}});
        for (const std::int64_t i : {10, 11, 12})
            p.notes.push_back({.position = {i, {}}, .keyType = 1});
        return p;
    }
    class ProbeResult final : public IPlayResult
    {
      public:
        PlayResultSummary summary;
        std::string_view ModeId() const noexcept override
        {
            return "Probe";
        }
        const PlayResultSummary &Summary() const noexcept override
        {
            return summary;
        }
        std::vector<JudgementCount> JudgementCounts() const override
        {
            return {};
        }
        std::string SaveDetail() const override
        {
            return {};
        }
    };
    class ProbeCollector final : public IPlayResultCollector
    {
      public:
        PlayStatistics Statistics() const noexcept override { return {}; }
        void Consume(const NoteProcessResult &, bool) override
        {
        }
        void RecordRetirement(const NoteAccuracy &) override
        {
        }
        void SetInitialTime(RhythmTime time) noexcept override
        {
            summary_.initialTime = time;
        }
        void Reset() noexcept override
        {
            summary_ = {};
        }
        void ResetJudgements() noexcept override
        {
        }
        std::unique_ptr<IPlayResult> TakeResult(PlayOutcome outcome) override
        {
            auto result = std::make_unique<ProbeResult>();
            result->summary = summary_;
            std::move(outcome).MoveInto(result->summary);
            return result;
        }

      private:
        PlayResultSummary summary_;
    };
    // A second mode exists only in this test. It supplies no Taiko note, sound
    // or result implementation, and uses exactly the same controller/interface.
    class ProbeMode final : public IPlayGameMode
    {
      public:
        ModeInputLayout InputLayout() const override
        {
            return {"Probe", {}};
        }
        std::string_view Id() const noexcept override
        {
            return "Probe";
        }
        ModeLoadResult LoadSession(const std::filesystem::path &,
                                         const std::optional<std::filesystem::path> &, std::stop_token stop = {}) const override
        {
            return CreateSession({}, {}, stop);
        }
        ModeLoadResult CreateSession(const PatternDocument &pattern,
                                           const EffectDocument &, std::stop_token stop = {}) const override
        {
            if (ChartLoadStopped(stop))
                return ModeLoadResult::Cancelled();
            auto session = std::make_unique<PlaySession>();
            session->SetTiming(MakeTimeline(pattern, {}).Timing());
            const AccuracyRange &profile = session->AddAccuracyRange(AccuracyRange{});
            session->Gear().CreateLane().AddNote(std::make_unique<RuleBasedNote>(
                1, RhythmTime{}, profile, std::make_unique<TapInputRule>(1)));
            session->Gear().CreateLane().AddNote(std::make_unique<RuleBasedNote>(
                2, RhythmTime{500'000}, profile, std::make_unique<TapInputRule>(1)));
            session->Gear().Finalize();
            session->SetInputLayout(InputLayout());
            session->SetResultCollector(std::make_unique<ProbeCollector>());
            return {std::move(session), {}};
        }
    };
    class ColdStartClient final : public IGameClient
    {
        class Rendering final : public Visual2DRenderSystem
        {
          public:
            Rendering(Visual2DRenderSystem &inner, bool &shown, bool &intro, bool &introImage)
                : inner_(inner), shown_(shown), intro_(intro), introImage_(introImage), resumesBefore_(musicResumes) {}
            std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &path, const ImageFit fit) override
            {
                auto loaded = inner_.LoadImageFile(path, fit);
                if (const auto *const image = std::get_if<ImageHandle>(&loaded))
                    loaded_.push_back(*image);
                return loaded;
            }
            ImagePreparationStatus ImageStatus(const ImageHandle image) const override { return inner_.ImageStatus(image); }
            void FinishImageLoads() override { inner_.FinishImageLoads(); }
            void PrintPreparationDiagnostic() const
            {
                const auto reading = std::ranges::count_if(loaded_, [this](const ImageHandle image) {
                    return inner_.ImageStatus(image) == ImagePreparationStatus{ImagePreparation::Pending};
                });
                std::fprintf(stderr, "Image reads: files=%zu still reading=%zu\n", loaded_.size(),
                             static_cast<std::size_t>(reading));
            }
            std::optional<Size> GetImageSize(ImageHandle image) const noexcept override { return inner_.GetImageSize(image); }
            void SubmitScreen(const Visual2DCanvas &canvas, const RenderContext &ctx, Point origin, std::uint32_t z) override
            {
                if (Find(canvas.Root(), "Loading.Song"))
                {
                    intro_ = Find(canvas.Root(), "Loading.Pattern") != nullptr && Find(canvas.Root(), "Loading.Bar") != nullptr;
                    const auto *background = Find(canvas.Root(), "Loading.Background");
                    const auto *sprite = background ? background->GetComponent<SpriteVisualComponent>() : nullptr;
                    if (sprite && sprite->Style().normalImage.value)
                    {
                        const auto bounds = background->BoundsInCanvas();
                        Check(std::abs(bounds.width / bounds.height - 1920.0F / 1080.0F) < .001F &&
                              std::abs(bounds.x + bounds.width * .5F - 80.0F) < .01F &&
                              std::abs(bounds.y + bounds.height * .5F + 20.0F) < .01F,
                              "Loading background must preserve aspect ratio and offset.");
                        // Covered at its own size, the 16:9 BG moved by (80, -20) leaves 80 on the left and 20 at the
                        // bottom to the black backdrop, as osu! does.
                        Check(std::abs(bounds.width - 1280) < .01F && std::abs(bounds.x + 560) < .01F &&
                                  std::abs(bounds.y + 380) < .01F,
                              "The loading BG covers the screen at its own size, then moves by its offset.");
                        const auto *backdrop = Find(canvas.Root(), "Loading.Backdrop");
                        if (backdrop == nullptr)
                            throw std::runtime_error("Loading backdrop missing.");
                        const auto edge = backdrop->BoundsInCanvas();
                        Check(backdrop->IsVisible() && std::abs(edge.x + 640) < .01F &&
                                  std::abs(edge.width - 1280) < .01F,
                              "A black backdrop fills the loading screen behind the moved BG.");
                        Check(DrawsBelow(*backdrop, *background) && HasTint(*backdrop, ChartBackgroundEdge),
                              "A black backdrop fills the loading screen behind the moved BG.");
                        Check(std::abs(edge.y + 360) < .01F && std::abs(edge.height - 720) < .01F,
                              "A black backdrop fills the loading screen behind the moved BG.");
                        introImage_ = true;
                    }
                }
                if (Find(canvas.Root(), "Hud.Accuracy"))
                {
                    Check(std::chrono::steady_clock::now() >= samplesReadyAt && musicResumes > resumesBefore_,
                          "The first playable screen must wait for cold samples and the scheduled music start.");
                    Check(EveryImageRead(canvas.Root(), inner_),
                          "The first playable screen must wait for every image it draws (none is still being read).");
                    shown_ = true;
                }
                inner_.SubmitScreen(canvas, ctx, origin, z);
            }
            void SubmitPlane(const Visual2DCanvas &canvas, const RenderContext &ctx, const Float4x4 &world,
                             Size size, const Float4x4 &view) override
            { inner_.SubmitPlane(canvas, ctx, world, size, view); }
            std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t w,
                                                                                          std::uint32_t h) override
            { return inner_.CreateCanvasRenderTarget(w, h); }
            void RenderToTexture(const Visual2DCanvas &canvas, const RenderTargetTextureHandle &target,
                                 const RenderContext &ctx) override { inner_.RenderToTexture(canvas, target, ctx); }
          private:
            Visual2DRenderSystem &inner_;
            bool &shown_;
            bool &intro_;
            bool &introImage_;
            std::size_t resumesBefore_{};
            std::vector<ImageHandle> loaded_; // Every file image asked for, for the timeout's diagnostic.
        };
      public:
        explicit ColdStartClient(bool &verified, bool accelerated=false) : verified_(verified), accelerated_(accelerated) {}
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig c;
            c.showWindow = false;
            c.audio.preferredBackend = AudioOutputBackend::NoSound;
            c.audioClipBackendFactory = CreateClip;
            return c;
        }
        void Initialize(const EngineServices &services) override
        {
            rendering_ = std::make_unique<Rendering>(*services.visual2DRendering, shown_, intro_, introImage_);
            visuals_.Initialize(*rendering_, {1280, 720});
            GameplayLaunchStore store;
            PlaySessionOptions options;
            if (accelerated_)
            { options.play.accelerate=1.5; options.play.preserveMusicPitch=true; options.play.preserveHitSoundPitch=false; }
            auto loaded = TaikoMode(options).CreateSession(Pattern());
            Check(loaded.Succeeded(), "Cold-start fixture must load.");
            GameplayLaunchRequest request{"probe.ymp", {}, "probe-music.mp3", "Taiko"}; request.playOptions=options.play;
            request.backgroundPath = assets_.ResolveDefaultSkin(L"Result/Background/Sky.png");
            request.backgroundOffsetX = 80;
            request.backgroundOffsetY = -20;
            // The selection view already leases this same BG in the shared manager, read for the window; the Scene takes
            // its own lease of it while this one lives.
            const ImageLease selectedBackground = RequireImageLease(visuals_,
                *request.backgroundPath,
                ScreenImageFit({static_cast<float>(services.window->ClientSize().width),
                                static_cast<float>(services.window->ClientSize().height)}));
            // Song select has shown it for a while: its read is done.
            rendering_->FinishImageLoads();
            store.SetValidated(request, std::move(loaded.session));
            scene_ = std::make_unique<RhythmTestScene>(store, playback_, workers_, visuals_, skins_, theme_, assets_, false, texts_, result_);
            sampleDelayMs = 400;
            const EngineServices wrapped{services.meshRendering, services.textRendering, *rendering_, services.audio,
                services.window};
            scene_->Initialize(wrapped);
            const auto *background = FindOnCanvases(visuals_, "Loading.Background");
            const auto *sprite = background ? background->GetComponent<SpriteVisualComponent>() : nullptr;
            Check(sprite && sprite->Style().normalImage.value == selectedBackground.Get().value,
                  "The cached selection BG must be attached during Initialize, before the first Update/render.");
            sampleDelayMs = 0;
            scene_->BeginScene();
        }
        bool Update(const UpdateContext &ctx) override
        {
            // A hang guard, not a speed requirement: Debug runs on a loaded machine
            // can need several seconds to prepare the first gameplay frame.
            constexpr double ColdStartTimeoutSeconds = 15;
            if (ctx.totalSeconds >= ColdStartTimeoutSeconds)
            {
                std::fprintf(stderr, "Cold start timeout: shown=%d sent=%d intro=%d BG=%d canvases=%zu resumes=%zu loads=%zu\n",
                    shown_, sent_, intro_, introImage_, visuals_.CanvasCount(), musicResumes, clipLoads);
                rendering_->PrintPreparationDiagnostic();
                for (ScreenCanvasId id = 1; id <= 8; ++id)
                    if (const auto* canvas = visuals_.FindCanvas(id))
                    if (const auto* error = Find(canvas->Root(), "Hud.Error.Cause"))
                        if (const auto* text = error->GetComponent<TextVisualComponent>())
                        {
                            const auto value = text->Text();
                            std::fprintf(stderr, "Cold start error: %.*ls\n", static_cast<int>(value.size()), value.data());
                        }
            }
            Check(ctx.totalSeconds < ColdStartTimeoutSeconds, "Cold-start gameplay did not become visible.");
            InputStateTestAccess::Begin(input_);
            // Enter on the loading screen starts as soon as the attempt is ready, without the idle wait.
            if (!entered_)
                InputStateTestAccess::Press(input_, VK_RETURN,
                                            ctx.audio.CaptureClockSnapshot().performanceCounterTicks);
            entered_ = true;
            const auto before = sampleStarts;
            if (shown_ && !sent_)
            {
                const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                InputStateTestAccess::Press(input_, 'C', ticks);
                InputStateTestAccess::Press(input_, 'D', ticks);
                sent_ = true;
            }
            scene_->Update({ctx.deltaSeconds, ctx.totalSeconds, ctx.updateIndex, input_, ctx.audio, ctx.performance}, scenes_);
            ObserveLoadingBar();
            if (sent_)
            {
                // A machine too slow to update twice within the cold-sample delay proves nothing either way.
                Check(coldEnd_ - coldBegin_ < std::chrono::milliseconds{50} || barPartial_,
                      "While cold samples load, the loading bar shows the chart and images ready but not the sounds.");
                Check(barWidth_ == 420.0F, "With every file ready the loading bar is full.");
                Check(intro_, "The loading introduction is visible before gameplay.");
                Check(introImage_, "The loading introduction displays the selected background.");
                Check(sampleStarts == before + 2, "The first visible-frame Don and Kat must both request a sample.");
                if (accelerated_)
                {
                    Check(!stretchRequests.empty() && stretchRequests.back()==1.5 && musicStarts.back().pitch==1.0F,
                          "Cold first-input playback respects independent BGM/hit pitch choices.");
                    Check(sampleSettings.back().pitch==1.5F,
                          "Cold first-input playback respects independent BGM/hit pitch choices.");
                }
                verified_ = true;
                return false;
            }
            playback_.Update();
            visuals_.Update(ctx.deltaSeconds);
            return true;
        }
        void Render(const RenderContext &ctx) override { scene_->Render(ctx); visuals_.Render(ctx); }
        void OnResize(std::uint32_t width, std::uint32_t height) override
        { visuals_.OnResize(width, height); if (scene_) scene_->OnResize(width, height); }
        void Shutdown() noexcept override
        {
            sampleDelayMs = 0;
            if (scene_) scene_->Shutdown();
            scene_.reset(); playback_.StopAll(); visuals_.Shutdown(); rendering_.reset();
        }
      private:
        // The bar fills by the share of files ready (the chart, the images, the sounds) and never shrinks.
        // The scene cannot be ready while the cold samples load, so a bar seen before samplesReadyAt
        // must be partly filled: the chart is read, the sounds are not ready.
        void ObserveLoadingBar()
        {
            const auto now = std::chrono::steady_clock::now();
            const auto *piece = FindOnCanvases(visuals_, "Loading.BarPiece");
            if (!piece)
                return;
            const float width = piece->NodeSize().width;
            Check(width >= barWidth_, "The loading bar never shrinks.");
            barWidth_ = width;
            if (now >= samplesReadyAt)
                return;
            if (!coldBegin_.time_since_epoch().count())
                coldBegin_ = now;
            coldEnd_ = now;
            barPartial_ = barPartial_ || (width > 0.0F && width < 420.0F);
        }
        bool &verified_;
        bool accelerated_{};
        bool shown_{}, sent_{}, intro_{}, introImage_{}, entered_{};
        float barWidth_{};
        bool barPartial_{};
        std::chrono::steady_clock::time_point coldBegin_{}, coldEnd_{};
        InputState input_;
        ScreenVisual2DManager visuals_;
        // The chart load workers the fixture lends, as the game client does; declared before what borrows them.
        ChartLoadWorkers workers_;
        // The assets, fonts and skin selection the fixture lends, as wWinMain and the game client do; declared
        // before what borrows them.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        AudioPlaybackManager playback_;
        SceneManager scenes_;
        TextCatalog texts_{assets_};
        PlayResultSlot result_;
        std::unique_ptr<Rendering> rendering_;
        std::unique_ptr<RhythmTestScene> scene_;
    };
    // A broken image during the real scene's loading, on the real renderer (the loading BG and the play screen's
    // images are read by its one worker, the BG first):
    // - a broken skin image is replaced and the play goes on with a warning, whether its file does not open or opens
    //   and then fails on the worker;
    // - a broken chart BG only warns: the play screen opens and the error line names the BG.
    class BrokenImageClient final : public IGameClient
    {
      public:
        // What is broken: the chart BG's file, a skin image's file (it does not open), a skin image's read (the file
        // opens and the worker's read fails), or the music.
        enum class Broken { ChartBackground, SkinImageFile, SkinImageRead, Music };

      private:
        // Breaks the play screen's first skin image: its file is swapped for one that does not open, or its read
        // is reported failed.
        class Rendering final : public Visual2DRenderSystem
        {
          public:
            Rendering(Visual2DRenderSystem &inner, std::filesystem::path loadingBackground, std::filesystem::path target,
                      std::filesystem::path broken, const Broken kind)
                : inner_(inner), loadingBackground_(std::move(loadingBackground)), target_(std::move(target)),
                  broken_(std::move(broken)), kind_(kind) {}
            std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &path, const ImageFit fit) override
            {
                const bool skin = kind_ == Broken::SkinImageFile || kind_ == Broken::SkinImageRead;
                if (!skin || path != target_)
                {
                    auto loaded = inner_.LoadImageFile(path, fit);
                    if (const auto *const image = std::get_if<ImageHandle>(&loaded); image != nullptr && path == loadingBackground_)
                        background_ = *image;
                    return loaded;
                }
                // The worker reads in the order asked, and the chart BG is asked first (LOAD-01.5): its read has
                // settled when the play screen's first image is asked for.
                Check(background_.value != 0 &&
                          inner_.ImageStatus(background_) != ImagePreparationStatus{ImagePreparation::Pending},
                      "The chart BG's read settles before the play screen's images are asked for.");
                if (kind_ == Broken::SkinImageFile)
                    return inner_.LoadImageFile(broken_, fit);
                auto loaded = inner_.LoadImageFile(path, fit);
                if (const auto *const image = std::get_if<ImageHandle>(&loaded))
                    failed_ = *image;
                return loaded;
            }
            ImagePreparationStatus ImageStatus(const ImageHandle image) const override
            {
                if (failed_.value != 0 && image.value == failed_.value)
                    return std::string{"Injected image read failure."};
                return inner_.ImageStatus(image);
            }
            std::optional<Size> GetImageSize(ImageHandle image) const noexcept override { return inner_.GetImageSize(image); }
            // The play screen's placeholder for a skin image that did not decode is a pixel image.
            std::variant<ImageHandle, std::string> CreatePixelImage(std::uint32_t w, std::uint32_t h, std::span<const std::uint8_t> rgba8) override
            { return inner_.CreatePixelImage(w, h, rgba8); }
            void ReleaseImage(ImageHandle image) noexcept override
            {
                if (image.value == failed_.value)
                    failed_ = {};
                inner_.ReleaseImage(image);
            }
            void SubmitScreen(const Visual2DCanvas &canvas, const RenderContext &ctx, Point origin, std::uint32_t z) override
            { inner_.SubmitScreen(canvas, ctx, origin, z); }
            void SubmitPlane(const Visual2DCanvas &canvas, const RenderContext &ctx, const Float4x4 &world,
                             Size size, const Float4x4 &view) override
            { inner_.SubmitPlane(canvas, ctx, world, size, view); }
            std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t w,
                                                                                          std::uint32_t h) override
            { return inner_.CreateCanvasRenderTarget(w, h); }
            void RenderToTexture(const Visual2DCanvas &canvas, const RenderTargetTextureHandle &target,
                                 const RenderContext &ctx) override { inner_.RenderToTexture(canvas, target, ctx); }

          private:
            Visual2DRenderSystem &inner_;
            std::filesystem::path loadingBackground_, target_, broken_;
            Broken kind_;
            // The chart BG's handle, and the handle of the skin image whose read is reported failed while it lives.
            ImageHandle background_{}, failed_{};
        };

      public:
        BrokenImageClient(bool &verified, const Broken kind)
            : verified_(verified), kind_(kind),
              skin_(kind == Broken::SkinImageFile || kind == Broken::SkinImageRead), music_(kind == Broken::Music)
        {
            broken_ = std::filesystem::temp_directory_path() /
                      ("YOUMU-broken-image-" + std::to_string(GetCurrentProcessId()) + ".png");
            std::ofstream(broken_, std::ios::binary) << "not an image";
        }
        ~BrokenImageClient() override
        {
            std::error_code ignored;
            std::filesystem::remove(broken_, ignored);
        }
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig c;
            c.showWindow = false;
            c.audio.preferredBackend = AudioOutputBackend::NoSound;
            c.audioClipBackendFactory = CreateClip;
            return c;
        }
        void Initialize(const EngineServices &services) override
        {
            GameplayLaunchRequest request{"probe.ymp", {}, "probe-music.mp3", "Taiko"};
            // With a broken skin image the chart BG is a good image nobody holds yet, so the worker reads it while
            // the loading screen shows.
            request.backgroundPath = skin_ || music_ ? assets_.ResolveDefaultSkin(L"Result/Background/Sky.png") : broken_;
            // An authored offset that a BG that fails to load must not apply.
            request.backgroundOffsetX = 80;
            request.backgroundOffsetY = -20;
            failMusicLoads = music_;
            // The play screen's first image, which only it asks for.
            std::vector<std::filesystem::path> playImages;
            GameplayGearView::AppendImagePaths(skins_, playImages);
            rendering_ = std::make_unique<Rendering>(*services.visual2DRendering, *request.backgroundPath,
                                                     playImages.front(), broken_, kind_);
            visuals_.Initialize(*rendering_, {1280, 720});
            auto loaded = TaikoMode{}.CreateSession(Pattern());
            Check(loaded.Succeeded(), "Broken image fixture must load.");
            GameplayLaunchStore store;
            store.SetValidated(request, std::move(loaded.session));
            scene_ = std::make_unique<RhythmTestScene>(store, playback_, workers_, visuals_, skins_, theme_, assets_, false, texts_, result_);
            const EngineServices wrapped{services.meshRendering, services.textRendering, *rendering_, services.audio,
                                         services.window};
            scene_->Initialize(wrapped);
            scene_->BeginScene();
        }
        bool Update(const UpdateContext &ctx) override
        {
            try
            {
                return Settle(ctx);
            }
            catch (const std::exception &error)
            {
                std::fprintf(stderr, "Broken %s: %s\n", skin_ ? "skin image" : (music_ ? "music" : "chart BG"), error.what());
                throw;
            }
        }
        bool Settle(const UpdateContext &ctx)
        {
            Check(ctx.totalSeconds < 15, "The broken image did not settle the loading screen.");
            InputStateTestAccess::Begin(input_);
            if (!entered_)
                InputStateTestAccess::Press(input_, VK_RETURN, ctx.audio.CaptureClockSnapshot().performanceCounterTicks);
            entered_ = true;
            try
            {
                scene_->Update({ctx.deltaSeconds, ctx.totalSeconds, ctx.updateIndex, input_, ctx.audio, ctx.performance},
                               scenes_);
            }
            catch (const std::runtime_error &error)
            {
                std::fprintf(stderr, "%s\n", error.what());
                Check(false, "A broken image must not stop the play screen (risk report item 6).");
            }
            playback_.Update();
            visuals_.Update(ctx.deltaSeconds);
            if (music_ && ErrorKind() == L"Music, playing without sound")
            {
                // The play goes on without its music; the line warns and names the file with the reason.
                Check(!ErrorLocation(), "A music warning names no file location.");
                Check(ErrorCause().find(L"Injected music decode failure.") != std::wstring::npos,
                      "The music warning says why the music did not load.");
                verified_ = true;
                return false;
            }
            if (skin_ && ErrorKind() == L"Skin image")
            {
                // The play goes on with a replacement; the line names the image and the loading BG keeps its own.
                Check(!ErrorLocation(), "A skin image warning names no file location.");
                const auto *background = FindOnCanvases(visuals_, "Loading.Background");
                const auto *sprite = background ? background->GetComponent<SpriteVisualComponent>() : nullptr;
                Check(sprite && sprite->Style().normalImage.value,
                      "The loading BG keeps its image: the skin image's error never reaches it.");
                verified_ = true;
                return false;
            }
            if (const auto location = ErrorLocation())
            {
                Check(!skin_, "A broken skin image is replaced, never shown as a chart BG error.");
                Check(*location == broken_.wstring(), "The error line names the broken chart BG.");
                // Without the image the plain panels fill both 1280x720 screens; the (80, -20) offset does not apply.
                const auto *play = FindCanvasWith(visuals_, "Hud.Accuracy");
                const std::array<const Visual2DNode *, 2> panels{
                    FindOnCanvases(visuals_, "Loading.Background"), play != nullptr ? Find(play->Root(), "Background") : nullptr};
                for (const auto *panel : panels)
                {
                    if (panel == nullptr)
                        throw std::runtime_error("A screen's BG panel is missing.");
                    const auto bounds = panel->BoundsInCanvas();
                    Check(std::abs(bounds.x + 640) < .01F && std::abs(bounds.width - 1280) < .01F,
                          "A chart BG that fails to load leaves its offset unapplied.");
                    Check(std::abs(bounds.y + 360) < .01F && std::abs(bounds.height - 720) < .01F,
                          "A chart BG that fails to load leaves its offset unapplied.");
                }
                verified_ = true;
                return false;
            }
            return true;
        }
        void Render(const RenderContext &ctx) override
        {
            try
            {
                scene_->Render(ctx);
                visuals_.Render(ctx);
            }
            catch (const std::exception &error)
            {
                std::fprintf(stderr, "Broken %s render: %s\n", skin_ ? "skin image" : "chart BG", error.what());
                throw;
            }
        }
        void OnResize(std::uint32_t width, std::uint32_t height) override
        { visuals_.OnResize(width, height); if (scene_) scene_->OnResize(width, height); }
        void Shutdown() noexcept override
        {
            if (scene_) scene_->Shutdown();
            scene_.reset(); playback_.StopAll(); visuals_.Shutdown(); rendering_.reset();
            failMusicLoads = false;
        }

      private:
        // The error line's cause once one was presented, or empty.
        [[nodiscard]] std::wstring ErrorCause() const
        {
            for (ScreenCanvasId id = 1; id <= MaximumTestCanvasId; ++id)
            {
                const auto *canvas = visuals_.FindCanvas(id);
                const auto *cause = canvas ? Find(canvas->Root(), "Hud.Error.Cause") : nullptr;
                const auto text = cause ? cause->GetComponent<TextVisualComponent>()->Text() : std::wstring_view{};
                if (!text.empty())
                    return std::wstring(text);
            }
            return {};
        }
        // The error line's kind caption once one was presented, or empty.
        [[nodiscard]] std::wstring ErrorKind() const
        {
            for (ScreenCanvasId id = 1; id <= MaximumTestCanvasId; ++id)
            {
                const auto *canvas = visuals_.FindCanvas(id);
                const auto *kind = canvas ? Find(canvas->Root(), "Hud.Error.Kind") : nullptr;
                const auto text = kind ? kind->GetComponent<TextVisualComponent>()->Text() : std::wstring_view{};
                if (!text.empty())
                    return std::wstring(text);
            }
            return {};
        }
        // The error line's location once one was presented (the line's own Canvas is created on first use).
        [[nodiscard]] std::optional<std::wstring> ErrorLocation() const
        {
            for (ScreenCanvasId id = 1; id <= MaximumTestCanvasId; ++id)
            {
                const auto *canvas = visuals_.FindCanvas(id);
                const auto *location = canvas ? Find(canvas->Root(), "Hud.Error.Location") : nullptr;
                const auto text = location ? location->GetComponent<TextVisualComponent>()->Text() : std::wstring_view{};
                if (!text.empty())
                    return std::wstring(text);
            }
            return std::nullopt;
        }
        bool &verified_;
        Broken kind_;
        bool skin_{}, music_{}, entered_{};
        std::filesystem::path broken_;
        InputState input_;
        ScreenVisual2DManager visuals_;
        // The chart load workers the fixture lends, as the game client does; declared before what borrows them.
        ChartLoadWorkers workers_;
        // The assets, fonts and skin selection the fixture lends, as wWinMain and the game client do; declared
        // before what borrows them.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        AudioPlaybackManager playback_;
        SceneManager scenes_;
        TextCatalog texts_{assets_};
        PlayResultSlot result_;
        std::unique_ptr<Rendering> rendering_;
        std::unique_ptr<RhythmTestScene> scene_;
    };
    // Drives a play on the running game clock with key edges at the chart time they are asked for.
    class KeyedPlay final
    {
      public:
        KeyedPlay(GameplaySessionController &controller, const UpdateContext &ctx) : controller_(controller), ctx_(ctx) {}
        [[nodiscard]] InputState &Input() noexcept { return input_; }
        [[nodiscard]] std::int64_t Ticks() const { return ctx_.audio.CaptureClockSnapshot().performanceCounterTicks; }
        void Frame(const double seconds = 0.0)
        {
            controller_.Update({seconds, ctx_.totalSeconds, ctx_.updateIndex, input_, ctx_.audio, {}});
        }
        void RunUntil(const std::int64_t milliseconds)
        {
            const auto started = std::chrono::steady_clock::now();
            while (controller_.Time() < RhythmTime{milliseconds * 1000})
            {
                Check(std::chrono::steady_clock::now() - started < std::chrono::seconds{10}, "The keyed play stalled.");
                InputStateTestAccess::Begin(input_);
                Frame();
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
        }
        void Edge(const std::uint16_t key, const bool down)
        {
            InputStateTestAccess::Begin(input_);
            if (down)
                InputStateTestAccess::Press(input_, key, Ticks());
            else
                InputStateTestAccess::Release(input_, key, Ticks());
            Frame();
        }
        void Tap(const std::uint16_t key, const std::int64_t milliseconds)
        {
            RunUntil(milliseconds);
            Edge(key, true);
            RunUntil(milliseconds + 30);
            Edge(key, false);
        }

      private:
        GameplaySessionController &controller_;
        const UpdateContext &ctx_;
        InputState input_;
    };
    // Saves a finished play, reads it back and requires its replay to judge to exactly the record.
    [[nodiscard]] PlayRecord RecordedWithReplay(const IPlayResult &result, const std::filesystem::path &chart,
                                                const std::filesystem::path &database)
    {
        const PlayRecordStore store(database);
        record_results::Saved(store, PlayRecord::From(result));
        auto records = record_results::Records(store.Query(record_results::ChartOfFiles(chart), "Taiko", "", 0, 10));
        Check(records.size() == 1, "The play is recorded once.");
        records.front().detail = record_results::Detail(store.LoadDetail(records.front().id));
        const auto replay = record_results::Replay(store.LoadReplay(records.front().id));
        if (!replay)
            throw std::runtime_error("The record of a real play must hold its replay.");
        Check(!CheckRecordReplay(records.front(), *replay), "The replay of a real play must judge to exactly its record.");
        records.front().replay = *replay;
        return std::move(records.front());
    }
    class PauseClient final : public IGameClient
    {
      public:
        explicit PauseClient(bool &verified) : verified_(verified)
        {
        }
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig c;
            c.showWindow = false;
            c.audio.preferredBackend = AudioOutputBackend::NoSound;
            c.audioClipBackendFactory = CreateClip;
            return c;
        }
        void Initialize(const EngineServices &services) override
        {
            services_.emplace(services);
            auto loaded = TaikoMode{}.CreateSession(Pattern());
            Check(loaded.Succeeded(), "Transport fixture must load.");
            session_ = loaded.session.get();
            visuals_.Initialize(*services.visual2DRendering, {1280, 720});
            controller_ = std::make_unique<GameplaySessionController>(
                GameplayLaunchRequest{"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_, false,
                std::move(loaded.session));
            controller_->InitializeSession();
            const auto loadsBefore = clipLoads;
            Check(controller_->PrepareSession(), "A validated session must be immediately reusable.");
            static_cast<void>(controller_->PrepareAudioResources(*services.audio));
            const auto preparedLoads = clipLoads;
            Check(preparedLoads > loadsBefore, "Audio loading must start before presentation becomes ready.");
            controller_->Start(services, RhythmTime{12'240'000});
            Check(clipLoads == preparedLoads, "Starting after presentation must reuse already prepared audio clips.");
            menu_ = std::make_unique<GameplayPauseMenu>(visuals_, texts_, skins_, fonts_);
        }
        bool Update(const UpdateContext &ctx) override
        {
            if (ctx.totalSeconds >= 10)
                std::fprintf(stderr, "Pause timeout: phase=%d state=%d time=%lld pausedUpdates=%d error=%.*s\n",
                    phase_, static_cast<int>(controller_->CurrentState()),
                    static_cast<long long>(controller_->Time().count()), pausedUpdates_,
                    static_cast<int>(controller_->ErrorMessage().size()), controller_->ErrorMessage().data());
            Check(ctx.totalSeconds < 10, "Pause transport timed out.");
            controller_->Update(ctx);
            if (phase_ == 0 && controller_->CurrentState() == PlayState::Pause && !reportedUnexpectedPause_)
            {
                reportedUnexpectedPause_ = true;
                std::fprintf(stderr, "Unexpected initial Pause: Space=%d Esc=%d error=%.*s\n",
                    ctx.input.WasKeyPressed(VK_SPACE), ctx.input.WasKeyPressed(VK_ESCAPE),
                    static_cast<int>(controller_->ErrorMessage().size()), controller_->ErrorMessage().data());
            }
            if (phase_ == 0 && controller_->CurrentState() != PlayState::Gameplay)
                return true;
            if (phase_ == 0 && controller_->Time().count() >= 12'250'000)
            {
                static_cast<void>(session_->ProcessInput('C', InputEdge::Pressed, controller_->Time()));
                controller_->OpenPauseMenu(ctx);
                paused_ = controller_->Time();
                phase_ = 1;
                rendered_ = false;
                menu_->Show(1280, 720, true, 13);
                return true;
            }
            if (phase_ == 1)
            {
                Check(controller_->Time() == paused_ && !session_->CanUseHp(),
                      "Pause must freeze the clock and latch practice.");
                if (++pausedUpdates_ < 20)
                    return true;
                const auto musicVoicesBeforeResume = musicStarts.size();
                // As when the window was behind another program's during the pause: the game let go of an audio
                // device it asked for alone. (The test's output is not such a device, so the audio system only
                // remembers it.)
                static_cast<void>(ctx.audio.SetExclusiveOutputHeld(false));
                Check(controller_->ResumeFromPause(ctx, RhythmDuration{500'000}), "Resume must succeed.");
                Check(controller_->Time() == paused_ - RhythmDuration{500'000} &&
                          session_->FinalizedNoteCount() == 1,
                      "Resume must move half a second without undoing the processed note.");
                Check(controller_->CurrentState() == PlayState::Pause && !controller_->PauseMenuOpen(),
                      "Resume must accept the action while the seek keeps gameplay paused.");
                Check(!controller_->ResumeFromPause(ctx, RhythmDuration{500'000}),
                      "A duplicate Resume must not subtract the lead-in again.");
                const auto samplesBefore = sampleStarts;
                WaitForGameplay(*controller_, ctx);
                Check(ctx.audio.ExclusiveOutputHeld(), "A resume must take the audio device again before it sets the clocks.");
                Check(sampleStarts == samplesBefore && musicStarts.size() == musicVoicesBeforeResume,
                      "Resume must retain the music voice and must not replay hit sounds.");
                CheckClockAlignment(ctx, paused_ - RhythmDuration{500'000});
                Check(musicStarts.back().startPositionMicroseconds ==
                          static_cast<std::uint64_t>((paused_ - RhythmDuration{500'000}).count()),
                      "Music source position must equal the resumed chart time.");
                controller_->OpenPauseMenu(ctx);
                const auto from = controller_->Time();
                Check(controller_->ResumeFromPause(ctx, RhythmDuration{3'000'000}) &&
                          controller_->Time() == from - RhythmDuration{3'000'000},
                      "The three-second Resume must move the same clock.");
                WaitForGameplay(*controller_, ctx);
                CheckZeroResume(ctx);
                controller_->OpenPauseMenu(ctx);
                Check(controller_->RewindFromPause(ctx, 4, {}) && controller_->Time() == RhythmTime{4'000'000} &&
                          session_->FinalizedNoteCount() == 0,
                      "Four source measures must ignore meter/BPM duration differences and restore grades.");
                WaitForGameplay(*controller_, ctx);
                Check(musicStarts.back().startPositionMicroseconds == 4'000'000,
                      "Rewind must seek music to the compiled measure start.");
                CheckConfirmedRewindExample(ctx);
                CheckAutomaticFocus(ctx);
                CheckDebugTimeline(ctx);
                CheckRestartHold(ctx);
                CheckFailing(ctx);
                CheckSkip(ctx);
                CheckSkipStress(ctx);
                CheckSkipEdges(ctx);
                CheckRestSkip(ctx);
                CheckRestSkipEdges(ctx);
                CheckRestSkipStress(ctx);
                CheckRecordedReplay(ctx, PlayEndReason::Completed);
                CheckRecordedReplay(ctx, PlayEndReason::Interrupted);
                CheckRewindCountIn(ctx);
                CheckAutoPlaySounds(ctx);
                CheckLocalOffsetKeys(ctx);
                CheckLocalOffsetKeyMatrix(ctx);
                CheckPlayWithoutMusic(ctx);
                CheckUnreadableMusic(ctx);
                CheckLoadingSettings();
                CheckHeldStart(ctx);
                CheckLoadingWait();
                CheckSharedLifecycle(ctx);
                CheckCompletionEscape(ctx);
                CheckOtherInputSource(ctx);
                CheckTransientVoices(ctx);
                CheckMetronomeAcrossSessions(ctx);
                controller_->OpenPauseMenu(ctx);
                controller_->RetryFromPause(ctx);
                CheckRetryFade(*controller_, ctx);
                Check(session_->CanUseHp() && session_->FinalizedNoteCount() == 0,
                      "Retry must start a clean eligible attempt.");
                Check(controller_->CurrentState() == PlayState::Loading, "Retry must re-enter Loading.");
                const auto loadsBefore = clipLoads;
                WaitForGameplay(*controller_, ctx);
                Check(clipLoads == loadsBefore, "Retry must reuse the loaded clips.");
                // Negative pre-roll must schedule source zero in the future,
                // and Rewind must never jump forwards after a long Resume.
                while (controller_->Time() > RhythmTime{3'000'000})
                {
                    controller_->OpenPauseMenu(ctx);
                    Check(controller_->ResumeFromPause(ctx, RhythmDuration{3'000'000}),
                          "Repeated Resume must succeed.");
                    WaitForGameplay(*controller_, ctx);
                }
                controller_->OpenPauseMenu(ctx);
                const auto negativeFrom = controller_->Time();
                Check(controller_->ResumeFromPause(ctx, RhythmDuration{3'000'000}),
                      "Negative pre-roll Resume must succeed.");
                Check(controller_->Time() == negativeFrom - RhythmDuration{3'000'000} &&
                          musicStarts.back().startPositionMicroseconds == 0 &&
                          controller_->CurrentState() == PlayState::Pause,
                      "Negative Resume must preserve source zero while preparing.");
                WaitForGameplay(*controller_, ctx);
                Check(musicSchedules.back() > ctx.audio.DspClock(),
                      "Negative Resume must schedule source zero at future chart zero.");
                controller_->OpenPauseMenu(ctx);
                const auto earlier = controller_->Time();
                Check(controller_->RewindFromPause(ctx, 4, {}) && controller_->Time() == earlier,
                      "Rewind before the first measure must not move the clock forwards.");
                controller_->OpenPauseMenu(ctx);
                controller_->RetryFromPause(ctx);
                CompleteRetryFade(*controller_, ctx);
                WaitForGameplay(*controller_, ctx);
                controller_->OpenPauseMenu(ctx);
                controller_->RetireFromPause();
                Check(controller_->CurrentState() == PlayState::Ending && controller_->ShouldShowResult(),
                      "Retire must enter Ending and prepare one owned result.");
                auto result = controller_->TakeResult();
                Check(!controller_->TakeResult() && !controller_->ShouldShowResult(),
                      "Result ownership must be transferred only once.");
                Check(!controller_->TakeContinuingMusic(), "A retired play hands no music on (its music stops).");
                const auto *taiko = dynamic_cast<const TaikoPlayResult *>(result.get());
                if (!taiko)
                    throw std::runtime_error("Retirement result missing.");
                Check(taiko->summary.processedNotes == 3 && taiko->summary.unprocessedNotes == 0 &&
                      taiko->judgements[5] == 3,
                      "Retire must mark all remaining notes MISS and keep only the new attempt's controls.");
                Check(!taiko->summary.IsCleared() && !taiko->summary.CanUseHp() && taiko->summary.controls.size() == 2,
                      "Retire must mark all remaining notes MISS and keep only the new attempt's controls.");
                phase_ = 2;
            }
            if (phase_ == 2)
            {
                // Render the actual modal once, then finish on the next update.
                if (rendered_)
                {
                    CheckResourceLoadFailure(ctx);
                    verified_ = true;
                    return false;
                }
            }
            return true;
        }
        void Render(const RenderContext &ctx) override
        {
            visuals_.Render(ctx);
            rendered_ = true;
        }
        void OnResize(std::uint32_t w, std::uint32_t h) override
        {
            visuals_.OnResize(w, h);
            if (menu_)
                menu_->OnResize(w, h);
        }
        void Shutdown() noexcept override
        {
            if (menu_)
                menu_->Shutdown();
            if (controller_)
                controller_->Shutdown();
            visuals_.Shutdown();
            playback_.StopAll();
            services_.reset();
        }

      private:
        void CheckAutomaticFocus(const UpdateContext &ctx)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.notes.push_back({.position = {0, {}}, .keyType = 1});
            pattern.notes.push_back({.position = {0, {1, 20}}, .keyType = 2});
            auto loaded = TaikoMode{}.CreateSession(pattern);
            Check(loaded.Succeeded(), "Automatic focus fixture must load.");
            GameplaySessionController controller({"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_,
                                                   false, std::move(loaded.session));
            controller.InitializeSession();
            controller.Start(*services_, RhythmTime{});
            WaitForGameplay(controller, ctx);
            InputState empty;
            const auto started = std::chrono::steady_clock::now();
            while (controller.Session().FinalizedNoteCount() == 0)
            {
                const auto elapsed = std::chrono::steady_clock::now() - started;
                Check(elapsed < std::chrono::seconds{2}, "No-input automatic focus timed out.");
                controller.Update({.001, ctx.totalSeconds + std::chrono::duration<double>(elapsed).count(),
                                   ctx.updateIndex, empty, ctx.audio, {}});
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            const auto *focus = controller.Session().Gear().Lanes().front().CurrentNote();
            const bool focusPending =
                focus && focus->Timing() == RhythmTime{100'000} && focus->State() == NoteState::Pending;
            Check(controller.Session().FinalizedNoteCount() == 1 && focusPending &&
                      std::ranges::any_of(controller.Feedback(),
                                          [](const GameplayFeedback &feedback)
                                          {
                                              const auto *note = std::get_if<GameplayNoteFeedback>(&feedback);
                                              return note != nullptr &&
                                                     std::ranges::any_of(note->result.events,
                                                                         [](const auto &event)
                                                                         { return event.type == NoteEventType::Missed; });
                                          }),
                  "The real controller must miss the late-Bad note and focus the Good next note without any key.");
            controller.Shutdown();
        }

        void CheckDebugTimeline(const UpdateContext &ctx)
        {
            for (const auto rate : {1.0, 1.5})
            {
                PlaySessionOptions options;
                options.play.accelerate = rate;
                auto pattern = Pattern();
                pattern.notes.push_back({.position = {0, {}}, .keyType = 1});
                auto loaded = TaikoMode(options).CreateSession(pattern);
                Check(loaded.Succeeded(), "Debug timeline fixture must load.");
                GameplaySessionController controller({"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_,
                                                       false, std::move(loaded.session));
                controller.InitializeSession();
                controller.Start(*services_, RhythmTime{12'240'000});
                WaitForGameplay(controller, ctx);
                const auto priorNotes = controller.Session().FinalizedNoteCount();
                Check(priorNotes == 1, "The debug rewind fixture must contain one previously missed note.");
                InputState input;
                const auto frame = [&](double seconds = 0.0)
                {
                    controller.Update({seconds, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
                };
                const auto edge = [&](std::uint16_t key, bool down, double seconds = 0.0)
                {
                    InputStateTestAccess::Begin(input);
                    const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                    if (down) InputStateTestAccess::Press(input, key, ticks);
                    else InputStateTestAccess::Release(input, key, ticks);
                    frame(seconds);
                };
                // Running playback advances chart time by Accelerate times the real time,
                // so progress is bounded by the measured time around both clock captures
                // instead of a fixed budget. A scrub moves the clock 250 ms outside it.
                const auto chartMicroseconds = [rate](const auto from, const auto to) {
                    return rate * std::chrono::duration<double, std::micro>(to - from).count();
                };
                const auto beforeRunning = std::chrono::steady_clock::now();
                frame();
                const auto running = controller.Time();
                edge('1', true, .25);
                const auto runningProgress = static_cast<double>((controller.Time() - running).count());
                Check(runningProgress >= 0 &&
                          runningProgress <= chartMicroseconds(beforeRunning, std::chrono::steady_clock::now()) + 1'000,
                      "Timeline controls must not scrub while normal playback is running.");
                edge('1', false);
                const auto samples = sampleStarts;
                InputStateTestAccess::Begin(input);
                const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                InputStateTestAccess::Press(input, VK_F9, ticks);
                InputStateTestAccess::Press(input, 'C', ticks + 1);
                [[maybe_unused]] const auto beforeFrozen = std::chrono::steady_clock::now();
                frame();
                [[maybe_unused]] const auto afterFrozen = std::chrono::steady_clock::now();
                Check(controller.CurrentState() == PlayState::Gameplay && !controller.PauseMenuOpen() &&
                      controller.Session().FinalizedNoteCount() == priorNotes + 1,
                      "A note input after F9 in the same batch must still be judged and play a hit sound.");
                Check(sampleStarts > samples,
                      "A note input after F9 in the same batch must still be judged and play a hit sound.");
                const auto frozen = controller.Time();
                edge(VK_F9, false);
                edge('C', false);
#if defined(_DEBUG)
                InputStateTestAccess::Begin(input);
                frame(.5);
                Check(controller.Time() == frozen, "F9 must freeze the chart clock without opening the menu.");
                edge('1', true, .25);
                Check(controller.Time() == frozen - RhythmDuration{250'000}, "Key 1 must move backwards at 1x.");
                const auto noRepeatedMiss = [&]
                {
                    return std::ranges::none_of(controller.Feedback(), [](const GameplayFeedback &feedback) {
                        const auto *note = std::get_if<GameplayNoteFeedback>(&feedback);
                        return note != nullptr && std::ranges::any_of(note->result.events, [](const auto &event) {
                            return event.type == NoteEventType::Missed;
                        });
                    });
                };
                Check(noRepeatedMiss(), "Rewind must restore expired history without replaying old MISS feedback.");
                InputStateTestAccess::Begin(input);
                frame(.75);
                Check(controller.Time() == frozen - RhythmDuration{1'000'000} &&
                          controller.Session().FinalizedNoteCount() == priorNotes && noRepeatedMiss(),
                      "Holding 1 must keep seeking and restore notes after moving backwards.");
                edge('1', false);
                edge('2', true, .125);
                InputStateTestAccess::Begin(input);
                frame(.875);
                Check(controller.Time() == frozen, "Key 2 must move forward at 1x even with Accelerate enabled.");
                edge('2', false);
                edge('3', true);
                Check(controller.Time() == frozen - RhythmDuration{1000}, "Key 3 must step back exactly 1ms.");
                InputStateTestAccess::Begin(input);
                frame(.4);
                Check(controller.Time() == frozen - RhythmDuration{1000}, "Holding 3 must not repeat the 1ms step.");
                edge('3', false);
                edge('4', true);
                Check(controller.Time() == frozen, "Key 4 must step forward exactly 1ms.");
                edge('4', false);
                InputStateTestAccess::Begin(input);
                const auto both = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                InputStateTestAccess::Press(input, '1', both);
                InputStateTestAccess::Press(input, '2', both);
                frame(.5);
                Check(controller.Time() == frozen, "Holding both continuous-seek keys must cancel out.");
                edge('1', false);
                edge('2', false);
                edge('C', true);
                Check(controller.Session().FinalizedNoteCount() == priorNotes + 1 && controller.Time() == frozen,
                      "A restored note must be playable while the clock stays frozen.");
                edge('C', false);
                edge(VK_F9, true);
                WaitForGameplay(controller, ctx);
                Check(musicStarts.back().startPositionMicroseconds == static_cast<std::uint64_t>(frozen.count()),
                      "F9 resume must align music to the frozen chart position.");
                edge(VK_F9, false);
                edge(VK_F9, true);
                edge(VK_F9, false);
                const auto stopped = controller.Time();
                InputStateTestAccess::Begin(input);
                const auto resumeTicks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                InputStateTestAccess::Press(input, VK_F9, resumeTicks);
                InputStateTestAccess::Press(input, VK_ESCAPE, resumeTicks + 1);
                frame();
                Check(controller.CurrentState() == PlayState::Pause && controller.PauseMenuOpen(),
                      "ESC after F9 in one batch must cancel resume preparation and open the normal menu.");
                edge('2', true, .5);
                Check(controller.Time() == stopped, "Debug seeking must not run inside the ESC menu.");
#else
                for (const auto key : {'1', '2', '3', '4'})
                {
                    edge(static_cast<std::uint16_t>(key), true, .25);
                    edge(static_cast<std::uint16_t>(key), false);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
                InputStateTestAccess::Begin(input);
                const auto beforeLastFrame = std::chrono::steady_clock::now();
                frame(.5);
                // The clock advanced at least for the real time between the two frames
                // and at most for the time around them; a 250 ms seek leaves this range.
                const auto progress = static_cast<double>((controller.Time() - frozen).count());
                const auto lowerBound = chartMicroseconds(afterFrozen, beforeLastFrame) - 1'000;
                const auto upperBound = chartMicroseconds(beforeFrozen, std::chrono::steady_clock::now()) + 1'000;
                Check(progress > 0 && progress >= lowerBound && progress <= upperBound,
                      "Release must ignore F9 and all four debug timeline keys.");
                Check(controller.CurrentState() == PlayState::Gameplay,
                      "Release must ignore F9 and all four debug timeline keys.");
#endif
                controller.Shutdown();
            }
        }

        // A pause-menu Retry restarts only after its screen fade; advance past it in one frame.
        static void CompleteRetryFade(GameplaySessionController &controller, const UpdateContext &ctx)
        {
            InputState empty;
            controller.Update({GameplaySessionController::RetryFadeSeconds, ctx.totalSeconds, ctx.updateIndex, empty,
                               ctx.audio, {}});
        }
        // Retry closes the menu at once, darkens the frozen screen over 0.3s while ignoring input
        // (ESC must not reopen the menu), then restarts and shows the new attempt without a fade.
        static void CheckRetryFade(GameplaySessionController &controller, const UpdateContext &ctx)
        {
            Check(!controller.PauseMenuOpen() && controller.CurrentState() == PlayState::Pause &&
                      controller.ScreenFade() == 0.0,
                  "Retry closes the pause menu and starts its fade from a clear screen.");
            InputState input;
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Press(input, VK_ESCAPE, ctx.audio.CaptureClockSnapshot().performanceCounterTicks);
            controller.Update({GameplaySessionController::RetryFadeSeconds * 0.5, ctx.totalSeconds, ctx.updateIndex,
                               input, ctx.audio, {}});
            Check(std::abs(controller.ScreenFade() - 0.5) < 1e-9 && !controller.PauseMenuOpen() &&
                      controller.CurrentState() == PlayState::Pause,
                  "Halfway through the Retry fade the screen is half black and input is ignored.");
            InputStateTestAccess::Begin(input);
            controller.Update({GameplaySessionController::RetryFadeSeconds * 0.5, ctx.totalSeconds, ctx.updateIndex,
                               input, ctx.audio, {}});
            Check(controller.CurrentState() == PlayState::Loading && controller.ScreenFade() == 0.0,
                  "At the end of the fade the attempt restarts and the new one is shown at once.");
        }

        // The default backquote restart key restarts the attempt only after a half-second hold; a tap, the old
        // R key and a key held on through a restart must leave the attempt running.
        // SKIP: the fixture's first note is 12.25 s in, so Space or the button moves the clock to 10.25 s through the
        // Resume/Rewind seek. Mashing, Space under the menu, ESC or Rewind right after it, the music start, the clock
        // and the first note's judgement time after the move, HP, and the recorded controls.
        void CheckSkip(const UpdateContext &ctx)
        {
            constexpr RhythmTime firstNote{12'250'000}, target{10'250'000};
            auto loaded = TaikoMode(PlaySessionOptions{}).CreateSession(Pattern());
            Check(loaded.Succeeded(), "SKIP fixture must load.");
            GameplaySessionController controller({"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_,
                                                   workers_, false, std::move(loaded.session));
            controller.InitializeSession();
            controller.Start(*services_, RhythmTime{-2'000'000});
            Check(!controller.SkipTarget() && !controller.Skip(ctx), "SKIP waits until the clock runs.");
            WaitForGameplay(controller, ctx);
            Check(controller.SkipTarget() == target, "A first note 12.25 s in offers SKIP to 2 s before it.");
            InputState input;
            const auto frame = [&] { controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}}); };
            const auto press = [&](std::initializer_list<std::uint16_t> keys)
            {
                InputStateTestAccess::Begin(input);
                auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                for (const auto key : keys)
                {
                    InputStateTestAccess::Press(input, key, ticks);
                    InputStateTestAccess::Release(input, key, ++ticks);
                    ++ticks;
                }
                frame();
            };
            const auto resumes = musicResumes;
            // Mashing Space in one batch skips once; the presses after it wait for the seek.
            press({VK_SPACE, VK_SPACE, VK_SPACE});
            Check(controller.CurrentState() == PlayState::Pause && !controller.PauseMenuOpen() &&
                      controller.Time() == target,
                  "Space moves the clock to 2 s before the first note and waits for the music seek, without the menu.");
            press({VK_SPACE});
            Check(controller.Time() == target && !controller.Skip(ctx), "SKIP during its seek does nothing more.");
            WaitForGameplay(controller, ctx);
            Check(musicStarts.back().startPositionMicroseconds == static_cast<std::uint64_t>(target.count()) &&
                      musicResumes == resumes + 1,
                  "The music starts once, at the target.");
            CheckClockAlignment(ctx, target, controller);
            Check(!controller.SkipTarget(), "SKIP is gone once the clock reached its target.");
            press({VK_SPACE});
            Check(controller.CurrentState() == PlayState::Gameplay && controller.Time() >= target,
                  "Space after the target plays on.");
            Check(controller.Session().FinalizedNoteCount() == 0 && controller.Session().CanUseHp() && !controller.HpDisabled(),
                  "SKIP judges nothing and keeps HP and records.");
            // The first note after the move is judged against the music: press when the clock reaches it.
            InputState empty;
            while (controller.Time() < firstNote)
                controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, empty, ctx.audio, {}});
            InputStateTestAccess::Begin(input);
            const auto hitTicks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
            InputStateTestAccess::Press(input, 'C', hitTicks);
            frame();
            const auto expectedError = ScheduledChartTime(ctx, target, hitTicks) - firstNote;
            const auto hit = std::ranges::find_if(controller.Feedback(), [](const GameplayFeedback &feedback) {
                const auto *note = std::get_if<GameplayNoteFeedback>(&feedback);
                return note != nullptr && std::ranges::any_of(note->result.events, [](const auto &event) {
                    return event.type == NoteEventType::HitAccepted;
                });
            });
            Check(hit != controller.Feedback().end(), "The first note after SKIP takes the hit.");
            const auto &events = std::get<GameplayNoteFeedback>(*hit).result.events;
            const auto accepted = std::ranges::find(events, NoteEventType::HitAccepted, &NoteEvent::type);
            const auto errorGap = accepted->judgement.signedError - expectedError;
            Check(errorGap >= RhythmDuration{-5'000} && errorGap <= RhythmDuration{5'000} &&
                      controller.Session().FinalizedNoteCount() == 1,
                  "After SKIP the first note's judgement time follows the music start.");
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Release(input, 'C', ctx.audio.CaptureClockSnapshot().performanceCounterTicks);
            frame();
            // Rewind goes back before the target: SKIP is offered again, and Space with ESC in one batch skips and
            // then opens the menu at the target.
            controller.OpenPauseMenu(ctx);
            Check(controller.RewindFromPause(ctx, 4, {}) && controller.Time() == RhythmTime{8'250'000} &&
                      controller.Session().FinalizedNoteCount() == 0,
                  "Rewind after SKIP restores the note it judged.");
            WaitForGameplay(controller, ctx);
            Check(controller.SkipTarget() == target, "SKIP is offered again after Rewind went back before its target.");
            // Under the pause menu neither Space nor the button moves the clock.
            controller.OpenPauseMenu(ctx);
            const auto paused = controller.Time();
            press({VK_SPACE});
            Check(!controller.SkipTarget() && !controller.Skip(ctx) && controller.Time() == paused,
                  "SKIP does nothing under the pause menu.");
            Check(controller.ResumeFromPause(ctx, RhythmDuration{}), "Resume from the menu.");
            WaitForGameplay(controller, ctx);
            press({VK_SPACE, VK_ESCAPE});
            Check(controller.PauseMenuOpen() && controller.Time() == target,
                  "ESC right after SKIP opens the menu at the target.");
            Check(controller.RewindFromPause(ctx, 4, {}) && controller.Time() == RhythmTime{6'250'000},
                  "Rewind from the menu right after SKIP.");
            WaitForGameplay(controller, ctx);
            // The button skips at this frame's clock like the key.
            Check(controller.Skip(ctx) && controller.Time() == target, "The SKIP button moves to the same target.");
            WaitForGameplay(controller, ctx);
            controller.OpenPauseMenu(ctx);
            controller.RetireFromPause();
            const auto result = controller.TakeResult();
            if (!result)
                throw std::runtime_error("SKIP fixture must end with a result.");
            const auto &controls = result->Summary().controls;
            const auto skips = std::ranges::count(controls, PlayControlType::Skip, &PlayControlEvent::type);
            const auto skipToTarget = [target](const PlayControlEvent &control) {
                if (control.type != PlayControlType::Skip)
                    return true;
                return control.to == target && control.from < target && !control.pauseMenuShown;
            };
            Check(skips == 3 && std::ranges::all_of(controls, skipToTarget),
                  "Each SKIP records one Skip control from its press time to the target, without the menu.");
            controller.Shutdown();
        }
        // A play of a chart file on the running game clock, from Loading to its record: a key held since before the
        // clock started, a local offset change, taps at whatever time the frame gives, ESC inside a held Buzz, keys
        // that change under the menu, Resume with a lead-in, Rewind, then the end or Retire. The record saved from
        // its result must hold a replay that judges to exactly that record.
        void CheckRecordedReplay(const UpdateContext &ctx, const PlayEndReason reason)
        {
            const ScopedTestFolder folder(std::filesystem::temp_directory_path(), L"YOUMU-real-replay");
            const auto chart = folder.Path() / "real.ymp", database = folder.Path() / "data" / "plays.sqlite3";
            // 120 BPM: Don 0 s, Kat 0.5 s, a Don Buzz 1.0-2.0 s, Don 2.5 s, Kat 3.0 s.
            std::ofstream(chart, std::ios::binary)
                << "Version: 1\nPattern Name: Real\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n1/4,2,0\n1/2,"
                << static_cast<int>(TaikoNoteType::Buzz) << ",1,,Action=Don,TickDivision=16\n--\n0/1,"
                << static_cast<int>(TaikoNoteType::Buzz) << ",2\n1/4,1,0\n1/2,2,0\n";
            GameplayLaunchRequest request{chart, {}, "probe-music.mp3", "Taiko"};
            request.globalOffsetMs = 7;
            request.localOffsetMs = -4;
            request.playOptions.accelerate = 1.1;
            GameplaySessionController controller(request, playback_, skins_, workers_, false);
            controller.InitializeSession();
            Check(controller.SessionReady(), "The replay chart must open from its file.");
            PlayHp gauge = CreateSessionHp(controller.Session());
            controller.SetHp(&gauge);
            constexpr std::uint16_t Don = 'C', OtherDon = 'M', Kat = 'D';
            KeyedPlay play(controller, ctx);
            InputState &input = play.Input();
            const auto now = [&play] { return play.Ticks(); };
            const auto frame = [&play](const double seconds = 0.0) { play.Frame(seconds); };
            const auto runUntil = [&play](const std::int64_t milliseconds) { play.RunUntil(milliseconds); };
            const auto edge = [&play](const std::uint16_t key, const bool down) { play.Edge(key, down); };
            const auto tap = [&play](const std::uint16_t key, const std::int64_t milliseconds) { play.Tap(key, milliseconds); };
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Press(input, OtherDon, now()); // Down before the clock runs: never judged, only held.
            controller.Start(*services_, RhythmTime{-400'000});
            WaitForGameplay(controller, ctx);
            edge(VK_OEM_PLUS, true);
            edge(VK_OEM_PLUS, false);
            Check(controller.LocalOffsetChanged(), "The local offset moves before the first note.");
            tap(Don, -10);
            tap(Kat, 520);
            runUntil(990);
            edge(Don, true); // The Buzz head; from here both Don keys are down.
            runUntil(1'300);
            edge(Don, false); // The ticks go on with the key held since Loading.
            runUntil(1'500);
            {
                // ESC and a release right after it in one batch: the release is not judged.
                InputStateTestAccess::Begin(input);
                const auto ticks = now();
                InputStateTestAccess::Press(input, VK_ESCAPE, ticks);
                InputStateTestAccess::Release(input, OtherDon, ticks + 1);
                frame();
            }
            Check(controller.PauseMenuOpen(), "ESC inside the Buzz opens the menu.");
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Release(input, VK_ESCAPE, now());
            frame();
            Check(controller.ResumeFromPause(ctx, RhythmDuration{500'000}), "Resume with a lead-in.");
            WaitForGameplay(controller, ctx);
            runUntil(1'700);
            controller.OpenPauseMenu(ctx);
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Press(input, Don, now()); // Goes down under the menu.
            frame();
            Check(controller.RewindFromPause(ctx, 1, {}) && controller.Time() == RhythmTime{3'000},
                  "Rewind to the first measure, 3 ms in by the compiled offset.");
            WaitForGameplay(controller, ctx);
            tap(Kat, 480);
            runUntil(1'600);
            edge(Don, false);
            if (reason == PlayEndReason::Interrupted)
            {
                controller.OpenPauseMenu(ctx);
                controller.RetireFromPause();
            }
            else
            {
                tap(Don, 2'490);
                tap(Kat, 3'040);
                runUntil(3'300);
                InputStateTestAccess::Begin(input);
                frame(3.0);
            }
            const auto result = controller.TakeResult();
            controller.Shutdown();
            if (!result)
                throw std::runtime_error("The replay play must end with a result.");
            const auto &summary = result->Summary();
            Check(summary.endReason == reason && summary.replay.has_value(), "The finished play keeps its replay.");
            Check(summary.replay->localOffsetChange == RhythmDuration{5'000}, "The replay keeps the offset change.");
            const PlayRecord record = RecordedWithReplay(*result, chart, database);
            CheckReplayOnTheClock(ctx, request, record, *result);
            CheckReplayOffsets(ctx, request, record, *result);
            auto opened = OpenRecordReplay(record, std::nullopt, {});
            Check(opened && std::holds_alternative<OpenedReplay>(*opened), "The record's replay must open.");
            static_cast<void>(CheckReplaySounds(ctx, request, std::get<OpenedReplay>(std::move(*opened))));
            std::printf("Real replay: %zu steps, %zu bytes, score %u, %zu controls\n", summary.replay->log.Steps().size(),
                        record.replay->data.size(), summary.score, summary.controls.size());
        }
        // Rewind with a Resume value: the clock and the music go back that much before the measure it rewinds to, as a
        // Resume from there would, judging nothing again. Its keys count for nothing after a Rewind into that stretch,
        // the clock never goes before where a Rewind can go, and the record's replay judges to the same result.
        void CheckRewindCountIn(const UpdateContext &ctx)
        {
            const ScopedTestFolder folder(std::filesystem::temp_directory_path(), L"YOUMU-rewind-count-in");
            const auto chart = folder.Path() / "rewind.ymp", database = folder.Path() / "data" / "plays.sqlite3";
            // Measures of 500 ms at 480 BPM, of 1 s from the fifth (240 BPM): starts 0, 0.5, 1, 1.5, 2, 3, 4 s. A Don
            // at each of the first five and the last, a Don Buzz from 2.5 to 3.5 s across the sixth's start.
            std::ofstream(chart, std::ios::binary)
                << "Version: 1\nPattern Name: Rewind\nMode: Taiko\nBase BPM: 480\n[Time Signature]\n--\n--\n--\n--\n"
                   "0/1,#bpm 240\n[Pattern]\n0/1,1,0\n--\n0/1,1,0\n--\n0/1,1,0\n--\n0/1,1,0\n--\n0/1,1,0\n1/2,"
                << static_cast<int>(TaikoNoteType::Buzz) << ",1,,Action=Don,TickDivision=8\n--\n1/2,"
                << static_cast<int>(TaikoNoteType::Buzz) << ",2\n--\n0/1,1,0\n";
            GameplayLaunchRequest request{chart, {}, "probe-music.mp3", "Taiko"};
            constexpr double Rate = 1.25; // Chart times are the same at any rate.
            request.playOptions.accelerate = Rate;
            GameplaySessionController controller(request, playback_, skins_, workers_, false);
            controller.InitializeSession();
            Check(controller.SessionReady(), "The rewind chart must open from its file.");
            PlayHp gauge = CreateSessionHp(controller.Session());
            controller.SetHp(&gauge);
            constexpr std::uint16_t Don = 'C';
            constexpr RhythmTime Start{-400'000};
            constexpr RhythmDuration Half{500'000}, Longest{3'000'000};
            KeyedPlay play(controller, ctx);
            const auto finalized = [&controller] { return controller.Session().FinalizedNoteCount(); };
            const auto music = [] { return musicStarts.back().startPositionMicroseconds; };
            const auto rewind = [&](const std::size_t measures, const RhythmDuration leadIn, const RhythmTime to,
                                    const std::size_t notes, const char *message)
            {
                controller.OpenPauseMenu(ctx);
                Check(controller.RewindFromPause(ctx, measures, leadIn) && controller.Time() == to &&
                          finalized() == notes,
                      message);
                WaitForGameplay(controller, ctx);
                Check(music() == static_cast<std::uint64_t>(std::max(to, RhythmTime{}).count()),
                      "The music must start where the rewound clock does.");
                CheckClockAlignment(ctx, to, controller, Rate);
            };
            controller.Start(*services_, Start);
            WaitForGameplay(controller, ctx);
            // Retry in a count-in starts over: the clock at the start wait and nothing judged.
            play.Tap(Don, 5);
            play.RunUntil(600);
            rewind(1, Longest, Start, 0, "A count-in before the first measure stops at the start wait.");
            controller.OpenPauseMenu(ctx);
            controller.RetryFromPause(ctx);
            CompleteRetryFade(controller, ctx);
            Check(controller.Time() == Start && finalized() == 0 && !controller.HpDisabled(), "Retry starts over.");
            WaitForGameplay(controller, ctx);
            for (const std::int64_t note : {0, 500, 1'000, 1'500, 2'000})
                play.Tap(Don, note + 5);
            play.RunUntil(2'505);
            play.Edge(Don, true);
            play.RunUntil(3'300);
            play.Edge(Don, false);
            play.Tap(Don, 4'005);
            play.RunUntil(4'100);
            Check(finalized() == 7, "Every note of the chart is judged.");
            rewind(1, Half, RhythmTime{2'500'000}, 5, "Half a second before the measure the Buzz is held through.");
            const auto ticks = [&controller]
            { return controller.Session().Gear().Lanes().front().Notes()[5].ProcessedTickCount(); };
            const auto ticksBefore = ticks();
            play.RunUntil(2'950);
            Check(finalized() == 5 && ticks() == ticksBefore, "The count-in judges nothing again.");
            // The three-second value from 3 s: to 0 s. A key 20 ms before the note at 1.5 s, judged already.
            play.RunUntil(4'100);
            rewind(1, Longest, RhythmTime{}, 5, "Three seconds before the sixth measure.");
            play.Tap(Don, 1'480);
            play.RunUntil(2'100);
            Check(finalized() == 5, "Notes judged before the rewound measure stay judged in the count-in.");
            rewind(1, Half, RhythmTime{1'000'000}, 3,
                   "A key of the count-in must not judge the note a Rewind into it brings back.");
            play.RunUntil(1'100);
            rewind(1, {}, RhythmTime{500'000}, 1, "A zero-second value rewinds to the measure start itself.");
            play.RunUntil(600);
            rewind(4, Half, Start, 0, "Half a second before the first measure stops at the start wait.");
            rewind(1, Longest, Start, 0, "Before the first measure a Rewind goes to the start wait and no earlier.");
            // A Resume goes before the start wait; a Rewind then keeps the clock where it is.
            controller.OpenPauseMenu(ctx);
            Check(controller.ResumeFromPause(ctx, Longest), "Resume before the start wait.");
            WaitForGameplay(controller, ctx);
            controller.OpenPauseMenu(ctx);
            const auto early = controller.Time();
            Check(early < Start && controller.RewindFromPause(ctx, 1, Half) && controller.Time() == early,
                  "A Rewind never moves the clock before the earliest it was already at.");
            // Esc while the count-in is being prepared stays at its start; Rewind from there goes on as usual.
            WaitForGameplay(controller, ctx);
            play.Tap(Don, 5);
            play.Tap(Don, 505);
            play.RunUntil(1'100);
            controller.OpenPauseMenu(ctx);
            Check(controller.RewindFromPause(ctx, 1, Half) && controller.Time() == RhythmTime{},
                  "Half a second before the second measure.");
            InputStateTestAccess::Begin(play.Input());
            InputStateTestAccess::Press(play.Input(), VK_ESCAPE, play.Ticks());
            play.Frame();
            Check(controller.PauseMenuOpen() && controller.Time() == RhythmTime{},
                  "Esc while a count-in is prepared opens the menu at its start.");
            InputStateTestAccess::Begin(play.Input());
            InputStateTestAccess::Release(play.Input(), VK_ESCAPE, play.Ticks());
            play.Frame();
            Check(controller.ResumeFromPause(ctx, {}), "Resume from the start of the count-in.");
            WaitForGameplay(controller, ctx);
            play.Tap(Don, 505);
            controller.OpenPauseMenu(ctx);
            controller.RetireFromPause();
            const auto result = controller.TakeResult();
            controller.Shutdown();
            if (!result)
                throw std::runtime_error("The rewound play must end with a result.");
            const auto &summary = result->Summary();
            Check(summary.pauseMenuUsed && !summary.IsCleared() && !summary.CanUseHp(),
                  "A rewound play counts neither for clears nor HP.");
            // The first Rewind of the second attempt, and the count-in it recorded as a Resume from the measure.
            const auto first = std::ranges::find(summary.controls, PlayControlType::Rewind, &PlayControlEvent::type);
            Check(first != summary.controls.end() && first->to == RhythmTime{3'000'000},
                  "A Rewind is recorded with the measure it went back to.");
            const auto &countIn = *std::next(first);
            Check(countIn.type == PlayControlType::Resume && countIn.from == first->to &&
                      countIn.to == RhythmTime{2'500'000},
                  "A count-in is recorded as a Resume from that measure.");
            static_cast<void>(RecordedWithReplay(*result, chart, database));
        }
        // The record's replay on the running game clock, as the replay screen plays it: to the end it gives the record's
        // score, and stopping, going elsewhere and another speed change the clock but never what a time shows.
        void CheckReplayOnTheClock(const UpdateContext &ctx, const GameplayLaunchRequest &request,
                                   const PlayRecord &record, const IPlayResult &recorded)
        {
            const auto open = [&record]
            {
                auto opened = OpenRecordReplay(record, std::nullopt, {});
                Check(opened && std::holds_alternative<OpenedReplay>(*opened), "The record's replay must open.");
                return std::get<OpenedReplay>(std::move(*opened));
            };
            auto shown = open();
            ReplayPlayback shownPlayback(shown.script.steps);
            auto opened = open();
            const auto start = opened.script.start, end = opened.script.end;
            GameplaySessionController controller(
                request, playback_, skins_, workers_, false, std::move(opened.session),
                MakeReplayInput(opened.script));
            controller.InitializeSession();
            PlayHp gauge = CreateSessionHp(controller.Session());
            controller.SetHp(&gauge);
            controller.SetMusicLead(ReplayMusicLead(request, opened.script));
            const InputState none;
            const auto frame = [&]
            { controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, none, ctx.audio, {}}); };
            const auto checkShown = [&](const char *message)
            {
                shownPlayback.MoveTo(*shown.session, controller.Time());
                const auto &played = controller.Session();
                const auto expected = shown.session->Statistics(), actual = played.Statistics();
                const bool counts = expected.combo == actual.combo && expected.judgements == actual.judgements;
                Check(counts && played.Score() == shown.session->Score(), message);
                Check(controller.Keys().held == shownPlayback.HeldKeys(), message);
            };
            const auto runFor = [&](const std::chrono::milliseconds time)
            {
                const auto until = std::chrono::steady_clock::now() + time;
                while (std::chrono::steady_clock::now() < until && !controller.ShouldShowResult())
                {
                    frame();
                    std::this_thread::sleep_for(std::chrono::milliseconds{2});
                }
            };
            controller.Start(*services_, start);
            WaitForGameplay(controller, ctx);
            runFor(std::chrono::milliseconds{500});
            checkShown("A replay on the clock shows what the attempt had at that time.");

            controller.Stop(ctx);
            const auto stopped = controller.Time();
            runFor(std::chrono::milliseconds{60});
            Check(controller.Time() == stopped && !controller.PauseMenuOpen(),
                  "A stopped replay stands still, with no menu.");
            // Every place of the bar, stopped: the far end and back, in consecutive frames.
            const auto voices = playback_.PlaybackCount();
            for (int i = 0; i < 100; ++i)
            {
                const auto target = i % 2 == 0 ? end - RhythmDuration{i * 9'000} : start + RhythmDuration{i * 13'000};
                controller.MoveTo(ctx, target, false);
                frame();
                Check(controller.Time() == target && controller.CurrentState() == PlayState::Pause,
                      "A stopped replay goes to the place asked for and stays stopped.");
                checkShown("Every place shows the attempt's state there.");
            }
            Check(playback_.PlaybackCount() <= voices + 1, "Going elsewhere a hundred times leaves no voices behind.");

            constexpr double Fast = 2.0;
            controller.SetSpeed(ctx, Fast);
            controller.MoveTo(ctx, start, true);
            Check(controller.Time() == start, "Going back to the start while it plays.");
            WaitForGameplay(controller, ctx);
            const auto from = controller.Time();
            const auto begin = std::chrono::steady_clock::now();
            runFor(std::chrono::milliseconds{600});
            const std::chrono::duration<double> wall = std::chrono::steady_clock::now() - begin;
            const double moved = std::chrono::duration<double>(controller.Time() - from).count();
            const double rate = moved / wall.count(), expectedRate = Fast * request.playOptions.accelerate;
            Check(std::abs(rate - expectedRate) < expectedRate * 0.15,
                  "Speed 2 runs twice as fast as the original play.");
            checkShown("Another speed shows the same states.");

            controller.SetSpeed(ctx, 1.0);
            WaitForGameplay(controller, ctx);
            for (int i = 0; i < 1000 && !controller.ShouldShowResult(); ++i)
                runFor(std::chrono::milliseconds{10});
            Check(controller.ShouldShowResult() && controller.Time() >= end, "The replay ends at the attempt's end.");
            const auto again = controller.TakeResult();
            Check(again && again->Summary().endReason == recorded.Summary().endReason,
                  "It ends the way the attempt did.");
            Check(again->Summary().maximumCombo == recorded.Summary().maximumCombo, "It ends with the maximum combo.");
            const bool completed = recorded.Summary().endReason == PlayEndReason::Completed;
            Check(!completed || again->Summary().score == recorded.Summary().score, "It ends with the recorded score.");
            Check(controller.TakeContinuingMusic().has_value() == completed,
                  "Only a completed play's music goes on after its replay.");
            Check(!controller.LocalOffsetChanged(), "A replay never changes the local offset.");
            controller.Shutdown();
        }
        // Where each run of the clock was anchored, told by the controller (IGameplayTimingProbe).
        struct AnchorProbe final : IGameplayTimingProbe
        {
            AudioClockSnapshot anchor;
            RhythmTime time{};
            double rate{1.0};
            std::size_t immediate{};
            void OnClockAnchored(const AudioClockSnapshot &clock, const RhythmTime timeline, const double playbackRate) noexcept override
            {
                anchor = clock;
                time = timeline;
                rate = playbackRate;
            }
            void OnGameplayClock(const AudioClockSnapshot &, RhythmTime) noexcept override {}
            void BeforeImmediateCues(const std::span<const AudioCueRequest> cues) noexcept override { immediate += cues.size(); }
            void AfterImmediateCues(std::span<const AudioCueRequest>) noexcept override {}
        };
        // The sounds of a recorded play on the running clock. However it is stopped, moved, sped up or shifted by the
        // offset keys, each run between two moves plays exactly the recorded sounds of its stretch, once each, at their
        // times to the sample.
        // Returns how many sounds the runs had.
        std::size_t CheckReplaySounds(const UpdateContext &ctx, const GameplayLaunchRequest &request, OpenedReplay replay)
        {
            struct Recorded
            {
                std::string sound; // With its bus: what the router may merge.
                RhythmTime time;
            };
            std::vector<Recorded> recorded;
            for (const auto &cue : replay.script.cues)
                recorded.push_back({std::string(cue.sound.View()) + '/' + std::string(cue.bus.View()), cue.timelineTime});
            const auto start = replay.script.start, end = replay.script.end;
            AnchorProbe probe;
            auto launch = request;
            launch.timingProbe = &probe;
            GameplaySessionController controller(launch, playback_, skins_, workers_, false, std::move(replay.session),
                                                 MakeReplayInput(replay.script));
            controller.InitializeSession();
            PlayHp gauge = CreateSessionHp(controller.Session());
            controller.SetHp(&gauge);
            const InputState none;
            const auto runUntil = [&](const RhythmTime until)
            {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
                while (controller.Time() < until && !controller.ShouldShowResult())
                {
                    Check(std::chrono::steady_clock::now() < deadline, "The replay stalled.");
                    controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, none, ctx.audio, {}});
                    playback_.Update();
                    std::this_thread::sleep_for(std::chrono::milliseconds{2});
                }
            };
            // A place in the replay, short of its end: a retired attempt ends early.
            const auto place = [end](const std::int64_t milliseconds)
            { return std::min(RhythmTime{milliseconds * 1000}, end - RhythmDuration{100'000}); };
            std::size_t from = samplePlays.size();
            // Call right after the run was stopped: its sounds are the recorded ones from its start to where the mixer
            // was, moved by `shift` when the offset keys moved the chart meanwhile.
            const auto checkRun = [&](const char *const what, const RhythmDuration shift = {})
            {
                const auto mixed = ctx.audio.DspClock();
                const double frames = probe.anchor.sampleRate / (1e6 * probe.rate);
                const auto clockOf = [&](const RhythmTime at)
                { return static_cast<double>(probe.anchor.dspClock) + static_cast<double>((at + shift - probe.time).count()) * frames; };
                // A stop and this read are a few mixer blocks apart: what falls between is not judged.
                constexpr double Edge = 4'096;
                std::vector<double> heard, wanted;
                for (std::size_t index = from; index < samplePlays.size(); ++index)
                {
                    const auto &sample = samplePlays[index];
                    Check(sample.clock.has_value(), "No sound of a replay starts at once.");
                    if (sample.Heard() && static_cast<double>(*sample.clock) < static_cast<double>(mixed) - Edge)
                        heard.push_back(static_cast<double>(*sample.clock));
                }
                const auto merge = 0.005 * probe.anchor.sampleRate;
                std::map<std::string, double> last;
                for (const auto &[sound, at] : recorded)
                {
                    const double clock = clockOf(at);
                    if (at + shift < probe.time || clock >= static_cast<double>(mixed) - Edge)
                        continue;
                    const auto before = last.find(sound);
                    if (before != last.end() && clock < before->second + merge)
                        continue;
                    last.insert_or_assign(sound, clock);
                    wanted.push_back(clock);
                }
                std::ranges::sort(heard);
                std::ranges::sort(wanted);
                const bool same = std::ranges::equal(heard, wanted, [](const double a, const double b) { return std::abs(a - b) <= 1.0; });
                if (!same)
                    std::fprintf(stderr, "%s: %zu heard, %zu recorded\n", what, heard.size(), wanted.size());
                Check(same, what);
                from = samplePlays.size();
                return heard.size();
            };

            controller.Start(*services_, start);
            WaitForGameplay(controller, ctx);
            // Before the first note the offset keys move the notes against the music, waiting sounds with them.
            // Both charts begin at 0 s; what remains of a rewound attempt may sound first long after that.
            runUntil(std::max(start + RhythmDuration{100'000}, RhythmTime{-300'000}));
            const auto waiting = std::ranges::count_if(samplePlays.begin() + static_cast<std::ptrdiff_t>(from), samplePlays.end(),
                                                       [](const SampleStart &sample) { return !sample.stoppedAt; });
            Check(waiting > 0 || recorded.front().time > RhythmTime{100'000}, "The first sounds wait on the mixer's clock when the offset moves.");
            RhythmDuration shift{};
            for (const std::int32_t step : {40, -15, 20, -40, 25})
            {
                Check(controller.AdjustLocalOffset(step), "The offset moves before the first note.");
                shift += GameplaySessionController::LocalOffsetOf(step);
                runUntil(controller.Time() + RhythmDuration{10'000});
            }
            runUntil(place(1'400));
            controller.Stop(ctx);
            std::size_t sounds = checkRun("From the start, with the offset moved five times.", shift);

            // Stopped inside the Buzz and on again, back over it, ahead, at twice the speed.
            controller.Continue(ctx);
            WaitForGameplay(controller, ctx);
            runUntil(place(1'700));
            controller.Stop(ctx);
            sounds += checkRun("After a stop in the middle of a held note.");
            controller.MoveTo(ctx, RhythmTime{900'000}, true);
            WaitForGameplay(controller, ctx);
            runUntil(place(1'300));
            controller.Stop(ctx);
            sounds += checkRun("After a move back.");
            controller.SetSpeed(ctx, 2.0);
            controller.MoveTo(ctx, RhythmTime{1'200'000}, true);
            WaitForGameplay(controller, ctx);
            runUntil(place(2'700));
            controller.Stop(ctx);
            sounds += checkRun("After a move, at twice the speed.");
            controller.SetSpeed(ctx, 0.5);
            controller.Continue(ctx);
            WaitForGameplay(controller, ctx);
            runUntil(place(2'800));
            controller.Stop(ctx);
            sounds += checkRun("At half the speed.");
            Check(probe.immediate == 0, "No sound of a replay is played by its steps.");
            // Moves faster than any sound: nothing waits on, and nothing is left at the end.
            for (int round = 0; round < 200; ++round)
            {
                controller.MoveTo(ctx, start + RhythmDuration{(end - start).count() * (round % 20) / 20}, true);
                controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, none, ctx.audio, {}});
            }
            controller.Stop(ctx);
            for (std::size_t index = from; index < samplePlays.size(); ++index)
                Check(samplePlays[index].stoppedAt.has_value(), "A move stops every sound of the place it leaves.");
            controller.Shutdown();
            return sounds;
        }
        // The same for an auto play, whose chart has a sound every few milliseconds: Buzz ticks 7.8 ms apart (closer
        // than the merge at twice the speed) and both hands of a big note at once.
        void CheckAutoPlaySounds(const UpdateContext &ctx)
        {
            const ScopedTestFolder folder(std::filesystem::temp_directory_path(), L"YOUMU-auto-sounds");
            const auto chart = folder.Path() / "auto.ymp";
            // 120 BPM: Don 0 s, a big Don 0.5 s, a Don Buzz 1.0-2.0 s, Don 2.5 s, Kat 3.0 s.
            std::ofstream(chart, std::ios::binary)
                << "Version: 1\nPattern Name: Auto\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n1/4,"
                << static_cast<int>(TaikoNoteType::BigDon) << ",0\n1/2," << static_cast<int>(TaikoNoteType::Buzz)
                << ",1,,Action=Don,TickDivision=256\n--\n0/1," << static_cast<int>(TaikoNoteType::Buzz)
                << ",2\n1/4,1,0\n1/2,2,0\n";
            GameplayLaunchRequest request{chart, {}, "probe-music.mp3", "Taiko"};
            request.playOptions.accelerate = 1.1;
            PlaySessionOptions options;
            options.play = request.playOptions;
            options.play.autoPlay = true;
            const TaikoMode mode(options);
            auto judged = mode.LoadSession(chart), playing = mode.LoadSession(chart);
            Check(judged.Succeeded() && playing.Succeeded(), "The auto play chart opens.");
            auto launch = OpenAutoPlay(mode, *judged.session, std::move(playing.session));
            Check(launch.has_value(), "Taiko plays itself.");
            const auto sounds = CheckReplaySounds(ctx, request, std::move(launch->replay));
            std::printf("Auto play on the clock: %zu sounds at their times over five runs\n", sounds);
            Check(sounds > 100, "The runs were full of sounds.");
        }
        // The record's replay with the player's offsets of today, as the replay screen plays it (as osu! does): the music
        // is lined up with them, not with the recorded ones (nor the local offset change the attempt made), so +30 ms
        // global or local puts the hit sounds 30 ms later against the music. A play made with +30 ms for the audio's input
        // lag and watched at 0 (the global offset taken back by 30) gets its hits back on the beat, not 30 ms late. The
        // steps keep their recorded times: every run ends with exactly the record's judgements, combo, accuracy and score.
        void CheckReplayOffsets(const UpdateContext &ctx, const GameplayLaunchRequest &recordedRequest,
                                const PlayRecord &record, const IPlayResult &recorded)
        {
            Check(record.globalOffset == recordedRequest.CompiledOffset(), "The record keeps the offset it compiled.");
            auto later = recordedRequest;
            later.globalOffsetMs += 30;
            CheckReplayOffset(ctx, later, record, recorded, RhythmDuration{30'000}, false);
            later = recordedRequest;
            later.localOffsetMs += 30;
            CheckReplayOffset(ctx, later, record, recorded, RhythmDuration{30'000}, true);
            later = recordedRequest;
            later.globalOffsetMs -= 30;
            CheckReplayOffset(ctx, later, record, recorded, RhythmDuration{-30'000}, false);
            CheckReplayOffset(ctx, recordedRequest, record, recorded, RhythmDuration{}, false);
        }
        // One run of CheckReplayOffsets with the offsets of now, whose music must lead chart time by lead. With keys,
        // the local offset keys are passed on the way the replay screen does: before the first note they move the offset
        // of now by a play's steps, and the music and the chart clock with it. A short stress presses them 200 more times.
        void CheckReplayOffset(const UpdateContext &ctx, const GameplayLaunchRequest &now, const PlayRecord &record,
                               const IPlayResult &recorded, const RhythmDuration lead, const bool keys)
        {
            auto opened = OpenRecordReplay(record, std::nullopt, {});
            Check(opened && std::holds_alternative<OpenedReplay>(*opened), "The record's replay must open.");
            auto replay = std::get<OpenedReplay>(std::move(*opened));
            const auto start = replay.script.start, end = replay.script.end;
            const auto musicLead = ReplayMusicLead(now, replay.script);
            GameplaySessionController controller(
                now, playback_, skins_, workers_, false, std::move(replay.session),
                MakeReplayInput(replay.script));
            controller.InitializeSession();
            PlayHp gauge = CreateSessionHp(controller.Session());
            controller.SetHp(&gauge);
            controller.SetMusicLead(musicLead);
            Check(controller.MusicLead() == lead, "The replay's music is lined up with the offsets of now.");
            InputState input;
            const auto ticks = [&] { return ctx.audio.CaptureClockSnapshot().performanceCounterTicks; };
            // One press of key with modifier held (0 for none), passed on the way the replay screen does.
            const auto press = [&](const std::uint16_t modifier, const std::uint16_t key)
            {
                InputStateTestAccess::Begin(input);
                if (modifier != 0)
                    InputStateTestAccess::Press(input, modifier, ticks());
                InputStateTestAccess::Press(input, key, ticks());
                InputStateTestAccess::Release(input, key, ticks());
                controller.ProcessLocalOffsetKeys(input);
                if (modifier != 0)
                    InputStateTestAccess::Release(input, modifier, ticks());
            };
            const auto base = controller.LocalOffsetMs();
            Check(base == now.localOffsetMs, "A replay's local offset starts from the one of now.");
            const auto moved = keys ? 24 : 0;
            controller.Start(*services_, start);
            if (keys)
            {
                press(0, VK_OEM_PLUS);
                Check(controller.LocalOffsetMs() == base + 5, "+ moves a replay's local offset by 5 ms while it loads.");
            }
            WaitForGameplay(controller, ctx);
            if (keys)
            {
                Check(controller.CanAdjustLocalOffset(), "The replay runs before its first note.");
                const auto before = controller.Time();
                press(VK_LSHIFT, VK_ADD);
                Check(controller.LocalOffsetMs() == base + 25 && controller.Time() == before - RhythmDuration{20'000},
                      "Shift with the numeric pad's + moves it by 20 ms, and the chart clock back by as much.");
                press(VK_RCONTROL, VK_OEM_MINUS);
                Check(controller.LocalOffsetMs() == base + 24, "Ctrl with - moves it back by 1 ms.");
                const auto revision = controller.LocalOffsetRevision();
                for (int i = 0; i < 200; ++i)
                    press(0, i % 2 == 0 ? VK_SUBTRACT : VK_OEM_PLUS);
                Check(controller.LocalOffsetMs() == base + 24 && controller.LocalOffsetRevision() == revision + 200,
                      "Every one of 200 more presses moves it.");
            }
            Check(controller.MusicLead() == lead + GameplaySessionController::LocalOffsetOf(moved),
                  "Each local offset change moves the music further.");
            const InputState none;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{15};
            while (!controller.ShouldShowResult())
            {
                Check(std::chrono::steady_clock::now() < deadline, "A replay with other offsets stalled.");
                controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, none, ctx.audio, {}});
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
            Check(controller.LocalOffsetMs() == base + moved, "After the first note the offset stays as it was left.");
            const auto again = controller.TakeResult();
            Check(again != nullptr, "A replay with other offsets ends with a result.");
            const auto &got = again->Summary(), &want = recorded.Summary();
            Check(got.endReason == want.endReason && got.maximumCombo == want.maximumCombo,
                  "Other offsets end the replay the way the attempt did, with its maximum combo.");
            if (want.endReason == PlayEndReason::Completed)
            {
                const auto counts = again->JudgementCounts(), wanted = recorded.JudgementCounts();
                const bool sameCounts = std::ranges::equal(counts, wanted, [](const auto &a, const auto &b)
                                                           { return a.key == b.key && a.count == b.count; });
                Check(sameCounts && got.processedNotes == want.processedNotes, "It judges every note as recorded.");
                Check(got.accuracy == want.accuracy && got.score == want.score, "Its accuracy and score are the record's.");
            }
            controller.Shutdown();
        }
        // A chart whose only note is at position; started at -2 s and running.
        [[nodiscard]] std::unique_ptr<GameplaySessionController> RunningWithNoteAt(const UpdateContext &ctx,
                                                                                    const MusicalPosition position,
                                                                                    const double accelerate = 1.0)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.notes.push_back({.position = position, .keyType = 1});
            PlaySessionOptions options;
            options.play.accelerate = accelerate;
            auto loaded = TaikoMode(options).CreateSession(pattern);
            Check(loaded.Succeeded(), "SKIP edge fixture must load.");
            auto controller = std::make_unique<GameplaySessionController>(
                GameplayLaunchRequest{"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_, false,
                std::move(loaded.session));
            controller->InitializeSession();
            controller->Start(*services_, RhythmTime{-2'000'000});
            WaitForGameplay(*controller, ctx);
            return controller;
        }
        // The 3 s boundary (a first note at 2.999 s has no SKIP, at 3.000 s it skips to 1 s), Accelerate 1.5 (the target
        // and the music start are chart time), Retry after SKIP (SKIP is offered again and the new attempt's controls
        // start empty) and the menu's Resume with its lead-in after SKIP.
        void CheckSkipEdges(const UpdateContext &ctx)
        {
            // 120 BPM in 4/4: a measure is 2 s, so measure 1 at 999/2000 is 2.999 s and at 1/2 is 3 s.
            auto early = RunningWithNoteAt(ctx, {1, {999, 2000}});
            Check(!early->SkipTarget() && !early->Skip(ctx), "A first note at 2.999 s offers no SKIP.");
            early->Shutdown();
            auto boundary = RunningWithNoteAt(ctx, {1, {1, 2}});
            Check(boundary->SkipTarget() == RhythmTime{1'000'000} && boundary->Skip(ctx) &&
                      boundary->Time() == RhythmTime{1'000'000},
                  "A first note at exactly 3 s skips to 1 s.");
            WaitForGameplay(*boundary, ctx);
            boundary->Shutdown();

            // Accelerate 1.5: the target is 2 s of chart time before the note (1.33 s of real time), and the music
            // starts there; the clock runs 1.5 times faster from it.
            auto fast = RunningWithNoteAt(ctx, {6, {}}, 1.5);
            const RhythmTime fastTarget{10'000'000};
            Check(fast->SkipTarget() == fastTarget && fast->Skip(ctx) && fast->Time() == fastTarget,
                  "With Accelerate 1.5 SKIP moves to 2 s of chart time before the first note.");
            WaitForGameplay(*fast, ctx);
            Check(musicStarts.back().startPositionMicroseconds == static_cast<std::uint64_t>(fastTarget.count()),
                  "With Accelerate 1.5 the music starts at the chart-time target.");
            InputState empty;
            fast->Update({0.0, ctx.totalSeconds, ctx.updateIndex, empty, ctx.audio, {}});
            const auto from = fast->Time();
            const auto before = std::chrono::steady_clock::now();
            std::this_thread::sleep_for(std::chrono::milliseconds{200});
            fast->Update({0.0, ctx.totalSeconds, ctx.updateIndex, empty, ctx.audio, {}});
            const auto real = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - before).count();
            const auto moved = static_cast<double>((fast->Time() - from).count());
            Check(moved >= 1.5 * 200'000 - 5'000 && moved <= 1.5 * real + 5'000,
                  "After SKIP the accelerated clock runs 1.5 times real time.");
            fast->Shutdown();

            // Retry after SKIP: a new attempt from -2 s offers SKIP again and records only its own controls.
            auto retried = RunningWithNoteAt(ctx, {6, {}});
            const RhythmTime target{10'000'000};
            Check(retried->Skip(ctx), "SKIP before Retry.");
            WaitForGameplay(*retried, ctx);
            retried->OpenPauseMenu(ctx);
            retried->RetryFromPause(ctx);
            CompleteRetryFade(*retried, ctx);
            WaitForGameplay(*retried, ctx);
            Check(retried->SkipTarget() == target && retried->Time() < RhythmTime{},
                  "After Retry the new attempt starts before the note and offers SKIP again.");
            retried->OpenPauseMenu(ctx);
            retried->RetireFromPause();
            const auto result = retried->TakeResult();
            if (!result)
                throw std::runtime_error("The retried attempt must end with a result.");
            Check(std::ranges::none_of(result->Summary().controls,
                                       [](const PlayControlEvent &control) { return control.type == PlayControlType::Skip; }),
                  "Retry clears the earlier attempt's Skip marker.");
            retried->Shutdown();

            // SKIP, then the menu's Resume with a 0.5 s lead-in: the clock goes back before the target and SKIP returns.
            auto resumed = RunningWithNoteAt(ctx, {6, {}});
            Check(resumed->Skip(ctx), "SKIP before Resume.");
            WaitForGameplay(*resumed, ctx);
            resumed->OpenPauseMenu(ctx);
            const auto paused = resumed->Time();
            Check(resumed->ResumeFromPause(ctx, RhythmDuration{500'000}) &&
                      resumed->Time() == paused - RhythmDuration{500'000},
                  "Resume after SKIP takes its lead-in from the paused time.");
            WaitForGameplay(*resumed, ctx);
            CheckClockAlignment(ctx, paused - RhythmDuration{500'000}, *resumed);
            Check(resumed->SkipTarget() == target, "Resume back before the target offers SKIP again.");
            resumed->Shutdown();
        }
        // Short stress: SKIP, the menu and Rewind back before the target, many times on one attempt. The clock lands on
        // the target every time, nothing is judged and each round adds exactly one Skip control.
        void CheckSkipStress(const UpdateContext &ctx)
        {
            constexpr RhythmTime target{10'250'000};
            constexpr int Rounds = 40;
            auto loaded = TaikoMode(PlaySessionOptions{}).CreateSession(Pattern());
            Check(loaded.Succeeded(), "SKIP stress fixture must load.");
            GameplaySessionController controller({"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_,
                                                   workers_, false, std::move(loaded.session));
            controller.InitializeSession();
            controller.Start(*services_, RhythmTime{-2'000'000});
            WaitForGameplay(controller, ctx);
            const auto loads = clipLoads;
            const auto started = std::chrono::steady_clock::now();
            for (int round = 0; round < Rounds; ++round)
            {
                Check(controller.Skip(ctx) && controller.Time() == target, "Every SKIP round lands on the target.");
                WaitForGameplay(controller, ctx);
                controller.OpenPauseMenu(ctx);
                Check(controller.RewindFromPause(ctx, 4, {}) && controller.Time() == RhythmTime{6'250'000},
                      "Every round rewinds before the target.");
                WaitForGameplay(controller, ctx);
            }
            const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            std::printf("SKIP stress: %d rounds in %.2f s\n", Rounds, seconds);
            Check(clipLoads == loads && controller.Session().FinalizedNoteCount() == 0,
                  "SKIP rounds reuse the loaded clips and judge nothing.");
            controller.OpenPauseMenu(ctx);
            controller.RetireFromPause();
            const auto result = controller.TakeResult();
            if (!result)
                throw std::runtime_error("SKIP stress must end with a result.");
            Check(std::ranges::count(result->Summary().controls, PlayControlType::Skip, &PlayControlEvent::type) == Rounds,
                  "Each SKIP round records one Skip control.");
            controller.Shutdown();
        }
        // The skip key and the frames of one attempt on the game clock.
        struct SkipKeyDriver
        {
            GameplaySessionController &controller;
            const UpdateContext &ctx;
            InputState input{};

            // The QPC time `ago` before now.
            [[nodiscard]] std::int64_t TicksAgo(const std::chrono::milliseconds ago) const
            {
                const auto clock = ctx.audio.CaptureClockSnapshot();
                return clock.performanceCounterTicks - clock.performanceCounterFrequency * ago.count() / 1000;
            }
            void Frame() { controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}}); }
            void Idle()
            {
                InputStateTestAccess::Begin(input);
                Frame();
            }
            // The key went down `ago` before this frame and stays down.
            void Press(const std::chrono::milliseconds ago = {}, const std::uint16_t key = VK_SPACE)
            {
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Press(input, key, TicksAgo(ago));
                Frame();
            }
            void Release(const std::uint16_t key = VK_SPACE)
            {
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Release(input, key, TicksAgo({}));
                Frame();
            }
            // The key went down `held` before this frame and comes up in it.
            void Tap(const std::chrono::milliseconds held)
            {
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Press(input, VK_SPACE, TicksAgo(held));
                InputStateTestAccess::Release(input, VK_SPACE, TicksAgo({}));
                Frame();
            }
            void RunUntil(const RhythmTime time)
            {
                const auto started = std::chrono::steady_clock::now();
                while (controller.Time() < time)
                {
                    Check(std::chrono::steady_clock::now() - started < std::chrono::seconds{10},
                          "The attempt's clock stalled.");
                    Idle();
                }
            }
            void RunFor(const std::chrono::milliseconds duration)
            {
                const auto until = std::chrono::steady_clock::now() + duration;
                while (std::chrono::steady_clock::now() < until)
                    Idle();
            }
        };
        // A running attempt of Don notes at the given positions (120 BPM: a measure is 2 s), started at `start`.
        [[nodiscard]] std::unique_ptr<GameplaySessionController> RunningWithNotesAt(
            const UpdateContext &ctx, const std::initializer_list<MusicalPosition> positions, const RhythmTime start,
            const double accelerate = 1.0)
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            for (const MusicalPosition position : positions)
                pattern.notes.push_back({.position = position, .keyType = 1});
            PlaySessionOptions options;
            options.play.accelerate = accelerate;
            auto loaded = TaikoMode(options).CreateSession(pattern);
            Check(loaded.Succeeded(), "Rest skip fixture must load.");
            auto controller = std::make_unique<GameplaySessionController>(
                GameplayLaunchRequest{"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_, false,
                std::move(loaded.session));
            controller->InitializeSession();
            controller->Start(*services_, start);
            WaitForGameplay(*controller, ctx);
            return controller;
        }
        [[nodiscard]] static std::vector<PlayControlEvent> SkipsOf(GameplaySessionController &controller,
                                                                   const UpdateContext &ctx)
        {
            if (controller.CurrentState() == PlayState::Gameplay)
                controller.OpenPauseMenu(ctx);
            controller.RetireFromPause();
            const auto result = controller.TakeResult();
            if (!result)
                throw std::runtime_error("The rest skip fixture must end with a result.");
            std::vector<PlayControlEvent> skips;
            std::ranges::copy_if(result->Summary().controls, std::back_inserter(skips),
                                 [](const PlayControlEvent &control) { return control.type == PlayControlType::Skip; });
            return skips;
        }
        // One song with an intro and two rests (notes at 4 s, 12 s, 20 s and 21 s). The first SKIP's key stays down
        // into the first rest and fills nothing; a key let go at 0.49 s does not move; a hold of 0.5 s moves to 2 s
        // before the next note with the music and the judgement of that note in step; the SKIP button's hold does the
        // same in the second rest. Nothing is judged and HP stays usable.
        void CheckRestSkip(const UpdateContext &ctx)
        {
            constexpr RhythmTime intro{2'000'000}, first{10'000'000}, second{18'000'000}, note{12'000'000};
            auto owned = RunningWithNotesAt(ctx, {{2, {}}, {6, {}}, {10, {}}, {10, {1, 2}}}, RhythmTime{-100'000});
            auto &controller = *owned;
            PlayHp gauge = CreateSessionHp(controller.Session());
            controller.SetHp(&gauge);
            SkipKeyDriver driver{controller, ctx};
            Check(controller.SkipTarget() == intro, "The intro offers SKIP to 2 s before the first note.");
            driver.Press();
            Check(controller.Time() == intro, "One press skips the intro.");
            WaitForGameplay(controller, ctx);
            // The key is still down when the first note has gone by and the rest begins.
            driver.RunUntil(RhythmTime{4'400'000});
            Check(controller.SkipTarget() == first && controller.SkipHoldProgress() == 0.0,
                  "A rest longer than 4.5 s offers SKIP to 2 s before the next note.");
            driver.RunFor(std::chrono::milliseconds{600});
            Check(controller.SkipHoldProgress() == 0.0 && controller.CurrentState() == PlayState::Gameplay &&
                      controller.Time() < first,
                  "The key held since the first SKIP fills nothing in the rest.");
            driver.Release();
            const auto finalized = controller.Session().FinalizedNoteCount();
            const auto hp = gauge.Shown()->gauge.percent;
            Check(finalized == 1, "The first note was judged before the rest.");
            driver.Tap(std::chrono::milliseconds{490});
            driver.Idle();
            Check(controller.SkipHoldProgress() == 0.0 && controller.CurrentState() == PlayState::Gameplay &&
                      controller.Time() < first,
                  "A key let go after 0.49 s does not move.");
            driver.Press(std::chrono::milliseconds{300});
            Check(controller.SkipHoldProgress() > 0.55 && controller.SkipHoldProgress() < 0.95 &&
                      controller.SkipTarget() == first,
                  "A hold fills in proportion to its time.");
            driver.Release();
            Check(controller.SkipHoldProgress() == 0.0, "Letting go midway empties the hold at once.");
            const auto resumes = musicResumes;
            driver.Press(std::chrono::milliseconds{500});
            Check(controller.Time() == first && controller.SkipHoldProgress() == 0.0,
                  "A 0.5 s hold moves the clock to 2 s before the next note.");
            Check(controller.CurrentState() == PlayState::Pause && !controller.PauseMenuOpen(),
                  "A rest skip waits for the music seek without the menu.");
            WaitForGameplay(controller, ctx);
            // The seek keeps the music voice and resumes it once.
            Check(musicStarts.back().startPositionMicroseconds == static_cast<std::uint64_t>(first.count()) &&
                      musicResumes == resumes + 1,
                  "The music starts once, at the target.");
            CheckClockAlignment(ctx, first, controller);
            Check(controller.Session().FinalizedNoteCount() == finalized && gauge.Shown()->gauge.percent == hp,
                  "A rest skip judges nothing and leaves HP where it was.");
            Check(controller.Session().CanUseHp() && !controller.HpDisabled(), "A rest skip keeps HP and records usable.");
            // The key is still down at the target: nothing more to skip, and it starts no hold later either.
            Check(!controller.SkipTarget(), "SKIP is gone at the target.");
            driver.Release();
            // The next note is judged against the music: press when the clock reaches it.
            driver.RunUntil(note);
            InputStateTestAccess::Begin(driver.input);
            const auto hitTicks = driver.TicksAgo({});
            InputStateTestAccess::Press(driver.input, 'C', hitTicks);
            driver.Frame();
            const auto expectedError = ScheduledChartTime(ctx, first, hitTicks) - note;
            const auto hit = std::ranges::find_if(controller.Feedback(), [](const GameplayFeedback &feedback) {
                const auto *judged = std::get_if<GameplayNoteFeedback>(&feedback);
                return judged != nullptr && std::ranges::any_of(judged->result.events, [](const auto &event) {
                    return event.type == NoteEventType::HitAccepted;
                });
            });
            Check(hit != controller.Feedback().end(), "The note after a rest skip takes the hit.");
            const auto &events = std::get<GameplayNoteFeedback>(*hit).result.events;
            const auto accepted = std::ranges::find(events, NoteEventType::HitAccepted, &NoteEvent::type);
            const auto errorGap = accepted->judgement.signedError - expectedError;
            Check(errorGap >= RhythmDuration{-5'000} && errorGap <= RhythmDuration{5'000} &&
                      controller.Session().FinalizedNoteCount() == finalized + 1,
                  "After a rest skip the next note's judgement time follows the music start.");
            driver.Release('C');
            // The second rest, by the SKIP button: it starts a hold, which ends when the button is let go.
            driver.RunUntil(RhythmTime{12'400'000});
            Check(controller.SkipTarget() == second, "The second rest offers SKIP too.");
            Check(!controller.Skip(ctx) && controller.Time() < second, "The button does not move a rest at once.");
            driver.RunFor(std::chrono::milliseconds{200});
            Check(controller.SkipHoldProgress() > 0.3 && controller.SkipHoldProgress() < 0.9,
                  "Holding the button fills like the key.");
            controller.ReleaseSkipButton();
            driver.RunFor(std::chrono::milliseconds{400});
            Check(controller.SkipHoldProgress() == 0.0 && controller.Time() < second,
                  "Letting the button go midway does not move.");
            Check(!controller.Skip(ctx), "The button starts a new hold.");
            driver.RunFor(std::chrono::milliseconds{300});
            Check(controller.CurrentState() == PlayState::Gameplay && controller.Time() < second,
                  "The button's hold is not full before 0.5 s.");
            const auto started = std::chrono::steady_clock::now();
            while (controller.CurrentState() == PlayState::Gameplay)
            {
                Check(std::chrono::steady_clock::now() - started < std::chrono::seconds{2}, "The button's hold never filled.");
                driver.Idle();
            }
            Check(controller.Time() == second, "The button's 0.5 s hold moves to the second target.");
            WaitForGameplay(controller, ctx);
            CheckClockAlignment(ctx, second, controller);
            const auto skips = SkipsOf(controller, ctx);
            Check(skips.size() == 3, "The intro and both rests record one Skip control each.");
            Check(skips[0].to == intro && skips[1].to == first && skips[2].to == second,
                  "Each Skip control goes to its target.");
            Check(std::ranges::all_of(skips, [](const PlayControlEvent &skip) { return skip.from < skip.to; }) &&
                      skips[1].from > RhythmTime{4'000'000} && skips[2].from > note,
                  "Every Skip control goes forward from where the hold ended.");
            controller.Shutdown();
        }
        // The edges of a rest skip: the pause menu and the restart key end a hold, Rewind back into the rest offers it
        // again, the offer ends when a hold could no longer finish (a hold already counting still does), a hold that
        // a late frame carries past the target does not move, nothing is offered after the last note, and Accelerate
        // 2.0 and 0.5 move to the same chart-time target.
        void CheckRestSkipEdges(const UpdateContext &ctx)
        {
            constexpr RhythmTime target{6'000'000};
            // Notes at 0 s and 8 s, started at `start`.
            const auto restAt = [&](const RhythmTime start) { return RunningWithNotesAt(ctx, {{0, {}}, {4, {}}}, start); };
            {
                auto owned = restAt(RhythmTime{300'000});
                SkipKeyDriver driver{*owned, ctx};
                driver.RunFor(std::chrono::milliseconds{350});
                driver.Press(std::chrono::milliseconds{300});
                Check(owned->SkipHoldProgress() > 0.0, "A hold counts before the pause.");
                owned->OpenPauseMenu(ctx);
                Check(owned->SkipHoldProgress() == 0.0 && !owned->SkipTarget(), "The pause menu ends the hold.");
                Check(owned->ResumeFromPause(ctx, RhythmDuration{}), "Resume from the menu.");
                WaitForGameplay(*owned, ctx);
                driver.RunFor(std::chrono::milliseconds{600});
                Check(owned->SkipHoldProgress() == 0.0 && owned->CurrentState() == PlayState::Gameplay &&
                          owned->Time() < target,
                      "The key still down after Resume starts no hold.");
                driver.Release();
                driver.Press(std::chrono::milliseconds{500});
                Check(owned->Time() == target, "A new press after Resume skips the rest.");
                WaitForGameplay(*owned, ctx);
                driver.Release();
                // Rewind two measures from the target: back inside the rest.
                owned->OpenPauseMenu(ctx);
                Check(owned->RewindFromPause(ctx, 2, {}) && owned->Time() < target, "Rewind goes back into the rest.");
                WaitForGameplay(*owned, ctx);
                driver.Idle();
                Check(owned->SkipTarget() == target, "The rest offers SKIP again after Rewind.");
                // The restart key and the skip key held together: the restart ends the skip hold.
                driver.RunFor(std::chrono::milliseconds{550});
                driver.Press(std::chrono::milliseconds{200});
                Check(owned->SkipHoldProgress() > 0.0, "A hold counts before the restart.");
                driver.Press(std::chrono::milliseconds{500}, VK_OEM_3);
                Check(owned->CurrentState() == PlayState::Loading && owned->SkipHoldProgress() == 0.0 &&
                          !owned->SkipTarget(),
                      "A restart ends the hold.");
                owned->Shutdown();
            }
            {
                // 0.4 s before the target a hold could not finish: no offer, and a press starts nothing.
                auto late = restAt(RhythmTime{5'600'000});
                SkipKeyDriver driver{*late, ctx};
                driver.Idle();
                Check(!late->SkipTarget(), "The offer ends 0.5 s before the target.");
                driver.Press();
                driver.RunFor(std::chrono::milliseconds{100});
                Check(late->SkipHoldProgress() == 0.0 && !late->Skip(ctx) && late->CurrentState() == PlayState::Gameplay,
                      "A press too late to finish starts no hold.");
                Check(SkipsOf(*late, ctx).empty(), "Nothing was skipped.");
                late->Shutdown();
            }
            {
                // A hold begun in time is still shown and finishes after the offer has ended for new presses.
                auto inTime = restAt(RhythmTime{4'600'000});
                SkipKeyDriver driver{*inTime, ctx};
                driver.RunUntil(RhythmTime{5'300'000});
                driver.Press();
                driver.RunUntil(RhythmTime{5'550'000});
                Check(inTime->SkipTarget() == target && inTime->SkipHoldProgress() > 0.0,
                      "A hold that is counting keeps its offer.");
                const auto started = std::chrono::steady_clock::now();
                while (inTime->CurrentState() == PlayState::Gameplay)
                {
                    Check(std::chrono::steady_clock::now() - started < std::chrono::seconds{2}, "The hold never filled.");
                    driver.Idle();
                }
                Check(inTime->Time() == target, "A hold begun in time moves to the target.");
                WaitForGameplay(*inTime, ctx);
                const auto skips = SkipsOf(*inTime, ctx);
                Check(skips.size() == 1 && skips[0].from < target && skips[0].from > RhythmTime{5'700'000},
                      "It moved forward, from just before the target.");
                inTime->Shutdown();
            }
            {
                // No frame comes until the clock has passed the target: the hold ends without moving.
                auto hitch = restAt(RhythmTime{4'600'000});
                SkipKeyDriver driver{*hitch, ctx};
                driver.RunUntil(RhythmTime{5'400'000});
                driver.Press();
                std::this_thread::sleep_for(std::chrono::milliseconds{800});
                driver.Idle();
                Check(hitch->CurrentState() == PlayState::Gameplay && hitch->Time() > target &&
                          hitch->SkipHoldProgress() == 0.0,
                      "A hold that ends past the target does not move the clock.");
                Check(SkipsOf(*hitch, ctx).empty(), "Nothing was skipped past the target.");
                hitch->Shutdown();
            }
            {
                // After the last note nothing is offered.
                auto last = restAt(RhythmTime{8'300'000});
                SkipKeyDriver driver{*last, ctx};
                driver.Idle();
                Check(!last->SkipTarget(), "Nothing is offered after the last note.");
                driver.Press();
                driver.Idle();
                Check(last->SkipHoldProgress() == 0.0 && !last->Skip(ctx), "The skip key does nothing after the last note.");
                last->Shutdown();
            }
            // Accelerate: a 0.5 s hold is 1 s of the chart at 2.0 and 0.25 s at 0.5; the target stays 2 s of the
            // chart before the note, and the music starts there.
            for (const double rate : {2.0, 0.5})
            {
                auto paced = RunningWithNotesAt(ctx, {{0, {}}, {5, {}}}, RhythmTime{500'000}, rate);
                constexpr RhythmTime pacedTarget{8'000'000};
                SkipKeyDriver driver{*paced, ctx};
                driver.RunFor(std::chrono::milliseconds{600});
                Check(paced->SkipTarget() == pacedTarget, "A rest is offered at every Accelerate.");
                const auto pressed = paced->Time();
                driver.Tap(std::chrono::milliseconds{490});
                Check(paced->CurrentState() == PlayState::Gameplay, "0.49 s is too short at every Accelerate.");
                driver.Press(std::chrono::milliseconds{500});
                Check(paced->Time() == pacedTarget, "The hold is 0.5 s of real time at every Accelerate.");
                WaitForGameplay(*paced, ctx);
                Check(musicStarts.back().startPositionMicroseconds == static_cast<std::uint64_t>(pacedTarget.count()),
                      "The music starts at the chart-time target at every Accelerate.");
                const auto skips = SkipsOf(*paced, ctx);
                Check(skips.size() == 1 && skips[0].to == pacedTarget, "One skip to the target at every Accelerate.");
                Check(skips[0].from >= pressed && skips[0].from < pacedTarget,
                      "The skip goes forward at every Accelerate.");
                paced->Shutdown();
            }
        }
        // Short stress: a rest skip, the menu and Rewind back into the rest, many times on one attempt, with a burst
        // of taps before each. The clock lands on the target every time, nothing more is judged, the clips are not
        // loaded again and each round adds exactly one Skip control.
        void CheckRestSkipStress(const UpdateContext &ctx)
        {
            constexpr RhythmTime target{6'000'000};
            constexpr int Rounds = 30, Taps = 50;
            auto owned = RunningWithNotesAt(ctx, {{0, {}}, {4, {}}}, RhythmTime{300'000});
            auto &controller = *owned;
            SkipKeyDriver driver{controller, ctx};
            driver.RunFor(std::chrono::milliseconds{550});
            const auto finalized = controller.Session().FinalizedNoteCount();
            const auto loads = clipLoads;
            const auto started = std::chrono::steady_clock::now();
            for (int round = 0; round < Rounds; ++round)
            {
                // Fifty taps in one frame: each starts a hold and ends it.
                InputStateTestAccess::Begin(driver.input);
                auto ticks = driver.TicksAgo(std::chrono::milliseconds{10});
                for (int tap = 0; tap < Taps; ++tap)
                {
                    InputStateTestAccess::Press(driver.input, VK_SPACE, ticks++);
                    InputStateTestAccess::Release(driver.input, VK_SPACE, ticks++);
                }
                driver.Frame();
                Check(controller.CurrentState() == PlayState::Gameplay && controller.SkipHoldProgress() == 0.0,
                      "A burst of taps moves nothing.");
                driver.Press(std::chrono::milliseconds{500});
                Check(controller.Time() == target, "Every rest skip round lands on the target.");
                WaitForGameplay(controller, ctx);
                driver.Release();
                controller.OpenPauseMenu(ctx);
                Check(controller.RewindFromPause(ctx, 2, {}) && controller.Time() == RhythmTime{2'000'000},
                      "Every round rewinds into the rest.");
                WaitForGameplay(controller, ctx);
                driver.RunFor(std::chrono::milliseconds{550});
            }
            const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            std::printf("Rest skip stress: %d rounds in %.2f s\n", Rounds, seconds);
            Check(clipLoads == loads && controller.Session().FinalizedNoteCount() == finalized,
                  "Rest skip rounds reuse the loaded clips and judge nothing more.");
            const auto skips = SkipsOf(controller, ctx);
            Check(skips.size() == Rounds &&
                      std::ranges::all_of(skips, [target](const PlayControlEvent &skip)
                                          { return skip.to == target && skip.from < target; }),
                  "Each rest skip round records one Skip control to the target.");
            controller.Shutdown();
        }
        void CheckRestartHold(const UpdateContext &ctx)
        {
            auto pattern = Pattern();
            pattern.notes.push_back({.position = {0, {}}, .keyType = 1});
            auto loaded = TaikoMode(PlaySessionOptions{}).CreateSession(pattern);
            Check(loaded.Succeeded(), "Restart hold fixture must load.");
            GameplaySessionController controller({"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_, false,
                                                   std::move(loaded.session));
            controller.InitializeSession();
            controller.Start(*services_, RhythmTime{-2'000'000});
            WaitForGameplay(controller, ctx);
            InputState input;
            const auto frame = [&] { controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}}); };
            const auto edge = [&](std::uint16_t key, bool down)
            {
                InputStateTestAccess::Begin(input);
                const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                if (down) InputStateTestAccess::Press(input, key, ticks);
                else InputStateTestAccess::Release(input, key, ticks);
                frame();
            };
            const auto idleFrame = [&] { InputStateTestAccess::Begin(input); frame(); };
            const auto holdFor = [&](std::chrono::milliseconds duration)
            {
                std::this_thread::sleep_for(duration);
                idleFrame();
            };
            edge(VK_OEM_3, true);
            holdFor(std::chrono::milliseconds{100});
            Check(controller.ScreenFade() > 0.0 && controller.ScreenFade() < 1.0,
                  "Holding the restart key darkens the screen in proportion to the hold.");
            edge(VK_OEM_3, false);
            Check(controller.CurrentState() == PlayState::Gameplay, "A short backquote tap must not restart.");
            Check(controller.ScreenFade() == 0.0, "Releasing the restart key early clears the screen at once.");
            edge('R', true);
            holdFor(std::chrono::milliseconds{700});
            edge('R', false);
            Check(controller.CurrentState() == PlayState::Gameplay, "The R key must no longer restart.");
            edge(VK_OEM_3, true);
            holdFor(std::chrono::milliseconds{300});
            Check(controller.CurrentState() == PlayState::Gameplay, "Holding for less than half a second must not restart.");
            holdFor(std::chrono::milliseconds{300});
            Check(controller.CurrentState() == PlayState::Loading, "Holding backquote for half a second must restart.");
            Check(controller.ScreenFade() == 0.0, "The restarted attempt is shown at once, without a fade-in.");
            WaitForGameplay(controller, ctx);
            holdFor(std::chrono::milliseconds{700});
            Check(controller.CurrentState() == PlayState::Gameplay,
                  "A key held on through the restart must not restart again.");
            edge(VK_OEM_3, false);
            edge(VK_OEM_3, true);
            holdFor(std::chrono::milliseconds{700});
            Check(controller.CurrentState() == PlayState::Loading, "Pressing the key anew must restart after a half-second hold.");
            controller.Shutdown();
            CheckChosenRestartKey(ctx);
        }

        // Failing (FAIL-01): a play that failed stands still while its failure shows, then gives its result.
        // The fixture's notes are a tenth of a second apart, so a chosen Lunatic gauge is empty after the sixth miss.
        struct FailingPlay
        {
            std::unique_ptr<PlaySession> session;
            GameplayLaunchRequest request{"probe.ymp", {}, "probe-music.mp3", "Taiko"};
        };
        [[nodiscard]] static PatternDocument FailingPattern(const std::int64_t notes)
        {
            constexpr std::int64_t NotesInMeasure = 20;
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            for (std::int64_t note = 0; note < notes; ++note)
                pattern.notes.push_back({.position = {note / NotesInMeasure, {note % NotesInMeasure, NotesInMeasure}}, .keyType = 1});
            return pattern;
        }
        [[nodiscard]] static std::unique_ptr<PlaySession> FailingSession(const HpGaugeKind gauge, const std::int64_t notes)
        {
            PlaySessionOptions options;
            options.play.hpGauge = gauge;
            auto loaded = TaikoMode{options}.CreateSession(FailingPattern(notes));
            Check(loaded.Succeeded(), "The failing fixture must load.");
            return std::move(loaded.session);
        }
        // Runs the controller on the clock, with no input, until `done` or two seconds; false when the time ran out.
        template <class Done>
        bool RunUntil(GameplaySessionController &controller, const UpdateContext &ctx, const double frameSeconds, Done done)
        {
            const InputState none;
            const auto started = std::chrono::steady_clock::now();
            while (!done())
            {
                if (std::chrono::steady_clock::now() - started > std::chrono::seconds{4})
                    return false;
                controller.Update({frameSeconds, ctx.totalSeconds, ctx.updateIndex, none, ctx.audio, {}});
                playback_.Update();
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
            return true;
        }
        // A controller of the fixture, on the heap: the checks keep their stack small.
        [[nodiscard]] std::unique_ptr<GameplaySessionController> FailingController(const HpGaugeKind gauge, const std::int64_t notes,
                                                                                   std::unique_ptr<IPlayInputSource> input = {})
        {
            auto controller = std::make_unique<GameplaySessionController>(
                GameplayLaunchRequest{"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_, false,
                FailingSession(gauge, notes), std::move(input));
            controller->InitializeSession();
            return controller;
        }
        static constexpr std::int64_t FailingNotes = 20;
        static constexpr RhythmTime FailingStart{-200'000};
        [[nodiscard]] static bool IsFailing(const GameplaySessionController &controller)
        {
            return controller.CurrentState() == PlayState::Failing;
        }
        // Starts the play with its gauge lent and runs it, untouched, until every note is settled.
        void PlayUntouched(GameplaySessionController &controller, PlayHp &gauge, const UpdateContext &ctx)
        {
            controller.SetHp(&gauge);
            controller.Start(*services_, FailingStart);
            WaitForGameplay(controller, ctx);
            const auto total = controller.Session().PlayableNoteCount();
            Check(RunUntil(controller, ctx, 0.0, [&] { return controller.Session().FinalizedNoteCount() == total; }),
                  "The untouched play settles every note.");
        }
        void FrameOf(GameplaySessionController &controller, const UpdateContext &ctx, const InputState &input, const double seconds)
        {
            controller.Update({seconds, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
        }
        void CheckFailing(const UpdateContext &ctx)
        {
            const auto failure = CheckFailingWhereTheGaugeEnds(ctx);
            CheckFailingSkipped(ctx);
            CheckFailingRestarted(ctx);
            CheckFailingAtTheEnd(ctx);
            CheckPlaysThatDoNotFail(ctx);
            CheckFailingReplay(ctx, *failure);
        }
        // The gauge runs out: the play stands still for FailingDuration, takes nothing, then gives its result.
        [[nodiscard]] std::unique_ptr<IPlayResult> CheckFailingWhereTheGaugeEnds(const UpdateContext &ctx)
        {
            const auto owned = FailingController(HpGaugeKind::Lunatic, FailingNotes);
            auto &controller = *owned;
            PlayHp gauge = CreateSessionHp(controller.Session());
            PlayUntouched(controller, gauge, ctx);
            const auto &session = controller.Session();
            Check(IsFailing(controller) && session.HpRanOut(), "A play whose chosen gauge ran out fails, with every note left settled.");
            Check(controller.FailingSeconds() == 0.0 && !controller.ShouldShowResult() && !controller.TakeResult(),
                  "A failing play has no result yet.");
            const RhythmTime at = controller.Time();
            const auto steps = session.JudgedSteps().size();
            const auto score = session.Score();
            constexpr std::uint16_t Don = 'C';
            InputState input;
            for (int frames = 0; frames < 5; ++frames)
            {
                const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Press(input, Don, ticks);
                InputStateTestAccess::Release(input, Don, ticks + 1);
                FrameOf(controller, ctx, input, 0.1);
                Check(controller.Feedback().empty(), "Keys pressed after the play failed are not judged and make no sound.");
            }
            Check(IsFailing(controller) && controller.Time() == at, "The clock stands where the play failed.");
            Check(std::abs(controller.FailingSeconds() - 0.5) < 1e-9, "The failure counts the time it is given.");
            Check(session.JudgedSteps().size() == steps && session.Score() == score, "Nothing changes after the play failed.");
            controller.OpenPauseMenu(ctx);
            Check(IsFailing(controller) && !controller.PauseMenuOpen(), "No pause menu opens over a failure.");
            InputStateTestAccess::Begin(input);
            FrameOf(controller, ctx, input, 1.2);
            Check(IsFailing(controller), "The failure lasts its whole time.");
            FrameOf(controller, ctx, input, 0.2);
            Check(controller.CurrentState() == PlayState::Ending && controller.ShouldShowResult(),
                  "After FailingDuration the play gives its result.");
            Check(!controller.TakeContinuingMusic(), "The music of a play that failed does not go on into the result.");
            auto failure = controller.TakeResult();
            const auto &summary = failure->Summary();
            Check(summary.endReason == PlayEndReason::Completed && summary.IsFailed() && summary.EndedByHp(),
                  "The result is a completed play that failed where its gauge ended.");
            const bool whole = summary.processedNotes == static_cast<std::size_t>(FailingNotes);
            Check(!summary.IsCleared() && summary.endTime == at && whole, "It is the result of the moment the play failed.");
            Check(summary.replay && StepTime(summary.replay->log.Steps().back()) == *session.HpRanOutAt(),
                  "The attempt's log ends with the step the gauge ran out at: the keys pressed after it are not in it.");
            controller.Shutdown();
            return failure;
        }
        // Esc and Enter skip what is left of the failure.
        void CheckFailingSkipped(const UpdateContext &ctx)
        {
            for (const std::uint16_t key : {static_cast<std::uint16_t>(VK_ESCAPE), static_cast<std::uint16_t>(VK_RETURN)})
            {
                const auto owned = FailingController(HpGaugeKind::Lunatic, FailingNotes);
                auto &controller = *owned;
                PlayHp gauge = CreateSessionHp(controller.Session());
                PlayUntouched(controller, gauge, ctx);
                InputState input;
                FrameOf(controller, ctx, input, 0.3);
                Check(IsFailing(controller), "The failure is not over by itself yet.");
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Press(input, key, ctx.audio.CaptureClockSnapshot().performanceCounterTicks);
                FrameOf(controller, ctx, input, 0.0);
                Check(controller.ShouldShowResult() && controller.TakeResult()->Summary().IsFailed(),
                      "Esc and Enter end the failure at once, with the same result.");
                controller.Shutdown();
            }
        }
        // The restart key works as in a play, again and again: the failed attempt leaves no result and nothing behind.
        // A hold that began before the failure's end is not cut off by it.
        void CheckFailingRestarted(const UpdateContext &ctx)
        {
            const auto owned = FailingController(HpGaugeKind::Lunatic, FailingNotes);
            auto &controller = *owned;
            PlayHp gauge = CreateSessionHp(controller.Session());
            PlayUntouched(controller, gauge, ctx);
            InputState input;
            const auto hold = [&](const bool down)
            {
                const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                InputStateTestAccess::Begin(input);
                if (down) InputStateTestAccess::Press(input, VK_OEM_3, ticks);
                else InputStateTestAccess::Release(input, VK_OEM_3, ticks);
                FrameOf(controller, ctx, input, 0.0);
            };
            const auto idle = [&](const double seconds)
            {
                InputStateTestAccess::Begin(input);
                FrameOf(controller, ctx, input, seconds);
            };
            constexpr int Restarts = 5;
            const auto voices = playback_.PlaybackCount();
            for (int restart = 0; restart < Restarts; ++restart)
            {
                Check(IsFailing(controller), "The untouched attempt fails.");
                idle(1.7);
                hold(true);
                idle(0.3);
                Check(IsFailing(controller), "A restart key being held is not cut off by the failure's end.");
                std::this_thread::sleep_for(std::chrono::milliseconds{600});
                idle(0.0);
                Check(controller.CurrentState() == PlayState::Loading && !controller.ShouldShowResult(),
                      "Held for its time, the restart key starts the attempt over.");
                Check(!controller.TakeResult() && controller.FailingSeconds() == 0.0, "The failed attempt leaves no result.");
                const bool fresh = controller.Session().FinalizedNoteCount() == 0 && !controller.Session().HpRanOut();
                Check(fresh && gauge.Shown()->gauge.percent == 100.0, "The new attempt starts from the beginning with a full gauge.");
                hold(false);
                WaitForGameplay(controller, ctx);
                const auto total = controller.Session().PlayableNoteCount();
                Check(RunUntil(controller, ctx, 0.0, [&] { return controller.Session().FinalizedNoteCount() == total; }),
                      "The new attempt is played like the first.");
            }
            Check(playback_.PlaybackCount() <= voices + 2, "Failing and restarting again and again leaves no voices behind.");
            hold(true);
            hold(false);
            idle(1.9);
            Check(controller.ShouldShowResult(), "A restart key let go early leaves the failure to end.");
            controller.Shutdown();
        }
        // The replay's screen and the MP4 read what a play showed through RecordedHpState: at every change it is the same.
        void CheckRecordedHp(const IPlayResult &result, const PlayHp &played)
        {
            const PlayResultSummary &summary = result.Summary();
            const auto session = FailingSession(summary.playOptions.hpGauge, FailingNotes);
            const auto opened = OpenReplay(*session, *summary.replay, result);
            const auto *const script = std::get_if<ReplayScript>(&opened);
            if (script == nullptr)
                throw std::runtime_error("The failed play has a replay.");
            std::size_t layered = 0;
            for (const HpShownPoint &point : played.ShownHistory())
            {
                const GameplayHpState state = play_presentation::RecordedHpState(script->hp, point.time);
                Check(state.shown == point.shown && !state.locked, "The recorded play shows what the play showed.");
                layered += state.shown.behind ? 1U : 0U;
            }
            Check((layered > 0) == (summary.playOptions.hpGauge == HpGaugeKind::Floating), "Only Floating has a gauge behind Normal.");
        }
        // A play that reaches its end below its clear line fails there, after the wait every play ends with; so does a
        // Floating play that passed no gauge.
        void CheckFailingAtTheEnd(const UpdateContext &ctx)
        {
            for (const HpGaugeKind kind : {HpGaugeKind::Normal, HpGaugeKind::Floating})
            {
                const auto owned = FailingController(kind, FailingNotes);
                auto &controller = *owned;
                PlayHp gauge = CreateSessionHp(controller.Session());
                PlayUntouched(controller, gauge, ctx);
                Check(controller.CurrentState() == PlayState::Gameplay, "A gauge with a clear line never ends the play before its last note.");
                InputState input;
                // Floating has come down to Normal and past the last note: Easy, which decides, shows alone until the result.
                const HpShown ended = *gauge.Shown();
                const bool floating = kind == HpGaugeKind::Floating;
                Check(ended.gauge.kind == (floating ? HpGaugeKind::Easy : kind) && !ended.behind, "After the last note the deciding gauge shows.");
                FrameOf(controller, ctx, input, 2.9);
                Check(controller.CurrentState() == PlayState::Gameplay, "The play waits after its last note.");
                Check(gauge.Shown() == ended, "The wait does not change it.");
                FrameOf(controller, ctx, input, 0.2);
                Check(IsFailing(controller), "With no gauge passed at the end, the play fails.");
                FrameOf(controller, ctx, input, 2.0);
                const auto result = controller.TakeResult();
                Check(result && result->Summary().IsFailed() && !result->Summary().EndedByHp(),
                      "Its result is a failure at the chart's end.");
                Check(*result->Summary().JudgedHp() == ended.gauge && gauge.Shown() == ended, "What it showed is the result's gauge.");
                CheckRecordedHp(*result, gauge);
                Check(!controller.TakeContinuingMusic(), "Its music was cut where it failed.");
                controller.Shutdown();
            }
        }
        // A play that cleared goes to its result as before, and so does one whose HP was turned off and one that is
        // left early.
        void CheckPlaysThatDoNotFail(const UpdateContext &ctx)
        {
            InputState input;
            {
                constexpr std::int64_t Few = 4; // Four misses leave a Hard gauge at 64%.
                const auto owned = FailingController(HpGaugeKind::Hard, Few);
                auto &cleared = *owned;
                PlayHp gauge = CreateSessionHp(cleared.Session());
                PlayUntouched(cleared, gauge, ctx);
                FrameOf(cleared, ctx, input, 3.1);
                Check(cleared.ShouldShowResult() && cleared.TakeResult()->Summary().IsCleared(), "A cleared play does not fail.");
                Check(cleared.TakeContinuingMusic().has_value(), "Its music goes on into the result.");
                cleared.Shutdown();
            }
            {
                const auto owned = FailingController(HpGaugeKind::Lunatic, FailingNotes);
                auto &off = *owned;
                PlayHp gauge = CreateSessionHp(off.Session());
                off.SetHp(&gauge);
                off.Start(*services_, FailingStart);
                WaitForGameplay(off, ctx);
                off.OpenPauseMenu(ctx);
                Check(off.ResumeFromPause(ctx, RhythmDuration{}), "The pause menu resumes.");
                WaitForGameplay(off, ctx);
                const auto total = off.Session().PlayableNoteCount();
                Check(RunUntil(off, ctx, 0.0, [&] { return off.Session().FinalizedNoteCount() == total; }) && !IsFailing(off),
                      "A play whose HP the pause menu turned off does not fail where its gauge would have ended.");
                FrameOf(off, ctx, input, 3.1);
                const auto result = off.TakeResult();
                Check(result && !result->Summary().IsFailed() && !result->Summary().IsCleared(),
                      "It goes to its result, neither cleared nor failed.");
                off.Shutdown();
            }
            const auto owned = FailingController(HpGaugeKind::Lunatic, FailingNotes);
            auto &retired = *owned;
            PlayHp gauge = CreateSessionHp(retired.Session());
            retired.SetHp(&gauge);
            retired.Start(*services_, FailingStart);
            WaitForGameplay(retired, ctx);
            retired.OpenPauseMenu(ctx);
            retired.RetireFromPause();
            Check(retired.ShouldShowResult() && !retired.TakeResult()->Summary().IsFailed(), "A play left early goes to its result.");
            retired.Shutdown();
        }
        // The replay of a play that failed fails at the same place, with no keyboard: it can be moved elsewhere, which
        // ends the failure, and stopping it does not stop the failure.
        void CheckFailingReplay(const UpdateContext &ctx, const IPlayResult &failure)
        {
            const auto &played = failure.Summary();
            const auto checkSession = FailingSession(HpGaugeKind::Lunatic, FailingNotes);
            auto run = RunCheckedReplay(*checkSession, *played.replay, failure);
            Check(std::holds_alternative<ReplayRun>(run), "The failed play's replay must check.");
            ReplayScript script = MakeReplayScript(played, std::get<ReplayRun>(std::move(run)));
            Check(script.failed && script.end == played.endTime, "The script says the play failed, and where it ended.");
            const RhythmTime start = script.start, end = script.end;
            const auto owned = FailingController(HpGaugeKind::Lunatic, FailingNotes, MakeReplayInput(script));
            auto &controller = *owned;
            const auto failing = [&] { return IsFailing(controller); };
            controller.Start(*services_, start);
            WaitForGameplay(controller, ctx);
            Check(RunUntil(controller, ctx, 0.0, failing) && controller.Time() >= end, "The replay fails where the play did.");
            const InputState none;
            FrameOf(controller, ctx, none, 0.5);
            controller.Stop(ctx);
            FrameOf(controller, ctx, none, 0.5);
            Check(failing() && std::abs(controller.FailingSeconds() - 1.0) < 1e-9, "Stopping the replay does not stop its failure.");
            controller.SetSpeed(ctx, 2.0);
            FrameOf(controller, ctx, none, 0.2);
            Check(failing() && std::abs(controller.FailingSeconds() - 1.2) < 1e-9, "Another speed does not change the failure's time.");
            controller.SetSpeed(ctx, 1.0);
            // Moved back while it plays: the failure is over and the play goes on from there to fail again.
            constexpr int Moves = 8;
            for (int move = 0; move < Moves; ++move)
            {
                controller.MoveTo(ctx, start, true);
                Check(!failing() && controller.FailingSeconds() == 0.0 && controller.Time() == start,
                      "Moving a failing replay elsewhere ends the failure.");
                WaitForGameplay(controller, ctx);
                Check(RunUntil(controller, ctx, 0.0, failing), "From there it plays on and fails again.");
                Check(controller.FailingSeconds() == 0.0, "The failure begins anew.");
            }
            // Moved while stopped: it stands there, stopped.
            const RhythmTime place = start + RhythmDuration{100'000};
            controller.MoveTo(ctx, place, false);
            Check(controller.CurrentState() == PlayState::Pause && controller.Time() == place,
                  "A failing replay moved without playing stands at the place asked for.");
            controller.Continue(ctx);
            WaitForGameplay(controller, ctx);
            Check(RunUntil(controller, ctx, 0.0, failing), "Continued, it fails again.");
            FrameOf(controller, ctx, none, 1.9);
            Check(controller.ShouldShowResult() && !controller.TakeContinuingMusic(), "The replay's failure ends in its result.");
            const auto again = controller.TakeResult();
            Check(again && again->Summary().endReason == PlayEndReason::Completed, "It ends the way the play did.");
            controller.Shutdown();
        }
        // A restart key chosen in the options replaces backquote for the attempt it launches.
        void CheckChosenRestartKey(const UpdateContext &ctx)
        {
            auto pattern = Pattern();
            pattern.notes.push_back({.position = {0, {}}, .keyType = 1});
            auto loaded = TaikoMode(PlaySessionOptions{}).CreateSession(pattern);
            Check(loaded.Succeeded(), "Chosen restart key fixture must load.");
            GameplayLaunchRequest request{"probe.ymp", {}, "probe-music.mp3", "Taiko"};
            request.restartKey = VK_F8;
            GameplaySessionController controller(request, playback_, skins_, workers_, false, std::move(loaded.session));
            controller.InitializeSession();
            controller.Start(*services_, RhythmTime{-2'000'000});
            WaitForGameplay(controller, ctx);
            InputState input;
            const auto frame = [&] { controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}}); };
            const auto edge = [&](std::uint16_t key, bool down)
            {
                InputStateTestAccess::Begin(input);
                const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                if (down) InputStateTestAccess::Press(input, key, ticks);
                else InputStateTestAccess::Release(input, key, ticks);
                frame();
            };
            const auto holdFor = [&](std::chrono::milliseconds duration)
            {
                std::this_thread::sleep_for(duration);
                InputStateTestAccess::Begin(input);
                frame();
            };
            edge(VK_OEM_3, true);
            holdFor(std::chrono::milliseconds{700});
            edge(VK_OEM_3, false);
            Check(controller.CurrentState() == PlayState::Gameplay, "Backquote must not restart once another key is chosen.");
            edge(VK_F8, true);
            holdFor(std::chrono::milliseconds{700});
            Check(controller.CurrentState() == PlayState::Loading, "Holding the chosen restart key must restart.");
            controller.Shutdown();
        }

        // A song without a background sound plays on the same clock: notes, pause, resume, retry and the end.
        // A song without music as the catalog has it (an empty audio path), launched the way song select makes its
        // request (LaunchRequestOf): no music file is opened, nothing warns, and the play runs to its result.
        void CheckPlayWithoutMusic(const UpdateContext &ctx)
        {
            SongCatalogEntry silentSong;
            silentSong.metadataPath = "probe.ymm";
            SongCatalogPattern silentChart;
            silentChart.patternPath = "probe.ymp";
            silentChart.pattern.mode = "Taiko";
            Check(!AudioPathOf(silentSong), "A catalog song with an empty audio path has no music.");
            SongCatalogEntry heard = silentSong;
            heard.audioPath = "probe-music.mp3";
            Check(AudioPathOf(heard) == std::filesystem::path{"probe-music.mp3"}, "A song's music path is kept.");
            const auto start = [&](const RhythmTime time) {
                auto pattern = Pattern();
                pattern.notes.clear();
                pattern.notes.push_back({.position = {0, {}}, .keyType = 1});
                pattern.notes.push_back({.position = {1, {}}, .keyType = 1});
                auto loaded = TaikoMode{}.CreateSession(pattern);
                Check(loaded.Succeeded(), "The song without music must load.");
                const GameplayLaunchRequest request = LaunchRequestOf(silentSong, silentChart);
                Check(request.IsValid() && !request.musicPath, "A song without music can be launched, without music.");
                auto controller = std::make_unique<GameplaySessionController>(request, playback_, skins_, workers_, false,
                                                                              std::move(loaded.session));
                controller->InitializeSession();
                controller->Start(*services_, time);
                WaitForGameplay(*controller, ctx);
                return controller;
            };
            const auto musicBefore = musicStarts.size();
            const RhythmTime preRoll{-30'000};
            const auto controller = start(preRoll);
            InputState input;
            const auto press = [&](const std::uint16_t key) {
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Press(input, key, ctx.audio.CaptureClockSnapshot().performanceCounterTicks);
                controller->Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
            };
            const auto running = controller->Time();
            const auto wallStart = std::chrono::steady_clock::now();
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
            const auto samples = sampleStarts;
            press('C');
            const auto wall = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - wallStart);
            const auto progress = static_cast<double>((controller->Time() - running).count());
            // The first captured clock can be one update older than the wall clock's start.
            constexpr double ClockSlackMicroseconds = 100'000;
            Check(progress > 0 && progress <= wall.count() + ClockSlackMicroseconds,
                  "Without music the chart clock runs in real time.");
            Check(controller->Session().FinalizedNoteCount() == 1 && sampleStarts > samples,
                  "Without music a hit is judged and its sound is played.");

            controller->OpenPauseMenu(ctx);
            const auto paused = controller->Time();
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
            InputStateTestAccess::Begin(input);
            controller->Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
            Check(controller->Time() == paused && controller->PauseMenuOpen(), "Without music a pause freezes the clock.");
            Check(controller->ResumeFromPause(ctx, RhythmDuration{500'000}) &&
                      controller->Time() == paused - RhythmDuration{500'000},
                  "Without music Resume moves the clock back by its lead-in.");
            WaitForGameplay(*controller, ctx);
            Check(controller->Session().FinalizedNoteCount() == 1, "Resume keeps the judged note.");

            controller->OpenPauseMenu(ctx);
            controller->RetryFromPause(ctx);
            CompleteRetryFade(*controller, ctx);
            WaitForGameplay(*controller, ctx);
            Check(controller->Session().FinalizedNoteCount() == 0 && controller->ErrorMessage().empty(),
                  "Without music Retry starts a clean attempt.");
            controller->Shutdown();

            // The play still ends three seconds after its last note (4/4 at 120 BPM: measure 1 is at 2 s).
            constexpr RhythmTime AfterLastNote{2'500'000};
            const auto ending = start(AfterLastNote);
            const auto frame = [&](const double seconds) {
                InputStateTestAccess::Begin(input);
                ending->Update({seconds, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
            };
            frame(1.5);
            frame(1.375);
            Check(ending->CurrentState() == PlayState::Gameplay, "Just before three seconds the play still runs.");
            frame(.125);
            Check(ending->CurrentState() == PlayState::Ending && ending->ShouldShowResult(),
                  "Without music the play ends with a result.");
            const auto result = ending->TakeResult();
            const auto *taiko = dynamic_cast<const TaikoPlayResult *>(result.get());
            Check(taiko && taiko->summary.processedNotes == 2 && taiko->summary.unprocessedNotes == 0,
                  "Every note of the song without music is in the result.");
            Check(!ending->MusicWarning() && ending->ErrorMessage().empty(),
                  "A song without music plays to its result without a warning on the error line.");
            ending->Shutdown();
            Check(musicStarts.size() == musicBefore, "A song without music never starts a music voice.");
        }

        // A music file that does not decode is like no music file (FMT-01): the attempt starts silent on the real-time
        // clock, judges and ends three seconds after its last note; MusicWarning says why and blocks nothing. Retry
        // tries the file again.
        void CheckUnreadableMusic(const UpdateContext &ctx)
        {
            const auto start = [&](const RhythmTime time) {
                auto pattern = Pattern();
                pattern.notes.clear();
                pattern.notes.push_back({.position = {0, {}}, .keyType = 1});
                pattern.notes.push_back({.position = {1, {}}, .keyType = 1});
                auto loaded = TaikoMode{}.CreateSession(pattern);
                Check(loaded.Succeeded(), "The song with unreadable music must load.");
                auto controller = std::make_unique<GameplaySessionController>(
                    GameplayLaunchRequest{"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_,
                    false, std::move(loaded.session));
                controller->InitializeSession();
                controller->Start(*services_, time);
                WaitForGameplay(*controller, ctx);
                return controller;
            };
            failMusicLoads = true;
            // The music still loads at the first poll and fails at the next: one poll decides, so it never fails
            // the resources.
            musicLoadingPolls = 1;
            const auto musicBefore = musicStarts.size();
            const auto controller = start(RhythmTime{-30'000});
            Check(controller->AttemptStarted() && controller->CurrentState() == PlayState::Gameplay,
                  "Unreadable music does not stop the attempt.");
            Check(!controller->PreparationFailed() && controller->ErrorSource() == GameplayErrorSource::None &&
                      controller->ErrorMessage().empty(),
                  "Unreadable music is no error that blocks play.");
            const auto &warning = controller->MusicWarning();
            Check(warning && warning->find("probe-music.mp3") != std::string::npos,
                  "The warning names the music file.");
            Check(warning && warning->find("Injected music decode failure.") != std::string::npos,
                  "The warning says why the music did not load.");
            InputState input;
            const auto running = controller->Time();
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
            const auto samples = sampleStarts;
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Press(input, 'C', ctx.audio.CaptureClockSnapshot().performanceCounterTicks);
            controller->Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
            Check(controller->Time() > running, "Without its music the chart clock runs.");
            Check(controller->Session().FinalizedNoteCount() == 1 && sampleStarts > samples,
                  "Without its music a hit is judged and its sound is played.");
            Check(musicStarts.size() == musicBefore, "Unreadable music never starts a music voice.");

            // Retry tries the file again: once it decodes, the music plays and the warning is gone.
            failMusicLoads = false;
            controller->OpenPauseMenu(ctx);
            controller->RetryFromPause(ctx);
            CompleteRetryFade(*controller, ctx);
            WaitForGameplay(*controller, ctx);
            Check(!controller->MusicWarning() && musicStarts.size() > musicBefore,
                  "Retry reads the music again and plays it once it decodes.");
            controller->Shutdown();

            // The attempt still ends three seconds after its last note, with every note in the result.
            failMusicLoads = true;
            constexpr RhythmTime AfterLastNote{2'500'000};
            const auto ending = start(AfterLastNote);
            const auto frame = [&](const double seconds) {
                InputStateTestAccess::Begin(input);
                ending->Update({seconds, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
            };
            frame(1.5);
            frame(1.375);
            Check(ending->CurrentState() == PlayState::Gameplay, "Just before three seconds the play still runs.");
            frame(.125);
            Check(ending->CurrentState() == PlayState::Ending && ending->ShouldShowResult(),
                  "Without its music the play ends with a result.");
            const auto result = ending->TakeResult();
            const auto *taiko = dynamic_cast<const TaikoPlayResult *>(result.get());
            Check(taiko && taiko->summary.processedNotes == 2 && taiko->summary.unprocessedNotes == 0,
                  "Every note of the song with unreadable music is in the result.");
            ending->Shutdown();
            failMusicLoads = false;
        }

        // Every offset key with every step modifier, on the loading screen (the start held) and in play: main-row and
        // numeric-pad plus and minus x no modifier 5 ms, Ctrl 1 ms, Shift 20 ms, Ctrl with Shift 1 ms (Ctrl wins,
        // pressed in either order), left and right modifiers, the modifier pressed before the key in the same frame.
        // Alt is no step modifier: Alt with +/- is 5 ms, and Alt with Shift 20 ms. Keys reach the game as the physical
        // key on every keyboard layout (the Korean layout's Alt+= as VK_JUNJA is normalized by the engine, PhantomCore
        // NormalizeRawKey, and checked by its CPU tests).
        void CheckLocalOffsetKeyMatrix(const UpdateContext &ctx)
        {
            struct Step
            {
                std::vector<std::uint16_t> modifiers;
                std::int32_t ms;
            };
            const std::array<Step, 11> steps{{{{}, 5},
                                             {{VK_LCONTROL}, 1},
                                             {{VK_RCONTROL}, 1},
                                             {{VK_LSHIFT}, 20},
                                             {{VK_RSHIFT}, 20},
                                             {{VK_LCONTROL, VK_LSHIFT}, 1},
                                             {{VK_LSHIFT, VK_LCONTROL}, 1},
                                             {{VK_RSHIFT, VK_RCONTROL}, 1},
                                             {{VK_LMENU}, 5},
                                             {{VK_RMENU}, 5},
                                             {{VK_LMENU, VK_LSHIFT}, 20}}};
            for (const bool playing : {false, true})
            {
                auto pattern = Pattern();
                pattern.notes.push_back({.position = {0, {}}, .keyType = 1});
                auto loaded = TaikoMode(PlaySessionOptions{}).CreateSession(pattern);
                Check(loaded.Succeeded(), "Offset key matrix fixture must load.");
                GameplaySessionController controller({"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_,
                                                     workers_, false, std::move(loaded.session));
                controller.InitializeSession();
                controller.SetStartHeld(!playing);
                controller.Start(*services_, RhythmTime{-20'000'000});
                if (playing)
                    WaitForGameplay(controller, ctx);
                InputState input;
                const auto press = [&](const std::vector<std::uint16_t> &modifiers, const std::uint16_t key)
                {
                    const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                    InputStateTestAccess::Begin(input);
                    for (const auto modifier : modifiers)
                        InputStateTestAccess::Press(input, modifier, ticks);
                    InputStateTestAccess::Press(input, key, ticks);
                    controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
                    InputStateTestAccess::Begin(input);
                    InputStateTestAccess::Release(input, key, ticks);
                    for (const auto modifier : modifiers)
                        InputStateTestAccess::Release(input, modifier, ticks);
                    controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
                };
                const PlayState state = playing ? PlayState::Gameplay : PlayState::Loading;
                for (const auto &step : steps)
                    for (const auto &[plus, minus] :
                         {std::pair{VK_OEM_PLUS, VK_OEM_MINUS}, std::pair{VK_ADD, VK_SUBTRACT}})
                    {
                        const auto before = controller.LocalOffsetMs();
                        press(step.modifiers, static_cast<std::uint16_t>(plus));
                        Check(controller.LocalOffsetMs() == before + step.ms, "Plus adds its step.");
                        press(step.modifiers, static_cast<std::uint16_t>(minus));
                        Check(controller.LocalOffsetMs() == before && controller.CurrentState() == state,
                              "Minus removes the same step, and the screen stays.");
                    }
                Check(controller.LocalOffsetRevision() == steps.size() * 4, "Every press changed the offset once.");
                controller.Shutdown();
            }
        }
        // +/- change the pattern's local offset by 5 ms (Ctrl 1 ms, Shift 20 ms) only before the first
        // note's time; the chart clock moves back by the change while the music keeps playing.
        void CheckLocalOffsetKeys(const UpdateContext &ctx)
        {
            auto pattern = Pattern();
            pattern.notes.push_back({.position = {0, {}}, .keyType = 1});
            auto loaded = TaikoMode(PlaySessionOptions{}).CreateSession(pattern);
            Check(loaded.Succeeded(), "Local offset fixture must load.");
            GameplayLaunchRequest request{"probe.ymp", {}, "probe-music.mp3", "Taiko"};
            request.localOffsetMs = 10;
            GameplaySessionController controller(request, playback_, skins_, workers_, false, std::move(loaded.session));
            controller.InitializeSession();
            controller.Start(*services_, RhythmTime{-2'000'000});
            WaitForGameplay(controller, ctx);
            InputState input;
            const auto press = [&](std::initializer_list<std::uint16_t> keys)
            {
                InputStateTestAccess::Begin(input);
                const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                for (const auto key : keys)
                    InputStateTestAccess::Press(input, key, ticks);
                controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
                InputStateTestAccess::Begin(input);
                for (const auto key : keys)
                    InputStateTestAccess::Release(input, key, ticks);
                controller.Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
            };
            Check(controller.LocalOffsetMs() == 10 && !controller.LocalOffsetChanged() && controller.CanAdjustLocalOffset(),
                  "The stored local offset is the starting value and may change before the first note.");
            const auto before = controller.Time();
            press({VK_OEM_PLUS});
            Check(controller.LocalOffsetMs() == 15 && controller.LocalOffsetChanged() &&
                      controller.LocalOffsetRevision() == 1,
                  "Plus adds 5 ms.");
            Check(controller.Time() < before + RhythmDuration{200'000},
                  "The chart clock keeps running (moved back by the change, not restarted).");
            // Raw Input reports the modifier of each side (VK_LCONTROL, VK_RSHIFT), never VK_CONTROL or VK_SHIFT.
            press({VK_LCONTROL, VK_OEM_MINUS});
            Check(controller.LocalOffsetMs() == 14, "Left Ctrl with minus removes 1 ms.");
            press({VK_RSHIFT, VK_ADD});
            Check(controller.LocalOffsetMs() == 34, "Right Shift with the numeric-pad plus adds 20 ms.");
            press({VK_RCONTROL, VK_ADD});
            Check(controller.LocalOffsetMs() == 35, "Right Ctrl with the numeric-pad plus adds 1 ms.");
            press({VK_LSHIFT, VK_OEM_MINUS});
            Check(controller.LocalOffsetMs() == 15, "Left Shift with minus removes 20 ms.");
            press({VK_SUBTRACT});
            Check(controller.LocalOffsetMs() == 10 && controller.LocalOffsetRevision() == 6,
                  "The numeric-pad minus removes 5 ms and each change advances the revision.");
            Check(controller.CurrentState() == PlayState::Gameplay, "Offset keys never pause or restart the attempt.");
            controller.Shutdown();

            auto late = Pattern();
            late.notes.push_back({.position = {0, {}}, .keyType = 1});
            auto lateLoaded = TaikoMode(PlaySessionOptions{}).CreateSession(late);
            Check(lateLoaded.Succeeded(), "Late local offset fixture must load.");
            GameplaySessionController after({"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_, false,
                                            std::move(lateLoaded.session));
            after.InitializeSession();
            after.Start(*services_, RhythmTime{-30'000});
            WaitForGameplay(after, ctx);
            std::this_thread::sleep_for(std::chrono::milliseconds{80});
            InputStateTestAccess::Begin(input);
            after.Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
            Check(after.Time() > RhythmTime{} && !after.CanAdjustLocalOffset(),
                  "Once the first note's time has passed the offset is fixed.");
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Press(input, VK_OEM_PLUS, ctx.audio.CaptureClockSnapshot().performanceCounterTicks);
            after.Update({0.0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
            Check(after.LocalOffsetMs() == 0 && after.LocalOffsetRevision() == 0,
                  "Plus after the first note's time does nothing.");
            after.Shutdown();
        }

        // The plate's texts, slider and stepper never overlap one another, and all stay inside the plate: the
        // brightness label is long enough to run under a slider on its row, so the slider has the row below.
        void CheckLoadingSettingsRows()
        {
            const auto *canvas = FindCanvasWith(visuals_, "Loading.Settings");
            const auto *plate = canvas ? Find(canvas->Root(), "Loading.Settings") : nullptr;
            if (plate == nullptr)
                throw std::runtime_error("The loading screen's play settings plate must exist.");
            constexpr std::array Parts{"Loading.Settings.Title", "Loading.Settings.BrightnessLabel",
                                       "Loading.Settings.BrightnessTrack", "Loading.Settings.BrightnessValue",
                                       "Loading.Settings.OffsetLabel", "Loading.Settings.Offset"};
            std::array<Rect, Parts.size()> bounds{};
            for (std::size_t i = 0; i < Parts.size(); ++i)
            {
                const auto *part = Find(*plate, Parts[i]);
                if (part == nullptr)
                    throw std::runtime_error(std::string("The plate part must exist: ") + Parts[i]);
                bounds[i] = part->BoundsInCanvas();
            }
            const auto inside = [outer = plate->BoundsInCanvas()](const Rect &r)
            {
                const bool across = r.x >= outer.x && r.x + r.width <= outer.x + outer.width;
                return across && r.y >= outer.y && r.y + r.height <= outer.y + outer.height;
            };
            const auto overlap = [](const Rect &a, const Rect &b)
            {
                const bool across = a.x < b.x + b.width && b.x < a.x + a.width;
                return across && a.y < b.y + b.height && b.y < a.y + a.height;
            };
            for (std::size_t i = 0; i < Parts.size(); ++i)
            {
                Check(inside(bounds[i]), "Every part of the play settings stays inside the plate.");
                for (std::size_t j = i + 1; j < Parts.size(); ++j)
                    if (overlap(bounds[i], bounds[j]))
                        std::fprintf(stderr, "Overlapping plate parts: %s and %s\n", Parts[i], Parts[j]);
                for (std::size_t j = i + 1; j < Parts.size(); ++j)
                    Check(!overlap(bounds[i], bounds[j]), "No two parts of the play settings overlap.");
            }
            const Rect label = bounds[1], track = bounds[2];
            Check(track.y + track.height <= label.y && track.x == label.x,
                  "The brightness slider sits on its own row under its label, from the label's left edge.");
            // The plate holds no explanation line (UI-02): the keys and the hold hint are gone, and the plate ends one
            // title margin under the offset row.
            Check(Find(*plate, "Loading.Settings.Keys") == nullptr && Find(*plate, "Loading.Settings.Hold") == nullptr,
                  "The play settings plate shows no explanation lines.");
            const Rect outer = plate->BoundsInCanvas(), offset = bounds[5];
            Check(std::abs(outer.height - 150.0F) < .01F && std::abs(offset.y - outer.y - 20.0F) < .01F,
                  "The plate is as high as its rows: the offset stepper ends 20 above the plate's bottom.");
        }

        // The loading screen's play settings (rhythmgameUI play-settings A): a 304-wide plate 40 from the
        // right edge, vertically centred. Screen = canvas at 1280x720, so the layout's numbers are pixels.
        void CheckLoadingSettings()
        {
            GameplayLoadingSettings settings(visuals_, texts_, fonts_);
            settings.Show(1280, 720);
            settings.SetValues(80, 15);
            InputState input;
            const auto frame = [&](float x, float y, bool down)
            {
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Pointer(input, x, y);
                InputStateTestAccess::Button(input, down);
                return settings.Update(input);
            };
            constexpr float PlateLeft = 1280 - 40 - 304, PlateHeight = 150, PlateTop = 360 - PlateHeight * .5F;
            CheckLoadingSettingsRows();
            Check(frame(PlateLeft + 20, PlateTop + 20, false).holdStart, "Resting the pointer on the plate holds the start.");
            Check(!frame(400, 300, false).holdStart, "Elsewhere the start is not held.");
            const float rowTwo = PlateTop + 98 + 18;
            const auto plus = frame(1280 - 40 - 20 - 16, rowTwo, true);
            Check(plus.offsetDirection == 1 && plus.holdStart, "The plus button adds a step.");
            static_cast<void>(frame(1280 - 40 - 20 - 16, rowTwo, false));
            const auto minus = frame(PlateLeft + 106 + 16, rowTwo, true);
            Check(minus.offsetDirection == -1, "The minus button removes a step.");
            static_cast<void>(frame(PlateLeft + 106 + 16, rowTwo, false));
            const float trackLeft = PlateLeft + 20, trackWidth = 304 - 20 - 46 - 6 - 20, rowOne = PlateTop + 60 + 18;
            const auto start = frame(trackLeft + trackWidth * .25F, rowOne, true);
            Check(start.brightness == 25 && start.holdStart && !start.brightnessCommitted,
                  "Pressing the slider sets the brightness under the pointer.");
            const auto drag = frame(trackLeft + trackWidth * .75F, rowOne + 60, true);
            Check(drag.brightness == 75 && drag.holdStart, "Dragging keeps following the pointer off the row and holds the start.");
            static_cast<void>(frame(600, 300, true));
            const auto release = frame(600, 300, false);
            Check(release.brightnessCommitted && release.brightness == 0 && !release.holdStart,
                  "Releasing commits the shown brightness; a drag that left the plate clamps to the track's end.");
            settings.Hide();
            Check(!frame(PlateLeft + 20, PlateTop + 20, true).holdStart, "A hidden plate never holds the start.");
            settings.Shutdown();
        }

        // The loading screen's start rule: 1 second without activity, at once after a start key (any key but Esc, the
        // offset keys with their modifiers and the tool keys), never while the pointer rests on the plate or the window
        // is not active; after a Retry only the plate holds.
        void CheckLoadingWait()
        {
            InputState input;
            LoadingStartWait wait;
            const auto idle = [&](double seconds, LoadingStartWait::Frame frame = {})
            {
                InputStateTestAccess::Begin(input);
                frame.deltaSeconds = seconds;
                return wait.Update(input, frame);
            };
            const auto press = [&](std::uint16_t key, LoadingStartWait::Frame frame = {0.01})
            {
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Press(input, key, 1);
                return wait.Update(input, frame);
            };
            const auto release = [&](std::uint16_t key, LoadingStartWait::Frame frame = {0.01})
            {
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Release(input, key, 2);
                return wait.Update(input, frame);
            };
            Check(idle(0.5) && idle(0.4), "The start waits until 1 idle second has passed.");
            Check(!idle(0.1), "After 1 idle second the start goes ahead.");

            wait.Begin(true);
            Check(idle(0.8), "A new loading screen counts again.");
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Move(input, 3, -2);
            Check(wait.Update(input, {0.1}), "Moving the mouse holds the start.");
            Check(idle(0.9) && !idle(0.1), "After the mouse stops, 1 second is counted again.");

            wait.Begin(true);
            for (int i = 0; i < 20; ++i)
                Check(idle(0.5, {0, true, true}), "The pointer resting on the plate holds the start indefinitely.");
            Check(idle(0.9) && !idle(0.1), "The pointer leaving the plate and stopping counts 1 second.");

            // The offset keys (both rows), their step modifiers, the tool keys and Esc never start; pressing one counts
            // as activity, letting it go does not.
            // So do system and device keys: Tab (Alt+Tab), locks, Pause, PrintScreen, Windows and menu keys, IME keys,
            // volume, media and browser keys.
            for (const std::uint16_t key : std::initializer_list<std::uint16_t>{
                     VK_OEM_PLUS, VK_OEM_MINUS, VK_ADD, VK_SUBTRACT, VK_LSHIFT, VK_RSHIFT, VK_LMENU, VK_LCONTROL, VK_F7,
                     VK_F8, VK_F9, VK_F12, VK_ESCAPE, VK_TAB, VK_CAPITAL, VK_NUMLOCK, VK_SCROLL, VK_PAUSE, VK_SNAPSHOT,
                     VK_LWIN, VK_APPS, VK_HANGUL, VK_HANJA, VK_JUNJA, VK_PROCESSKEY, VK_OEM_ENLW, VK_VOLUME_UP,
                     VK_VOLUME_MUTE, VK_MEDIA_PLAY_PAUSE, VK_BROWSER_BACK, VK_LAUNCH_MAIL, VK_SLEEP})
            {
                Check(LoadingStartWait::KeepsWaiting(key),
                      "Offset, modifier, tool, system and device keys keep the wait.");
                wait.Begin(true);
                Check(idle(0.9), "Idle time before a kept key counts.");
                Check(press(key, {0.05}), "A kept key does not start; it counts as activity.");
                Check(release(key, {0.05}), "Letting a kept key go is not activity, but the count restarted.");
                Check(idle(0.9) && !idle(0.1), "After a kept key, 1 second is counted again.");
            }

            // Any other key starts at once, also over the plate and with the window inactive, and stays decided.
            for (const std::uint16_t key :
                 std::initializer_list<std::uint16_t>{VK_RETURN, VK_SPACE, 'Q', 'F', '7', VK_F1, VK_OEM_COMMA, VK_UP})
            {
                Check(!LoadingStartWait::KeepsWaiting(key),
                      "Enter, Space, letters, digits and other keys are start keys.");
                wait.Begin(true);
                Check(idle(0.5, {0, true, true}), "The plate holds the start.");
                Check(!press(key, {0.01, false, true}), "A start key starts at once, even over the plate.");
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Release(input, key, 2);
                InputStateTestAccess::Move(input, 5, 5);
                Check(!wait.Update(input, {0.01, false, true}), "After a start key nothing holds the start again.");
                Check(!idle(0.01, {0, false, true}), "After a start key nothing holds the start again.");
            }

            // A start key pressed while the attempt is still being prepared is kept until it is ready: the Scene asks
            // every frame, and the answer stays "go" from the press on.
            wait.Begin(true);
            Check(!press('Q') && !idle(0.01, {0, false, false}),
                  "A start key before the attempt is ready stays decided.");
            Check(!release('Q') && !idle(0.5, {0, true, true}),
                  "A start key before the attempt is ready stays decided.");

            // Enter that opened the play from song select and is still held is no new press: the start still waits.
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Press(input, VK_RETURN, 1);
            wait.Begin(true);
            Check(idle(0.5) && idle(0.4), "A key held since song select is no press: the start still waits.");
            Check(release(VK_RETURN, {0.05}) && !idle(0.1),
                  "Letting the held key go neither starts nor counts as activity.");

            wait.Begin(true);
            Check(idle(0.9), "Idle time before the wheel counts.");
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Wheel(input, 120);
            Check(wait.Update(input, {0.05}) && idle(0.9) && !idle(0.1), "The wheel counts as activity too.");

            wait.Begin(true);
            Check(idle(5.0, {0, false, false}), "An inactive game window holds the start.");
            Check(idle(0.9) && !idle(0.1), "Back in the game window, 1 second is counted again.");
            wait.Begin(true);
            Check(idle(0.5) && (wait.Interrupt(), idle(0.9)) && !idle(0.1),
                  "The pause menu interrupts the count; after it 1 second is counted again.");

            wait.Begin(true);
            Check(!idle(1.5), "A load that already took 1 idle second starts as soon as it is ready.");

            // A play key always starts, also one the wait would keep (the player bound + to a lane): it is the play.
            PhysicalKeySet playKeys;
            playKeys.Insert(VK_OEM_PLUS);
            wait.SetPlayKeys(playKeys);
            wait.Begin(true);
            Check(!press(VK_OEM_PLUS), "A play key on + starts the attempt.");
            wait.Begin(true);
            Check(press(VK_OEM_MINUS, {0.05}) && release(VK_OEM_MINUS, {0.05}), "The other offset key still keeps it.");
            wait.SetPlayKeys({});
            wait.Begin(true);
            Check(press(VK_OEM_PLUS, {0.05}), "Without that binding + keeps the wait again.");

            wait.Begin(false);
            Check(!idle(0.01), "After a Retry the idle wait does not apply.");
            Check(idle(0.5, {0, true, true}), "After a Retry the plate still holds the start.");
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Move(input, 1, 1);
            Check(!wait.Update(input, {0.01}), "After a Retry moving the mouse does not hold the start.");
            Check(idle(0.5, {0, true, true}) && !press(VK_SPACE, {0.01, true, true}),
                  "After a Retry a start key starts over the plate too.");
        }

        // While the start is held the prepared attempt waits; releasing it starts at once.
        void CheckHeldStart(const UpdateContext &ctx)
        {
            auto pattern = Pattern();
            pattern.notes.push_back({.position = {0, {}}, .keyType = 1});
            auto loaded = TaikoMode(PlaySessionOptions{}).CreateSession(pattern);
            Check(loaded.Succeeded(), "Held start fixture must load.");
            GameplaySessionController controller({"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_, false,
                                                 std::move(loaded.session));
            controller.InitializeSession();
            controller.SetStartHeld(true);
            controller.Start(*services_, RhythmTime{-2'000'000});
            InputState input;
            for (int i = 0; i < 40; ++i)
            {
                InputStateTestAccess::Begin(input);
                controller.Update({0.005, ctx.totalSeconds + i * 0.01, ctx.updateIndex, input, ctx.audio, {}});
                std::this_thread::sleep_for(std::chrono::milliseconds{5});
            }
            Check(controller.CurrentState() == PlayState::Loading && !controller.AttemptStarted(),
                  "A held start keeps the attempt on the loading screen.");
            // The -/+ keys work on the loading screen with the same steps: 5 ms, Ctrl 1 ms, Shift 20 ms.
            const auto press = [&](std::initializer_list<std::uint16_t> keys)
            {
                const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
                InputStateTestAccess::Begin(input);
                for (const auto key : keys)
                    InputStateTestAccess::Press(input, key, ticks);
                controller.Update({0.005, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
                InputStateTestAccess::Begin(input);
                for (const auto key : keys)
                    InputStateTestAccess::Release(input, key, ticks);
                controller.Update({0.005, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}});
            };
            press({VK_OEM_PLUS});
            press({VK_RCONTROL, VK_OEM_PLUS});
            Check(controller.LocalOffsetMs() == 6, "On the loading screen plus adds 5 ms, and 1 ms with Ctrl.");
            press({VK_LSHIFT, VK_SUBTRACT});
            Check(controller.LocalOffsetMs() == -14 && controller.CurrentState() == PlayState::Loading,
                  "On the loading screen Shift with minus removes 20 ms, and the screen stays.");
            // The loading plate's buttons take the step from the same rule.
            InputStateTestAccess::Begin(input);
            Check(GameplaySessionController::LocalOffsetStepMs(input) == 5, "A button press without a modifier is 5 ms.");
            InputStateTestAccess::Press(input, VK_LCONTROL, 0);
            Check(GameplaySessionController::LocalOffsetStepMs(input) == 1, "A button press with Ctrl is 1 ms.");
            InputStateTestAccess::Release(input, VK_LCONTROL, 0);
            InputStateTestAccess::Press(input, VK_LMENU, 0);
            Check(GameplaySessionController::LocalOffsetStepMs(input) == 5, "Alt is no step modifier: 5 ms.");
            InputStateTestAccess::Release(input, VK_LMENU, 0);
            InputStateTestAccess::Press(input, VK_RSHIFT, 0);
            Check(GameplaySessionController::LocalOffsetStepMs(input) == 20, "A button press with Shift is 20 ms.");
            InputStateTestAccess::Release(input, VK_RSHIFT, 0);
            controller.SetStartHeld(false);
            WaitForGameplay(controller, ctx);
            Check(controller.CurrentState() == PlayState::Gameplay, "Releasing the hold starts the attempt.");
            controller.Shutdown();
        }

        // The metronome's cue names are the audio session's own: a retry replaces the play session (and the table of
        // its cue names), and the next attempt's beats still sound through the same registered clips.
        void CheckMetronomeAcrossSessions(const UpdateContext &ctx)
        {
            GameplayAudioSession audio(playback_, skins_);
            const GameplayLaunchRequest request; // No music: only the metronome is registered beside the hit sounds.
            const std::array beats{MetronomeBeat{RhythmTime{20'000}, true}, MetronomeBeat{RhythmTime{60'000}, false}};
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                auto session = std::make_unique<PlaySession>();
                PlayOptions options;
                options.metronome = true;
                Check(!session->SetPlayOptions(options, 120), "The default options play a 120 BPM chart.");
                if (attempt == 0)
                {
                    audio.Register(ctx.audio, *session, request);
                    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
                    while (audio.PollResourcesNow() == AudioResourceState::Loading &&
                           std::chrono::steady_clock::now() < deadline)
                        std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
                const auto clock = ctx.audio.CaptureClockSnapshot();
                RhythmTimer timer;
                timer.Start(clock.performanceCounterTicks, clock.performanceCounterFrequency, RhythmTime{});
                timer.AnchorDspClock(RhythmTime{}, clock.dspClock, clock.sampleRate);
                audio.SeekMetronome(beats, {});
                const auto before = playback_.PlaybackCount();
                audio.ScheduleMetronome(beats, {}, 1.0, timer);
                Check(playback_.PlaybackCount() == before + beats.size(),
                      "Every beat of each attempt sounds, also after the play session was replaced.");
                audio.StopAllVoices();
                session.reset(); // As a retry does: the play session and its cue names go.
            }
            audio.StopAllVoices();
        }

        void CheckTransientVoices(const UpdateContext &ctx)
        {
            InternedNameTable names; // The test's own cue names; the router finds them by text.
            const auto cueOf = [&names](const char *sound)
            { return AudioCueRequest{names.Intern(sound), names.Intern("HitSound")}; };
            for (bool musicPitch : {false,true}) for (bool hitPitch : {false,true})
            {
                GameplayAudioRouter optionRouter(playback_); std::string error;
                error = optionRouter.Initialize(ctx.audio).value_or(std::string{});
                Check(error.empty(), error.c_str());
                error = optionRouter.RegisterSound("Music.Track","probe-music.mp3",AudioLoadMode::StreamAsyncAccurate)
                    .value_or(std::string{});
                Check(error.empty(), error.c_str());
                error = optionRouter.RegisterSound("Probe.Hit","probe-hit.wav",AudioLoadMode::SampleAsync)
                    .value_or(std::string{});
                Check(error.empty(), error.c_str());
                error = optionRouter.RegisterSound("Gameplay.Metronome.Beat", "probe-click.wav",
                                                   AudioLoadMode::SampleAsync, false)
                    .value_or(std::string{});
                Check(error.empty(), error.c_str());
                PlayOptions options;options.accelerate=1.5;options.preserveMusicPitch=musicPitch;options.preserveHitSoundPitch=hitPitch;
                const auto requests=stretchRequests.size();
                error = optionRouter.ConfigurePlayback(options).value_or(std::string{});
                Check(error.empty(), error.c_str());
                Check(stretchRequests.size()==requests+(musicPitch?1:0),"Only preserved BGM requests offline stretch.");
                const std::array<AudioCueRequest, 1> hit{cueOf("Probe.Hit")};
                optionRouter.PlayNow(hit);
                Check(sampleSettings.back().pitch==(hitPitch?1.0F:1.5F),"Hit pitch can be selected independently.");
                auto ready=optionRouter.PrepareMusicAt(RhythmTime{500'000});
                const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds{2};
                while(ready==AudioResourceState::Loading&&std::chrono::steady_clock::now()<deadline)
                {std::this_thread::sleep_for(std::chrono::milliseconds{1});ready=optionRouter.PrepareMusicAt(RhythmTime{500'000});}
                Check(ready==AudioResourceState::Ready&&musicStarts.back().pitch==(musicPitch?1.0F:1.5F),"BGM pitch follows its own setting.");
                const auto clock=ctx.audio.CaptureClockSnapshot();RhythmTimer timer;
                timer.Start(clock.performanceCounterTicks,clock.performanceCounterFrequency,RhythmTime{},1.5);
                timer.AnchorDspClock(RhythmTime{},clock.dspClock,clock.sampleRate);
                std::array<AudioCueRequest, 2> clicks{cueOf("Gameplay.Metronome.Beat"),
                                                      cueOf("Gameplay.Metronome.Beat")};
                clicks[0].timelineTime=RhythmTime{200'000};clicks[1].timelineTime=RhythmTime{700'000};
                const auto before=playback_.PlaybackCount();optionRouter.Schedule(clicks,timer);
                Check(playback_.PlaybackCount()==before+2&&sampleSettings.back().pitch==1,"Future metronome clicks are polyphonic and keep their pitch.");
                optionRouter.Shutdown();
            }

            GameplayAudioRouter router(playback_);
            Check(!router.Initialize(ctx.audio), "The audio resume fixture must initialize.");
            Check(!router.RegisterSound("Probe.Hit", "probe-hit.wav", AudioLoadMode::SampleAsync),
                  "The transient sample must load.");
            Check(!router.RegisterSound("Music.Track", "probe-music.mp3", AudioLoadMode::StreamAsyncAccurate),
                  "The background music must load.");
            const auto voicesBefore = playback_.PlaybackCount();
            const std::array<AudioCueRequest, 1> cue{cueOf("Probe.Hit")};
            router.PlayNow(cue);
            Check(playback_.PlaybackCount() == voicesBefore + 1, "The old hit sound must actually be playing.");
            const auto samplesBefore = sampleStarts;
            router.StopAllVoices();
            Check(playback_.PlaybackCount() == voicesBefore, "Pause must discard the old hit sound.");
            using Preparation = AudioResourceState;
            auto ready = router.PrepareMusicAt(RhythmTime{500'000});
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
            while (ready == Preparation::Loading && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                ready = router.PrepareMusicAt(RhythmTime{500'000});
            }
            Check(ready == Preparation::Ready, "Only background music must finish seek preparation.");
            const auto clock = ctx.audio.CaptureClockSnapshot();
            RhythmTimer timer;
            timer.Start(clock.performanceCounterTicks, clock.performanceCounterFrequency, RhythmTime{500'000});
            timer.AnchorDspClock(RhythmTime{500'000}, clock.dspClock, clock.sampleRate);
            Check(router.StartPreparedMusic(RhythmTime{500'000}, timer) && sampleStarts == samplesBefore &&
                      playback_.PlaybackCount() == voicesBefore + 1,
                  "Resume must recreate background music without replaying the discarded hit sound.");
            router.StopAllVoices();
            const auto startsBeforeEnd = musicStarts.size();
            Check(router.PrepareMusicAt(RhythmTime{120'000'000}) == Preparation::Ready &&
                  router.StartPreparedMusic(RhythmTime{120'000'000}, timer) && musicStarts.size() == startsBeforeEnd,
                  "A chart beyond the music's end must resume without creating an out-of-range voice.");
            Check(playback_.PlaybackCount() == voicesBefore,
                  "A chart beyond the music's end must resume without creating an out-of-range voice.");
        }
        void CheckResourceLoadFailure(const UpdateContext &ctx)
        {
            auto loaded = TaikoMode{}.CreateSession(Pattern());
            Check(loaded.Succeeded(), "Failed-resource fixture must load its chart.");
            GameplaySessionController failed({"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_, false,
                                             std::move(loaded.session));
            failed.InitializeSession();
            failSampleLoads = true;
            failed.Start(*services_, RhythmTime{});
            failed.Update(ctx);
            Check(failed.CurrentState() == PlayState::Pause && failed.PauseMenuOpen() && !failed.CanContinue(),
                  "A failed sample must block gameplay and expose the pause menu with an error.");
            Check(failed.ErrorMessage().find("hit sound load failure") != std::string_view::npos,
                  "A failed sample must block gameplay and expose the pause menu with an error.");
            Check(failed.PreparationFailed() && !failed.AttemptStarted() &&
                      failed.ErrorSource() == GameplayErrorSource::Audio,
                  "A loading failure keeps the loading screen and names an audio error for the error line.");
            Check(!failed.ResumeFromPause(ctx, RhythmDuration{500'000}),
                  "Failed resources must not be bypassed with Resume.");
            failSampleLoads = false;
            failed.RetryFromPause(ctx);
            CompleteRetryFade(failed, ctx);
            WaitForGameplay(failed, ctx);
            Check(failed.ErrorMessage().empty() && failed.Session().CanUseHp() && failed.AttemptStarted(),
                  "Retry must reload failed resources and begin a clean attempt after recovery.");
            Check(!failed.PreparationFailed() && failed.ErrorSource() == GameplayErrorSource::None,
                  "Retry must reload failed resources and begin a clean attempt after recovery.");
            failed.Shutdown();
        }

        // A zero-second Resume continues from the paused time. ESC while it prepares reopens the menu at the
        // same time (as OpenPauseMenu does here), so repeating Resume never moves the clock.
        void CheckZeroResume(const UpdateContext &ctx)
        {
            controller_->OpenPauseMenu(ctx);
            const auto paused = controller_->Time();
            const auto finalized = session_->FinalizedNoteCount();
            for (int repeat = 0; repeat < 3; ++repeat)
            {
                Check(controller_->ResumeFromPause(ctx, RhythmDuration{}) && controller_->Time() == paused,
                      "A zero-second Resume continues from the paused time.");
                controller_->OpenPauseMenu(ctx);
                Check(controller_->PauseMenuOpen() && controller_->Time() == paused,
                      "ESC while a zero-second Resume prepares keeps the paused time.");
            }
            Check(controller_->ResumeFromPause(ctx, RhythmDuration{}), "The last zero-second Resume is accepted.");
            WaitForGameplay(*controller_, ctx);
            Check(session_->FinalizedNoteCount() == finalized &&
                      musicStarts.back().startPositionMicroseconds == static_cast<std::uint64_t>(paused.count()),
                  "A zero-second Resume keeps the judged notes and starts music at the paused time.");
            CheckClockAlignment(ctx, paused);
        }
        // The chart time the clock should show at QPC ticks: target at the last scheduled music start, which
        // ScheduleGameplay reserves 20 ms after it set the music's DSP delay.
        [[nodiscard]] RhythmTime ScheduledChartTime(const UpdateContext &ctx, RhythmTime target, std::int64_t ticks,
                                                    const double rate = 1.0) const
        {
            const auto frequency = ctx.audio.CaptureClockSnapshot().performanceCounterFrequency;
            const auto startTicks = musicScheduleTicks + frequency / 50;
            return target + RhythmDuration{static_cast<std::int64_t>(static_cast<long double>(ticks - startTicks) *
                                                                     1'000'000 * rate / frequency)};
        }
        void CheckClockAlignment(const UpdateContext &ctx, RhythmTime target)
        {
            CheckClockAlignment(ctx, target, *controller_);
        }
        void CheckClockAlignment(const UpdateContext &ctx, RhythmTime target, GameplaySessionController &controller,
                                 const double rate = 1.0)
        {
            const auto before = ctx.audio.CaptureClockSnapshot();
            InputState empty;
            controller.Update({0, ctx.totalSeconds + 1, ctx.updateIndex, empty, ctx.audio, {}});
            const auto after = ctx.audio.CaptureClockSnapshot();
            Check(controller.Time() >= ScheduledChartTime(ctx, target, before.performanceCounterTicks, rate) - RhythmDuration{5'000} &&
                      controller.Time() <= ScheduledChartTime(ctx, target, after.performanceCounterTicks, rate) + RhythmDuration{5'000},
                  "The DSP scheduling lead must also be reflected in the QPC gameplay epoch.");
        }
        void CheckSharedLifecycle(const UpdateContext &ctx)
        {
            auto created = ProbeMode{}.CreateSession({}, {});
            std::unique_ptr<GameplaySessionController> common = std::make_unique<GameplaySessionController>(
                GameplayLaunchRequest{"probe.ymp", {}, "probe-music.mp3", "Probe"}, playback_, skins_, workers_, false,
                std::move(created.session));
            common->InitializeSession();
            Check(common->CurrentState() == PlayState::Loading, "Every mode must start in Loading.");
            common->OpenPauseMenu(ctx);
            Check(common->CurrentState() == PlayState::Pause && !common->CanContinue(),
                  "ESC before asset loading must pause without enabling Resume.");
            common->Start(*services_, RhythmTime{1'000'000});
            common->Update(ctx);
            Check(common->CanContinue(), "Paused loading must finish without starting the timer.");
            failNextMusicStart = true;
            Check(common->ResumeFromPause(ctx, RhythmDuration{500'000}), "A seek request must be accepted.");
            // Music that cannot be prepared is like no music (FMT-01): the resume goes on silent and only warns.
            WaitForGameplay(*common, ctx);
            Check(common->CurrentState() == PlayState::Gameplay && common->ErrorMessage().empty() &&
                      common->MusicWarning().has_value(),
                  "A music preparation failure on Resume goes on without music and warns.");
            common->OpenPauseMenu(ctx);
            common->RetryFromPause(ctx);
            CompleteRetryFade(*common, ctx);
            Check(common->CurrentState() == PlayState::Loading, "Retry must use Loading for every mode.");
            WaitForGameplay(*common, ctx);
            Check(common->ErrorMessage().empty() && !common->MusicWarning(),
                  "A successful Retry reads the music again and clears its warning.");
            InputState empty;
            common->Update({3, ctx.totalSeconds + 3, ctx.updateIndex, empty, ctx.audio, {}});
            Check(common->CurrentState() == PlayState::Ending && common->ShouldShowResult(),
                  "A different mode must complete through the common Ending state.");
            auto result = common->TakeResult();
            Check(result && result->ModeId() == "Probe" &&
                      result->Summary().endReason == PlayEndReason::Completed,
                  "Ending must preserve a mode-specific polymorphic result.");
            {
                std::optional<ContinuingMusic> music = common->TakeContinuingMusic();
                Check(music && music->Playing() && music->AudioPath() == "probe-music.mp3",
                      "A completed play hands its playing music on.");
                Check(!common->TakeContinuingMusic(), "The music is handed on once.");
            }
            common->Update(ctx);
            Check(!common->ShouldShowResult() && !common->TakeResult(), "Ending must never generate a second result.");
        }
        void CheckCompletionEscape(const UpdateContext &ctx)
        {
            for (const bool expireLastNote : {false, true})
            {
                auto created = ProbeMode{}.CreateSession({}, {});
                GameplaySessionController controller(
                    {"probe.ymp", {}, "probe-music.mp3", "Probe"}, playback_, skins_, workers_, false,
                    std::move(created.session));
                controller.InitializeSession();
                controller.Start(*services_, RhythmTime{300'000});
                WaitForGameplay(controller, ctx);
                const auto &gear = controller.Session().Gear();
                const auto *last = gear.FindLane(1)->CurrentNote();
                Check(gear.FindLane(0)->CurrentNote() == nullptr && last,
                      "Only the second lane must still have a target before Escape.");
                if (expireLastNote)
                    std::this_thread::sleep_for(last->ExpireTime() - controller.Time() + RhythmDuration{10'000});

                InputState escape;
                InputStateTestAccess::Press(escape, VK_ESCAPE, ctx.audio.CaptureClockSnapshot().performanceCounterTicks);
                controller.Update({0, ctx.totalSeconds, ctx.updateIndex, escape, ctx.audio, {}});
                if (expireLastNote)
                {
                    Check(controller.ShouldShowResult() && !controller.PauseMenuOpen() &&
                          controller.Session().CanUseHp(),
                          "Escape must finalize the expired last target and end immediately without using pause.");
                    Check(controller.Session().FinalizedNoteCount() == 2,
                          "Escape must finalize the expired last target and end immediately without using pause.");
                    auto result = controller.TakeResult();
                    Check(result && result->Summary().endReason == PlayEndReason::Completed &&
                          result->Summary().controls.empty(),
                          "The immediate result must be a normal completion at the Escape time.");
                    Check(result->Summary().endTime == controller.Time(),
                          "The immediate result must be a normal completion at the Escape time.");
                    Check(controller.TakeContinuingMusic().has_value(),
                          "Escape after the last target completes the play and hands its music on.");
                }
                else
                    Check(controller.PauseMenuOpen() && !controller.ShouldShowResult(),
                          "Escape must open pause while any lane still has a target.");
            }
        }
        // A source of another kind (a recorded play): everything the session judges must come from it, so a controller
        // that updated the session itself would miss the notes the source leaves alone.
        void CheckOtherInputSource(const UpdateContext &ctx)
        {
            class ScriptedSource final : public IPlayInputSource
            {
              public:
                struct Record
                {
                    std::size_t calls{};
                    // The last part's events.
                    std::array<std::size_t, 2> range{};
                    RhythmTime until{};
                    bool judges{};
                };
                explicit ScriptedSource(Record &record) : record_(record) { keys_.held.Insert('M'); }
                void Judge(const PlayStretch &stretch, PlaySession &session, IPlayStepReceiver &receiver) override
                {
                    ++record_.calls;
                    record_.range = {stretch.firstEvent, stretch.endEvent};
                    record_.until = stretch.until;
                    if (record_.judges)
                        receiver.Receive(session.UpdateHolding(stretch.until, {}), false);
                }
                const PlayKeyState &Keys() const noexcept override { return keys_; }
                std::optional<PlayEnd> End() const noexcept override { return std::nullopt; }
                std::span<const AudioCueRequest> KnownCues() const noexcept override { return {}; }
                bool MoveTo(PlaySession &, RhythmTime) override { return false; }

              private:
                Record &record_;
                PlayKeyState keys_;
            };
            ScriptedSource::Record record;
            auto created = ProbeMode{}.CreateSession({}, {});
            GameplaySessionController controller({"probe.ymp", {}, "probe-music.mp3", "Probe"}, playback_, skins_,
                                                 workers_, false, std::move(created.session),
                                                 std::make_unique<ScriptedSource>(record));
            controller.InitializeSession();
            controller.Start(*services_, RhythmTime{300'000});
            WaitForGameplay(controller, ctx);
            const auto *last = controller.Session().Gear().FindLane(1)->CurrentNote();
            std::this_thread::sleep_for(last->ExpireTime() - controller.Time() + RhythmDuration{10'000});
            InputState input;
            InputStateTestAccess::Press(input, 'C', ctx.audio.CaptureClockSnapshot().performanceCounterTicks);
            const auto frame = [&] { controller.Update({0, ctx.totalSeconds, ctx.updateIndex, input, ctx.audio, {}}); };
            const auto calls = record.calls;
            frame();
            Check(controller.Time() > last->ExpireTime() && record.calls == calls + 1 && record.until == controller.Time(),
                  "Each frame must ask the source once to judge up to the frame's clock.");
            Check(controller.Session().FinalizedNoteCount() == 0 && controller.Feedback().empty(),
                  "The controller must judge nothing the source does not.");
            Check(controller.Keys().held.Contains('M') && !controller.Keys().held.Contains('C'),
                  "The keys to light are the source's, not the keyboard's.");
            record.judges = true;
            InputStateTestAccess::Begin(input);
            frame();
            Check(controller.Session().FinalizedNoteCount() == 2 && controller.Feedback().size() == 1,
                  "What the source judges must reach the screen.");
            InputStateTestAccess::Begin(input);
            const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
            InputStateTestAccess::Press(input, 'D', ticks);
            InputStateTestAccess::Press(input, VK_ESCAPE, ticks + 1);
            InputStateTestAccess::Release(input, 'D', ticks + 2);
            InputStateTestAccess::Release(input, VK_ESCAPE, ticks + 3);
            InputStateTestAccess::Press(input, VK_ESCAPE, ticks + 4);
            frame();
            Check(record.range == std::array<std::size_t, 2>{0, 1} && record.until == controller.Time(),
                  "A frame with ESC must end before the first one: no later key, and no later release of a held one.");
            Check(controller.ShouldShowResult(), "ESC is the controller's with any source.");
        }
        void CheckConfirmedRewindExample(const UpdateContext &ctx)
        {
            const auto pattern = Pattern();
            auto loaded = TaikoMode{}.CreateSession(pattern);
            Check(loaded.Succeeded(), "Confirmed measure example must load.");
            const auto timeline = MakeTimeline(pattern);
            const auto start = timeline.Compile({9, {3, 4}});
            const auto expected = timeline.Compile({5, {}});
            GameplaySessionController example(
                GameplayLaunchRequest{"probe.ymp", {}, "probe-music.mp3", "Taiko"}, playback_, skins_, workers_, false,
                std::move(loaded.session));
            example.InitializeSession();
            example.Start(*services_, start);
            WaitForGameplay(example, ctx);
            example.OpenPauseMenu(ctx);
            Check(example.RewindFromPause(ctx, 4, {}) && example.Time() == expected,
                  "Measure 10 at 3/4 must rewind four measures to measure 6 at 0/1.");
        }
        bool &verified_;
        bool rendered_{};
        int phase_{}, pausedUpdates_{};
        bool reportedUnexpectedPause_{};
        RhythmTime paused_{};
        PlaySession *session_{};
        std::optional<EngineServices> services_;
        // The chart load workers the fixture lends, as the game client does; declared before what borrows them.
        ChartLoadWorkers workers_;
        // The assets, fonts and skin selection the fixture lends, as wWinMain and the game client do; declared
        // before what borrows them.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        AudioPlaybackManager playback_;
        ScreenVisual2DManager visuals_;
        TextCatalog texts_{assets_};
        std::unique_ptr<GameplaySessionController> controller_;
        std::unique_ptr<GameplayPauseMenu> menu_;
    };
    void TestActualMusicSeek()
    {
        AudioSystem audio;
        AudioConfig config;
        config.preferredBackend = AudioOutputBackend::NoSound;
        std::string error;
        Check(Done(audio.Initialize(config, nullptr, nullptr), error), error.c_str());
        AudioPlaybackManager playback;
        GameplayAudioRouter router(playback);
        error = router.Initialize(audio).value_or(std::string{});
        Check(error.empty(), error.c_str());
        const auto path =
            std::filesystem::path("Client/Assets/Songs/Takahashi yoko - Angel Dream Handshaking/Music/angel dream hand shaking.mp3");
        error = router.RegisterSound("Music.Track", path, AudioLoadMode::StreamAsyncAccurate).value_or(std::string{});
        Check(error.empty(), error.c_str());
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while (router.PrepareResources() == AudioResourceState::Loading && std::chrono::steady_clock::now() < deadline)
        {
            audio.Update();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        Check(router.PrepareResources() == AudioResourceState::Ready && router.LastError().empty(), "Actual music must load.");
        auto clip = Made(audio.LoadSound(path, AudioLoadMode::Stream), error);
        if (!clip)
            throw std::runtime_error(error);
        const std::optional<std::uint64_t> sourceDuration = Value(clip->GetDurationMicroseconds(), error);
        Check(sourceDuration.has_value(), error.c_str());
        const std::uint64_t duration = sourceDuration.value_or(0);
        const RhythmTime nearEnd{static_cast<RhythmTime::rep>(duration - 100'000)};
        using Preparation = AudioResourceState;
        for (const auto position : {RhythmTime{1'000'000}, RhythmTime{500'000}, RhythmTime{5'000'000},
                                    RhythmTime{1'000'000}, RhythmTime{500'000}, RhythmTime{5'000'000},
                                    RhythmTime{}, nearEnd})
        {
            router.StopAllVoices();
            auto prepared = router.PrepareMusicAt(position);
            while (prepared == Preparation::Loading && std::chrono::steady_clock::now() < deadline)
            {
                audio.Update();
                playback.Update();
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                prepared = router.PrepareMusicAt(position);
            }
            Check(prepared == Preparation::Ready, "Actual MP3 seek must finish before scheduling playback.");
            auto clock = audio.CaptureClockSnapshot();
            clock.dspClock += static_cast<std::uint64_t>(clock.sampleRate) / 50;
            RhythmTimer timer;
            timer.Start(clock.performanceCounterTicks, clock.performanceCounterFrequency, position);
            timer.AnchorDspClock(position, clock.dspClock, clock.sampleRate);
            Check(router.StartPreparedMusic(position, timer), "An actual repeated seek must succeed.");
        }
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds{2};
        while (playback.PlaybackCount() != 0 && std::chrono::steady_clock::now() < end)
        {
            audio.Update();
            playback.Update();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        Check(playback.PlaybackCount() == 0,
              "A near-end seek must finish promptly instead of replaying the source from zero.");
        router.Shutdown();
        playback.StopAll();
        clip.reset();
        audio.Update();
        // Cancel an in-flight source seek and immediately close the service.
        // Retired native sounds must finish release before the audio system is closed.
        std::shared_ptr<AudioClip> pending = Made(audio.LoadSound(path, AudioLoadMode::StreamAsyncAccurate), error);
        Check(pending != nullptr, error.c_str());
        const auto cancelDeadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
        while (pending->Poll() == AudioClipStatus{AudioClipLoadState::Loading} &&
               std::chrono::steady_clock::now() < cancelDeadline)
        {
            audio.Update();
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        AudioPlaybackSettings pendingSettings;
        pendingSettings.startPaused = true;
        pendingSettings.startPositionMicroseconds = 20'000'000;
        Check(Value(playback.Play(pending, pendingSettings, nullptr), error).has_value(), error.c_str());
        playback.StopAll();
        audio.RetireClip(std::move(pending));
        audio.Shutdown();
    }
    void TestEmptyGameplayEntry()
    {
        ChartLoadWorkers workers;
        PatternDocument pattern;
        pattern.mode = "Taiko";
        auto created = TaikoMode{}.CreateSession(pattern);
        AudioPlaybackManager playback;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        GameplaySessionController controller({}, playback, skin, workers, false, std::move(created.session));
        controller.InitializeSession();
        Check(!controller.SessionReady() && controller.ChartError() && !controller.ChartError()->cause.empty(),
              "Prepared empty sessions cannot enter gameplay.");
        Check(controller.ErrorSource() == GameplayErrorSource::Chart && !controller.PrepareSession(),
              "An attempt whose chart did not open stays closed and names the chart.");
        // Every way a chart can fail to open gives its cause as a value, opened at once or on a worker.
        const auto causeOf = [&](const GameplayLaunchRequest &request, const bool onWorker) {
            GameplaySessionController attempt(request, playback, skin, workers, false);
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds{5};
            if (!onWorker)
                attempt.InitializeSession();
            while (onWorker && !attempt.ChartError() && std::chrono::steady_clock::now() < until)
            {
                Check(!attempt.PrepareSession(), "A chart that does not open is never ready.");
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            Check(attempt.ChartError().has_value() && !attempt.SessionReady(), "A chart that does not open says why.");
            return *attempt.ChartError();
        };
        for (const bool onWorker : {false, true})
        {
            const auto missing = causeOf({"youmu no such chart.ymp", {}, "unused.mp3", "Taiko"}, onWorker);
            Check(missing.location == "youmu no such chart.ymp" && !missing.cause.empty(), "A missing chart is named.");
            const auto mode = causeOf({"youmu no such chart.ymp", {}, "unused.mp3", "Mania"}, onWorker);
            Check(mode.cause.find("Unsupported game mode: Mania") != std::string::npos, "An unknown mode is named.");
        }

        const auto file = std::filesystem::temp_directory_path() /
            ("youmu-empty-entry-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".ymp");
        struct Cleanup
        {
            std::filesystem::path path;
            ~Cleanup() { std::error_code ignored; std::filesystem::remove(path, ignored); }
        } cleanup{file};
        { std::ofstream out(file); out << "[Difficulty]\nMode: Taiko\nJudgeLevel: 50\n[Pattern]\n"; }
        PlaySessionLoader loader(workers);
        loader.Start({file, {}, "unused.mp3", "Taiko"});
        std::optional<PlaySessionLoader::Result> loaded;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
        while (!(loaded = loader.Poll()) && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        Check(loaded && std::holds_alternative<std::string>(*loaded) && !std::get<std::string>(*loaded).empty(),
              "The normal song-selection loader reports an empty-chart error before scene entry.");
        for (const bool onWorker : {false, true})
            Check(causeOf({file, {}, "unused.mp3", "Taiko"}, onWorker).cause.find("no playable notes") != std::string::npos,
                  "A chart with no notes says so.");
        // A chart the controller opens itself is for a player, whatever the request's Auto says: no plate on its result,
        // and its record is kept.
        { std::ofstream out(file); out << "Version: 1\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n"; }
        GameplayLaunchRequest asked{file, {}, "unused.mp3", "Taiko"};
        asked.playOptions.autoPlay = asked.playOptions.mirror = true;
        for (const bool onWorker : {false, true})
        {
            GameplaySessionController attempt(asked, playback, skin, workers, false);
            const auto until = std::chrono::steady_clock::now() + std::chrono::seconds{5};
            if (!onWorker)
                attempt.InitializeSession();
            while (onWorker && !attempt.PrepareSession() && std::chrono::steady_clock::now() < until)
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            Check(attempt.SessionReady(), "The chart opens.");
            Check(!attempt.Session().Options().autoPlay && attempt.Session().Options().mirror,
                  "A player's session is no auto play.");
        }
    }
    // The play Scene's chart BG on the real renderer, read at song select's screen step:
    // - song select's reduced read (a 640x360 window reads the 1920x1080 BG at the 1024 step) is on the first loading
    //   frame, with no read of the Scene's own, also after the window changed size before the Scene was made;
    // - a window that grows during play reads it once more, and the old image stays on screen until the new one;
    //   song select's handle is only borrowed and stays, the Scene's own reads leave with it;
    // - a short stress of resizes during play keeps the music running and the frames coming, with bounded reads and
    //   handles;
    // - Retry shows the same BG on the loading screen again, and a re-entered Scene shows it on its first frame.
    class PlayBackgroundClient final : public IGameClient
    {
        // Counts the BG's reads and notes the BG each screen drew in the last frame.
        class Rendering final : public Visual2DRenderSystem
        {
          public:
            explicit Rendering(Visual2DRenderSystem &inner) : inner_(inner) {}
            std::size_t backgroundLoads{};
            std::vector<std::uint64_t> backgroundHandles; // Every handle a read of the BG made.
            std::uint64_t loadingImage{}, playImage{}; // 0: that screen was not drawn.
            // Renders so far. The engine runs many Updates per render when frames are fast (Release), so what the last
            // render drew can be older than the Scene's current image.
            std::size_t renders{};
            void BeginFrame() noexcept
            {
                loadingImage = playImage = 0;
                ++renders;
            }
            std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &path, const ImageFit fit) override
            {
                auto loaded = inner_.LoadImageFile(path, fit);
                if (path.filename() == L"Sky.png")
                {
                    ++backgroundLoads;
                    if (const auto *const image = std::get_if<ImageHandle>(&loaded))
                        backgroundHandles.push_back(image->value);
                }
                return loaded;
            }
            ImagePreparationStatus ImageStatus(const ImageHandle image) const override { return inner_.ImageStatus(image); }
            void FinishImageLoads() override { inner_.FinishImageLoads(); }
            std::optional<Size> GetImageSize(ImageHandle image) const noexcept override { return inner_.GetImageSize(image); }
            std::variant<ImageHandle, std::string> CreatePixelImage(std::uint32_t w, std::uint32_t h, std::span<const std::uint8_t> rgba8) override
            { return inner_.CreatePixelImage(w, h, rgba8); }
            void ReleaseImage(ImageHandle image) noexcept override { inner_.ReleaseImage(image); }
            std::uint64_t UnknownImageDraws() const noexcept override { return inner_.UnknownImageDraws(); }
            void SubmitScreen(const Visual2DCanvas &canvas, const RenderContext &ctx, Point origin, std::uint32_t z) override
            {
                const auto image = [&canvas](const std::string_view node) -> std::uint64_t {
                    const auto *found = Find(canvas.Root(), node);
                    const auto *sprite = found ? found->GetComponent<SpriteVisualComponent>() : nullptr;
                    return sprite ? sprite->Style().normalImage.value : 0;
                };
                if (Find(canvas.Root(), "Loading.Song"))
                    loadingImage = image("Loading.Background");
                if (Find(canvas.Root(), "Hud.Accuracy"))
                    playImage = image("Background");
                inner_.SubmitScreen(canvas, ctx, origin, z);
            }
            void SubmitPlane(const Visual2DCanvas &canvas, const RenderContext &ctx, const Float4x4 &world,
                             Size size, const Float4x4 &view) override
            { inner_.SubmitPlane(canvas, ctx, world, size, view); }
            std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t w,
                                                                                          std::uint32_t h) override
            { return inner_.CreateCanvasRenderTarget(w, h); }
            void RenderToTexture(const Visual2DCanvas &canvas, const RenderTargetTextureHandle &target,
                                 const RenderContext &ctx) override { inner_.RenderToTexture(canvas, target, ctx); }

          private:
            Visual2DRenderSystem &inner_;
        };
        enum class Phase { Loading, Grow, Shrink, Stress, Settle, Retry, RetryPlay, ReEntry, Done };

      public:
        explicit PlayBackgroundClient(bool &verified) : verified_(verified) {}
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig c;
            c.showWindow = false;
            c.audio.preferredBackend = AudioOutputBackend::NoSound;
            c.audioClipBackendFactory = CreateClip;
            return c;
        }
        void Initialize(const EngineServices &services) override
        {
            rendering_ = std::make_unique<Rendering>(*services.visual2DRendering);
            visuals_.Initialize(*rendering_, {SmallWindow.width, SmallWindow.height});
            background_ = assets_.ResolveDefaultSkin(L"Result/Background/Sky.png");
            services_.emplace(services);
            // Song select read the BG for the small window: the 1024 step, smaller than the 1920x1080 file. The
            // window changed from the engine's startup size before the Scene is made, as after a resolution change.
            selected_ = Enter(SmallWindow);
            Check(rendering_->backgroundLoads == 1, "Song select reads the BG once, and the loading screen adds none.");
        }
        bool Update(const UpdateContext &ctx) override
        {
            Check(ctx.totalSeconds < 40, "The play BG checks did not finish.");
            InputStateTestAccess::Begin(input_);
            const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
            const auto now = std::chrono::steady_clock::now();
            if (phase_ == Phase::Stress || phase_ == Phase::Settle)
                longestFrame_ = std::max(longestFrame_, now - lastFrame_);
            lastFrame_ = now;
            Advance(ticks);
            if (phase_ == Phase::Done)
                return false;
            scene_->Update({ctx.deltaSeconds, ctx.totalSeconds, ctx.updateIndex, input_, ctx.audio, ctx.performance},
                           scenes_);
            playback_.Update();
            visuals_.Update(ctx.deltaSeconds);
            return true;
        }
        void Render(const RenderContext &ctx) override
        {
            rendering_->BeginFrame();
            if (scene_)
                scene_->Render(ctx);
            visuals_.Render(ctx);
        }
        // The engine's own window sizes are ignored: the checks resize the Scene themselves.
        void OnResize(std::uint32_t, std::uint32_t) override {}
        void Shutdown() noexcept override
        {
            if (scene_)
                scene_->Shutdown();
            scene_.reset();
            selected_.Reset();
            again_.Reset();
            playback_.StopAll();
            visuals_.Shutdown();
            rendering_.reset();
            services_.reset();
        }

      private:
        static constexpr Size SmallWindow{640, 360};
        static constexpr std::array<Size, 4> StressWindows{Size{2560, 1440}, SmallWindow, Size{1920, 1080}, Size{800, 450}};
        static constexpr int StressFrames = 120;
        static constexpr std::size_t SettleRenders = 30;

        // Song select's handle for the window, then a new play Scene for it as song select enters one: its loading BG
        // must be that handle on its first frame, with no read of the Scene's own.
        ImageLease Enter(const Size window)
        {
            window_.SetClientSize({static_cast<std::uint32_t>(window.width), static_cast<std::uint32_t>(window.height)});
            visuals_.OnResize(static_cast<std::uint32_t>(window.width), static_cast<std::uint32_t>(window.height));
            ImageLease songSelect = RequireImageLease(visuals_, background_, ScreenImageFit(window));
            // Song select has shown it for a while: its read is done.
            rendering_->FinishImageLoads();
            const auto loads = rendering_->backgroundLoads;
            auto loaded = TaikoMode{}.CreateSession(Pattern());
            Check(loaded.Succeeded(), "Play BG fixture must load.");
            GameplayLaunchRequest request{"probe.ymp", {}, "probe-music.mp3", "Taiko"};
            request.backgroundPath = background_;
            GameplayLaunchStore store;
            store.SetValidated(request, std::move(loaded.session));
            scene_ = std::make_unique<RhythmTestScene>(store, playback_, workers_, visuals_, skins_, theme_, assets_, false,
                                                       texts_, result_);
            const EngineServices wrapped{services_->meshRendering, services_->textRendering, *rendering_, services_->audio,
                                         window_};
            scene_->Initialize(wrapped);
            Check(LoadingSprite() == songSelect.Get().value && rendering_->backgroundLoads == loads,
                  "The loading screen shows song select's handle from its first frame, without a read.");
            scene_->BeginScene();
            return songSelect;
        }
        void Resize(const Size window)
        {
            const auto width = static_cast<std::uint32_t>(window.width);
            const auto height = static_cast<std::uint32_t>(window.height);
            window_.SetClientSize({width, height});
            visuals_.OnResize(width, height);
            if (scene_)
                scene_->OnResize(width, height);
        }
        void Leave()
        {
            scene_->EndScene();
            scene_->Shutdown();
            scene_.reset();
        }
        // The live play Scene's loading BG (a re-entered Scene's loading Canvas has a later id than the first one's).
        [[nodiscard]] std::uint64_t LoadingSprite() const
        {
            const auto *node = FindOnCanvases(visuals_, "Loading.Background");
            const auto *sprite = node ? node->GetComponent<SpriteVisualComponent>() : nullptr;
            return sprite ? sprite->Style().normalImage.value : 0;
        }
        // The live play screen's BG; 0 before the play screen exists.
        [[nodiscard]] std::uint64_t PlaySprite() const
        {
            const auto *play = FindCanvasWith(visuals_, "Hud.Accuracy");
            const auto *node = play ? Find(play->Root(), "Background") : nullptr;
            const auto *sprite = node ? node->GetComponent<SpriteVisualComponent>() : nullptr;
            return sprite ? sprite->Style().normalImage.value : 0;
        }
        [[nodiscard]] bool Live(const std::uint64_t image) const
        {
            return rendering_->GetImageSize(ImageHandle{image}).has_value();
        }
        // Checks what the last frame drew and moves to the next step.
        void Advance(const std::int64_t ticks)
        {
            auto &drawn = *rendering_;
            if (phase_ == Phase::Loading)
            {
                if (!std::exchange(entered_, true))
                    InputStateTestAccess::Press(input_, VK_RETURN, ticks);
                if (drawn.playImage == 0)
                    return;
                Check(drawn.playImage == selected_.Get().value, "The play screen shows song select's handle.");
                Resize({1280, 720});
                phase_ = Phase::Grow;
                return;
            }
            if (phase_ == Phase::Grow)
            {
                if (drawn.playImage == selected_.Get().value)
                {
                    Check(Live(selected_.Get().value), "The image on screen stays while the larger one is read.");
                    return;
                }
                Check(drawn.playImage != 0 && drawn.backgroundLoads == 2, "A larger window reads the BG once more.");
                Check(Live(selected_.Get().value), "Song select still leases its picture: the Scene's grow keeps it.");
                grown_ = drawn.playImage;
                Resize(SmallWindow);
                phase_ = Phase::Shrink;
                return;
            }
            if (phase_ == Phase::Shrink)
            {
                if (++frames_ < 10)
                    return;
                Check(drawn.backgroundLoads == 2 && drawn.playImage == grown_, "A smaller window keeps the read.");
                registrations_ = visuals_.ImageCount();
                musicStartsBefore_ = musicStarts.size();
                musicResumesBefore_ = musicResumes;
                frames_ = 0;
                phase_ = Phase::Stress;
                return;
            }
            if (phase_ == Phase::Stress)
            {
                Resize(StressWindows[static_cast<std::size_t>(frames_) % StressWindows.size()]);
                if (++frames_ < StressFrames)
                    return;
                Resize({1280, 720});
                frames_ = 0;
                settleRenders_ = drawn.renders + SettleRenders;
                phase_ = Phase::Settle;
                return;
            }
            if (phase_ == Phase::Settle)
            {
                // Settled after enough renders at one window, so the last render drew the Scene's current image.
                if (drawn.renders < settleRenders_)
                    return;
                const std::uint64_t shown = PlaySprite();
                std::printf("Play BG resize stress: %d frames, longest frame %.1f ms, BG reads %zu.\n", StressFrames,
                            std::chrono::duration<double, std::milli>(longestFrame_).count(), drawn.backgroundLoads);
                Check(drawn.backgroundLoads == 3, "Resizes read the BG once per larger step reached (here 4096).");
                Check(visuals_.ImageCount() == registrations_ && shown != 0 && Live(shown),
                      "Resizes keep one BG handle on screen.");
                Check(drawn.playImage == shown, "The last render drew the play screen's current BG.");
                Check(musicStarts.size() == musicStartsBefore_ && musicResumes == musicResumesBefore_,
                      "The music keeps playing through the resizes.");
                Check(longestFrame_ < std::chrono::seconds{1}, "Resizes do not stall the frames.");
                current_ = shown;
                InputStateTestAccess::Press(input_, DefaultRestartKey, ticks);
                phase_ = Phase::Retry;
                return;
            }
            if (phase_ == Phase::Retry)
            {
                if (drawn.loadingImage == 0)
                    return;
                Check(drawn.loadingImage == current_ && drawn.backgroundLoads == 3,
                      "Retry's loading screen shows the BG it had, without a read.");
                InputStateTestAccess::Release(input_, DefaultRestartKey, ticks);
                InputStateTestAccess::Press(input_, VK_RETURN, ticks);
                phase_ = Phase::RetryPlay;
                return;
            }
            if (phase_ == Phase::RetryPlay)
            {
                if (drawn.playImage == 0)
                    return;
                Check(drawn.playImage == current_, "The retried play screen shows the same BG.");
                // Back to song select: the Scene's own reads leave with it, song select's handle stays.
                Leave();
                Check(!Live(current_) && Live(selected_.Get().value), "The Scene's leases end with it, song select's stay.");
                // In again for the 2560x1440 window: song select reads that step, and the Scene borrows it.
                again_ = Enter(StressWindows.front());
                reEntryRenders_ = drawn.renders + 1;
                phase_ = Phase::ReEntry;
                return;
            }
            // The re-entered Scene draws at least one frame, so the draw count below covers it too.
            if (drawn.renders < reEntryRenders_)
                return;
            Check(drawn.loadingImage == again_.Get().value, "The re-entered loading screen draws song select's handle.");
            Leave();
            // Song select's recent list letting its pictures go leaves no BG handle at all.
            selected_.Reset();
            again_.Reset();
            Check(std::ranges::none_of(drawn.backgroundHandles, [this](const std::uint64_t image) { return Live(image); }),
                  "No BG handle is left once the Scenes and song select released theirs.");
            Check(drawn.UnknownImageDraws() == 0, "No frame drew an image whose leases had all ended.");
            verified_ = true;
            phase_ = Phase::Done;
        }

        bool &verified_;
        Phase phase_{Phase::Loading};
        bool entered_{};
        int frames_{};
        std::uint64_t grown_{}, current_{};
        std::size_t settleRenders_{}, reEntryRenders_{};
        std::size_t registrations_{}, musicStartsBefore_{}, musicResumesBefore_{};
        std::chrono::steady_clock::time_point lastFrame_{};
        std::chrono::steady_clock::duration longestFrame_{};
        std::filesystem::path background_;
        std::optional<EngineServices> services_;
        InputState input_;
        ScreenVisual2DManager visuals_;
        // Song select's lease of the BG, and its lease for the re-entry; declared after visuals_, so they end first
        // (Shutdown also ends them).
        ImageLease selected_, again_;
        // The window the Scenes are lent (EngineServices::window): the checks resize it themselves. Declared before
        // scene_, which reads it until it is gone.
        FixedWindowSize window_{{640, 360}};
        ChartLoadWorkers workers_;
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        AudioPlaybackManager playback_;
        SceneManager scenes_;
        TextCatalog texts_{assets_};
        PlayResultSlot result_;
        std::unique_ptr<Rendering> rendering_;
        std::unique_ptr<RhythmTestScene> scene_;
    };
    // The play Scene's SKIP button against the controller: shown while SKIP is possible, hidden under the pause menu,
    // a click in the same frame as ESC does not skip (ESC is taken first and the menu opens), and a click alone skips
    // and the button stays gone. Whether the button shows is what the renderer was given to draw.
    // What the play Scene gave the renderer to draw since the flags were last cleared: the SKIP button, the pause menu
    // and the loading screen.
    class DrawnPanels final : public Visual2DRenderSystem
    {
      public:
        explicit DrawnPanels(Visual2DRenderSystem &inner) : inner_(inner) {}
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &path,
                                                             const ImageFit fit) override
        {
            auto loaded = inner_.LoadImageFile(path, fit);
            if (const auto *const image = std::get_if<ImageHandle>(&loaded); image != nullptr && path.filename() == slowImage)
                slowHandles_.insert(image->value);
            return loaded;
        }
        // A read of slowImage stays Pending until slowUntil (its read still running).
        ImagePreparationStatus ImageStatus(const ImageHandle image) const override
        {
            if (slowHandles_.contains(image.value) && std::chrono::steady_clock::now() < slowUntil)
                return ImagePreparation::Pending;
            return inner_.ImageStatus(image);
        }
        // Whether a read of slowImage is live and still running.
        [[nodiscard]] bool SlowReading() const
        {
            return !slowHandles_.empty() && std::chrono::steady_clock::now() < slowUntil;
        }
        std::optional<Size> GetImageSize(ImageHandle image) const noexcept override
        { return inner_.GetImageSize(image); }
        std::variant<ImageHandle, std::string> CreatePixelImage(std::uint32_t w, std::uint32_t h,
                                                                std::span<const std::uint8_t> rgba8) override
        { return inner_.CreatePixelImage(w, h, rgba8); }
        std::variant<ImageHandle, std::string> CreateCanvasImage(const Visual2DCanvas &canvas, std::uint32_t w,
                                                                 std::uint32_t h) override
        {
            ++canvasImages;
            return inner_.CreateCanvasImage(canvas, w, h);
        }
        void ReleaseImage(ImageHandle image) noexcept override
        {
            slowHandles_.erase(image.value);
            inner_.ReleaseImage(image);
        }
        void SubmitScreen(const Visual2DCanvas &canvas, const RenderContext &ctx, Point origin,
                          std::uint32_t z) override
        {
            skipDrawn |= FindNamedNode(canvas.Root(), "Gameplay.Skip") != nullptr;
            menuDrawn |= FindNamedNode(canvas.Root(), "Pause.Panel") != nullptr;
            loadingDrawn |= FindNamedNode(canvas.Root(), "Loading.Song") != nullptr;
            inner_.SubmitScreen(canvas, ctx, origin, z);
        }
        void SubmitPlane(const Visual2DCanvas &canvas, const RenderContext &ctx, const Float4x4 &world, Size size,
                         const Float4x4 &view) override
        { inner_.SubmitPlane(canvas, ctx, world, size, view); }
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t w,
                                                                                      std::uint32_t h) override
        { return inner_.CreateCanvasRenderTarget(w, h); }
        void RenderToTexture(const Visual2DCanvas &canvas, const RenderTargetTextureHandle &target,
                             const RenderContext &ctx) override { inner_.RenderToTexture(canvas, target, ctx); }
        struct Seen
        {
            bool skip{}, menu{}, loading{};
        };
        void Clear() noexcept { skipDrawn = menuDrawn = loadingDrawn = false; }
        // What was drawn since the last call; clears the flags.
        [[nodiscard]] Seen Take() noexcept
        {
            const Seen seen{skipDrawn, menuDrawn, loadingDrawn};
            Clear();
            return seen;
        }
        bool skipDrawn{}, menuDrawn{}, loadingDrawn{};
        std::size_t canvasImages{}; // Canvases drawn once into pictures so far.
        std::filesystem::path slowImage;
        std::chrono::steady_clock::time_point slowUntil{};

      private:
        Visual2DRenderSystem &inner_;
        std::set<std::uint64_t> slowHandles_; // Live handles of slowImage.
    };
    // The play Scene of a Taiko pattern on a hidden window with the real renderer. Each frame takes one Step, which
    // sees what the last frames drew and writes this frame's input.
    class PlaySceneClient : public IGameClient
    {
      public:
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig c;
            c.showWindow = false;
            c.windowWidth = window_.width;
            c.windowHeight = window_.height;
            c.audio.preferredBackend = AudioOutputBackend::NoSound;
            c.audioClipBackendFactory = CreateClip;
            Configure(c);
            return c;
        }
        void Initialize(const EngineServices &services) override
        {
            services_.emplace(services);
            rendering_ = std::make_unique<DrawnPanels>(*services.visual2DRendering);
            visuals_.Initialize(*rendering_, {static_cast<float>(window_.width), static_cast<float>(window_.height)});
            auto loaded = TaikoMode{options_}.CreateSession(pattern_);
            Check(loaded.Succeeded(), "The play scene fixture must load.");
            // The stress route's launch: the loading screen does not hold the start, so the attempt starts in the
            // hidden test window (never active, which would hold it) with no key pressed.
            GameplayLaunchRequest request{"probe.ymp", {}, "probe-music.mp3", "Taiko"};
            request.loadingStartWait = false;
            request.backgroundBrightness = backgroundBrightness_;
            GameplayLaunchStore store;
            store.SetValidated(request, std::move(loaded.session));
            scene_ = std::make_unique<RhythmTestScene>(store, playback_, workers_, visuals_, skins_, theme_, assets_, false, texts_, result_);
            const EngineServices wrapped{services.meshRendering, services.textRendering, *rendering_, services.audio,
                                         services.window};
            scene_->Initialize(wrapped);
            scene_->BeginScene();
        }
        bool Update(const UpdateContext &ctx) override
        {
            const bool skipShown = rendering_->skipDrawn, menuShown = rendering_->menuDrawn;
            if (ctx.totalSeconds >= 15)
                std::fprintf(stderr, "Play scene timeout: phase=%d skip=%d menu=%d\n", phase_, skipShown, menuShown);
            Check(ctx.totalSeconds < 15, "The play scene check timed out.");
            rendering_->Clear();
            InputStateTestAccess::Begin(input_);
            const auto ticks = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
            Step(skipShown, menuShown, ticks);
            scene_->Update({ctx.deltaSeconds, ctx.totalSeconds, ctx.updateIndex, input_, ctx.audio, ctx.performance}, scenes_);
            playback_.Update();
            visuals_.Update(ctx.deltaSeconds);
            return !Verified();
        }
        void Render(const RenderContext &context) override
        {
            scene_->Render(context);
            visuals_.Render(context);
            Rendered(context);
        }
        void OnResize(std::uint32_t width, std::uint32_t height) override
        {
            visuals_.OnResize(width, height);
            if (scene_)
                scene_->OnResize(width, height);
        }
        void Shutdown() noexcept override
        {
            if (scene_)
                scene_->Shutdown();
            scene_.reset();
            playback_.StopAll();
            visuals_.Shutdown();
            services_.reset();
        }

      protected:
        // backgroundBrightness: the play screen's plain background, from black (0) to its own light colour (100).
        explicit PlaySceneClient(PatternDocument pattern, const int backgroundBrightness = 100,
                                 const PlaySessionOptions &options = {}, const WindowResolution window = {1280, 720})
            : pattern_(std::move(pattern)), backgroundBrightness_(backgroundBrightness), options_(options), window_(window)
        {
        }
        // Canvases the Scene had drawn into pictures so far (the failure's screen and its halves).
        [[nodiscard]] std::size_t CanvasImages() const noexcept { return rendering_ ? rendering_->canvasImages : 0; }
        // What the fixture changes of the engine's settings; nothing by default.
        virtual void Configure(EngineConfig &) const {}
        // One step per frame; each waits for what the last frames drew.
        virtual void Step(bool skipShown, bool menuShown, std::int64_t ticks) = 0;
        [[nodiscard]] virtual bool Verified() const = 0;
        // After the frame's draws were submitted.
        virtual void Rendered(const RenderContext &) {}
        // Puts the pointer on the SKIP button (window pixels: top-left origin, +Y down).
        void PointAtSkip()
        {
            const auto *canvas = FindCanvasWith(visuals_, "Gameplay.Skip");
            const auto *button = canvas ? FindNamedNode(canvas->Root(), "Gameplay.Skip") : nullptr;
            if (!button)
                throw std::runtime_error("The SKIP button must exist to be pointed at.");
            const auto window = services_->window->ClientSize();
            const float scale = static_cast<float>(window.height) / canvas->LogicalSize().height;
            const auto bounds = button->BoundsInCanvas();
            const float x = (canvas->LogicalSize().width * 0.5F + bounds.x + bounds.width * 0.5F) * scale;
            const float y = (canvas->LogicalSize().height * 0.5F - bounds.y - bounds.height * 0.5F) * scale;
            InputStateTestAccess::Pointer(input_, x, y);
        }
        // The pointer on the SKIP button with the left button down.
        void ClickSkip()
        {
            PointAtSkip();
            InputStateTestAccess::Button(input_, true);
        }
        void Press(std::uint16_t key, std::int64_t ticks)
        {
            InputStateTestAccess::Press(input_, key, ticks);
            InputStateTestAccess::Release(input_, key, ticks + 1);
        }
        int phase_{};
        InputState input_;
        ScreenVisual2DManager visuals_;

      private:
        PatternDocument pattern_;
        int backgroundBrightness_;
        PlaySessionOptions options_;
        WindowResolution window_;
        std::optional<EngineServices> services_;
        std::unique_ptr<DrawnPanels> rendering_;
        ChartLoadWorkers workers_;
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        AudioPlaybackManager playback_;
        SceneManager scenes_;
        TextCatalog texts_{assets_};
        PlayResultSlot result_;
        std::unique_ptr<RhythmTestScene> scene_;
    };
    // A play whose chosen Lunatic gauge runs out, on the real renderer (FAIL-01): the failure shows over the play screen,
    // the screen's picture and its two halves are made once, and the halves take the screen's place within a few frames.
    // With a file name prefix it saves the frames named in Captures as <prefix><name>.png. It ends before the failure
    // does: this fixture has no result Scene to go to.
    class FailSceneClient final : public PlaySceneClient
    {
      public:
        FailSceneClient(bool &verified, std::filesystem::path capturePrefix = {}, const WindowResolution window = {1280, 720})
            : PlaySceneClient(DensePattern(), 100, Lunatic(), window), verified_(verified),
              capturePrefix_(std::move(capturePrefix)), size_(window)
        {
        }

      private:
        struct Capture
        {
            double seconds{};
            const char *name{};
        };
        // Moments of the failure, in seconds since it showed.
        static constexpr std::array<Capture, 8> Captures{{{0.05, "1-dim"},  {0.16, "2-slash"}, {0.28, "3-still"}, {0.50, "4-slide"},
                                                          {0.74, "5-word"}, {0.95, "6-word"},  {1.30, "7-apart"}, {1.66, "8-dark"}}};
        static constexpr double EndSeconds = 1.72; // Before GameplaySessionController::FailingDuration.
        [[nodiscard]] static PlaySessionOptions Lunatic()
        {
            PlaySessionOptions options;
            options.play.hpGauge = HpGaugeKind::Lunatic;
            return options;
        }
        // Notes of every small kind an eighth of a second apart, so the screen is full of them when the sixth is missed.
        [[nodiscard]] static PatternDocument DensePattern()
        {
            constexpr std::int64_t Notes = 96, NotesInMeasure = 16;
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.baseBpm = 120;
            for (std::int64_t note = 0; note < Notes; ++note)
                pattern.notes.push_back({.position = {note / NotesInMeasure, {note % NotesInMeasure, NotesInMeasure}},
                                         .keyType = note % 3 == 2 ? 2 : 1});
            return pattern;
        }
        [[nodiscard]] bool Verified() const override { return verified_; }
        // Every update is drawn, as in a window in front: a hidden window is behind every other one, and its slower
        // drawing would say nothing of a frame's cost.
        void Configure(EngineConfig &config) const override { config.backgroundRenderRateHz = std::nullopt; }
        [[nodiscard]] bool Shown(const std::string_view name) const
        {
            const auto *node = FindOnCanvases(visuals_, name);
            for (const auto *at = node; at != nullptr; at = at->Parent())
                if (!at->IsVisible())
                    return false;
            return node != nullptr;
        }
        void Step(bool, bool, std::int64_t) override
        {
            const auto now = std::chrono::steady_clock::now();
            // What the frame before this one took, from its Step to this one.
            const double frame = std::chrono::duration<double, std::milli>(now - std::exchange(lastStep_, now)).count();
            if (phase_ == 0)
            {
                if (!Shown("Gameplay.Fail"))
                {
                    Check(CanvasImages() == 0, "No picture of the screen is made before the play fails.");
                    // The frames of the play itself, once it runs: what a frame of the failure is measured against.
                    if (Shown("Hud.GameProgress") && ++playFrames_ > WarmUpFrames)
                    {
                        playSum_ += frame;
                        longestPlay_ = std::max(longestPlay_, frame);
                    }
                    return;
                }
                // The frame that just ended is the one the play failed in: the failure's nodes are made in it.
                longestStart_ = frame;
                began_ = now;
                phase_ = 1;
                return;
            }
            ++framesFailing_;
            const double seconds = std::chrono::duration<double>(now - began_).count();
            // The start of the failure makes its nodes, the screen's picture and the two halves; the rest only moves them.
            double &longest = seconds < StartSeconds ? longestStart_ : longestRest_;
            longest = std::max(longest, frame);
            // The screen's picture is taken with the frame the play failed in and the halves follow at once: long before
            // the cut needs them (the halves first move 0.20 s into the failure).
            const bool cut = Shown("Gameplay.Fail.Upper") && Shown("Gameplay.Fail.Lower");
            constexpr double NeededAtSeconds = 0.20;
            if (cut && cutFrames_ == 0)
            {
                Check(CanvasImages() == 3, "The screen's picture and its two halves are made once.");
                cutAfter_ = seconds;
                cutFrames_ = framesFailing_;
            }
            Check(cut || seconds < NeededAtSeconds, "The screen's halves are there before they move.");
            Check(!Shown("Pause.Panel"), "No pause menu opens over a failure.");
            if (captured_ < Captures.size() && seconds >= Captures[captured_].seconds)
                wanted_ = Captures[captured_++].name;
            if (seconds < EndSeconds || !SavesFinished())
                return;
            Check(CanvasImages() == 3, "Nothing more is drawn into pictures while the failure shows.");
            Check(Shown("Gameplay.Fail.WordUpper") && Shown("Gameplay.Fail.WordLower"), "The word stands on the cut screen.");
            std::printf("Failure on the play Scene: halves shown %.1f ms after it began (%d frames), %d frames in %.2f s\n",
                        cutAfter_ * 1000.0, cutFrames_, framesFailing_, seconds);
            const int counted = std::max(playFrames_ - WarmUpFrames, 1);
            std::printf("window %ux%u: a frame of the play %.2f ms on average, %.2f ms at most; the longest frame of the failure "
                        "%.2f ms in its first %.2f s, %.2f ms after that\n",
                        size_.width, size_.height, playSum_ / counted, longestPlay_, longestStart_, StartSeconds, longestRest_);
            verified_ = true;
        }
        void Rendered(const RenderContext &context) override
        {
            const std::string name = std::exchange(wanted_, {});
            if (name.empty() || capturePrefix_.empty())
                return;
            auto file = capturePrefix_;
            file += name + ".png";
            std::error_code ignored;
            std::filesystem::remove(file, ignored); // A save never replaces a file.
            saves_.push_back(context.SaveImageFile(file));
        }
        [[nodiscard]] bool SavesFinished() const
        {
            const auto finished = [](const auto &save) { return save->Finished(); };
            if (!std::ranges::all_of(saves_, finished))
                return false;
            for (const auto &save : saves_)
                Check(save->Result().outcome == ImageFileOutcome::Saved, "A capture of the failure must be saved.");
            return true;
        }
        bool &verified_;
        std::filesystem::path capturePrefix_;
        std::string wanted_; // The capture to save from this frame.
        std::vector<std::shared_ptr<const ImageFileSave>> saves_;
        std::chrono::steady_clock::time_point began_{}, lastStep_{std::chrono::steady_clock::now()};
        std::size_t captured_{};
        int framesFailing_{}, cutFrames_{};
        double cutAfter_{};
        // Frame times in milliseconds: of the play, and the longest of the failure's start and of the rest of it.
        static constexpr int WarmUpFrames = 30;
        static constexpr double StartSeconds = 0.25;
        WindowResolution size_;
        int playFrames_{};
        double playSum_{}, longestPlay_{}, longestStart_{}, longestRest_{};
    };
    // Before a late first note: SKIP shows, hides under the menu, loses to ESC in one frame and skips once on a click.
    class SkipSceneClient final : public PlaySceneClient
    {
      public:
        explicit SkipSceneClient(bool &verified) : PlaySceneClient(Pattern()), verified_(verified) {}

      private:
        [[nodiscard]] bool Verified() const override { return verified_; }
        // One step per frame; each waits for what the last frames drew.
        void Step(const bool skipShown, const bool menuShown, const std::int64_t ticks) override
        {
            InputStateTestAccess::Button(input_, false);
            switch (phase_)
            {
            case 0: // The attempt runs before its first note: SKIP shows. ESC opens the menu.
                if (!skipShown)
                    return;
                Press(VK_ESCAPE, ticks);
                phase_ = 1;
                return;
            case 1: // Under the menu SKIP is hidden. Enter resumes (Resume is selected).
                if (!menuShown)
                    return;
                Check(!skipShown, "The SKIP button hides under the pause menu.");
                Press(VK_RETURN, ticks);
                phase_ = 2;
                return;
            case 2: // Back in play, SKIP shows again. ESC and a click in one frame: ESC wins, nothing skips.
                if (!skipShown || menuShown)
                    return;
                Press(VK_ESCAPE, ticks);
                ClickSkip();
                phase_ = 3;
                return;
            case 3:
                if (!menuShown)
                    return;
                Check(!skipShown, "A click in the same frame as ESC does not skip; the menu opens.");
                Press(VK_RETURN, ticks);
                phase_ = 4;
                return;
            case 4: // SKIP is still offered (that click did not skip). A click alone skips.
                if (!skipShown || menuShown)
                    return;
                ClickSkip();
                phase_ = 5;
                return;
            default: // The button never comes back: the clock is past the target, 2 s before the first note.
                Check(!skipShown && !menuShown, "After SKIP the button is gone for good.");
                if (++framesAfterSkip_ >= 30)
                    verified_ = true;
                return;
            }
        }
        bool &verified_;
        int framesAfterSkip_{};
    };
    // A rest (notes at 0 s and 10 s) in the play Scene: the SKIP button shows once the first note has been judged;
    // the left button held on it grows it and fills it from the left, letting go midway empties it, and a full hold
    // moves the clock, so the button goes. With a capture prefix it also saves the frame before the press, half full
    // and nearly full (<prefix>before.png, <prefix>half.png, <prefix>full.png).
    class RestSkipSceneClient final : public PlaySceneClient
    {
      public:
        RestSkipSceneClient(bool &verified, const int backgroundBrightness, std::filesystem::path capturePrefix = {})
            : PlaySceneClient(RestPattern(), backgroundBrightness), verified_(verified),
              capturePrefix_(std::move(capturePrefix))
        {
        }

      private:
        [[nodiscard]] static PatternDocument RestPattern()
        {
            PatternDocument pattern;
            pattern.mode = "Taiko";
            pattern.notes.push_back({.position = {0, {}}, .keyType = 1});
            pattern.notes.push_back({.position = {5, {}}, .keyType = 1});
            return pattern;
        }
        [[nodiscard]] bool Verified() const override { return verified_; }
        // How much of the button the fill covers, 0..1; 0 while the fill is hidden.
        [[nodiscard]] double Filled() const
        {
            const auto *fill = FindOnCanvases(visuals_, "Gameplay.Skip.Hold");
            if (fill == nullptr || !fill->IsVisible() || !fill->ClipRect())
                return 0.0;
            return fill->ClipRect()->width / fill->NodeSize().width;
        }
        [[nodiscard]] float Scale() const
        {
            const auto *button = FindOnCanvases(visuals_, "Gameplay.Skip");
            return button != nullptr ? button->Transform().Scale().x : 0.0F;
        }
        void Step(const bool skipShown, bool, std::int64_t) override
        {
            // Every update forgets where the pointer is (InputState::BeginUpdate), so a hold is put back in each one.
            if (holding_)
                ClickSkip();
            // skipShown is what the last drawn frame showed: a step waits for a frame drawn since the step before it
            // (the engine updates more often than it draws).
            if (!std::exchange(drawnSinceStep_, false))
                return;
            switch (phase_)
            {
            case 0: // The first note has gone by: SKIP shows, empty and at its own size.
                if (!skipShown)
                    return;
                Check(Filled() == 0.0 && Scale() == 1.0F, "The SKIP button of a rest starts empty.");
                wanted_ = "before";
                phase_ = 1;
                return;
            case 1: // Hold the left button on it until it is a fifth full.
                StartHolding();
                if (Filled() >= 0.2)
                    phase_ = 2;
                return;
            case 2: // Let go: the next frame shows it empty again.
                Check(Scale() > 1.0F, "A held SKIP button is larger.");
                holding_ = false;
                InputStateTestAccess::Button(input_, false);
                phase_ = 3;
                return;
            case 3:
                Check(skipShown, "Letting go midway keeps the SKIP button.");
                Check(Filled() == 0.0 && Scale() == 1.0F, "Letting go midway empties the SKIP button at its own size.");
                phase_ = 4;
                return;
            case 4: // Hold to the end: the fill grows, then the clock moves and the button goes.
                if (!skipShown)
                {
                    Check(peak_ >= 0.8, "The SKIP button fills before the clock moves.");
                    phase_ = 5;
                    return;
                }
                StartHolding();
                Watch();
                return;
            default: // 2 s before the next note there is nothing left to skip, whatever the pointer does.
                Check(!skipShown, "After a rest skip the button is gone.");
                ++framesAfterSkip_;
                verified_ = framesAfterSkip_ >= 30 && SavesFinished();
                return;
            }
        }
        // The left button goes down on the SKIP button in this update and stays there.
        void StartHolding()
        {
            if (std::exchange(holding_, true))
                return;
            ClickSkip();
        }
        // Follows the fill of the hold being counted and asks for its captures: at half, and in the last frame that
        // still shows the button (two more steps like the last one would fill it; this frame draws one of them).
        void Watch()
        {
            const double filled = Filled();
            Check(filled >= peak_, "The fill only grows while the button is held.");
            const double step = filled - peak_;
            peak_ = filled;
            if (!halfWanted_ && filled >= 0.47)
            {
                halfWanted_ = true;
                wanted_ = "half";
            }
            if (!fullWanted_ && filled + step * 2 >= 1.0)
            {
                fullWanted_ = true;
                wanted_ = "full";
            }
        }
        void Rendered(const RenderContext &context) override
        {
            drawnSinceStep_ = true;
            const std::string name = std::exchange(wanted_, {});
            if (name.empty() || capturePrefix_.empty())
                return;
            auto file = capturePrefix_;
            file += name + ".png";
            std::error_code ignored;
            std::filesystem::remove(file, ignored); // A save never replaces a file.
            saves_.push_back(context.SaveImageFile(file));
        }
        [[nodiscard]] bool SavesFinished() const
        {
            const auto finished = [](const auto &save) { return save->Finished(); };
            if (!std::ranges::all_of(saves_, finished))
                return false;
            constexpr std::size_t Captures = 3; // Before the press, half full, full.
            Check(capturePrefix_.empty() || saves_.size() == Captures, "Every capture of the SKIP button must be asked for.");
            for (const auto &save : saves_)
                Check(save->Result().outcome == ImageFileOutcome::Saved, "A capture of the SKIP button must be saved.");
            return true;
        }
        bool &verified_;
        std::filesystem::path capturePrefix_;
        std::string wanted_; // The capture to save from this frame.
        std::vector<std::shared_ptr<const ImageFileSave>> saves_;
        double peak_{};
        int framesAfterSkip_{};
        bool halfWanted_{}, fullWanted_{}, drawnSinceStep_{}, holding_{};
    };
    // A resolution change before the play Scene is made, as from the options (the engine started at 1280x720): the
    // Scene takes the window's size when it starts (EngineServices::window), so its loading play settings are laid out
    // for 960x540 from the first frame, and the chart BG is read at 960x540's step like song select's, not 1280x720's.
    // No OnResize reaches the Scene after the change (the scene manager's entry notice is left out), so only the live
    // query can give it the new size. Then the window's client area collapses to nothing (the bottom edge dragged up
    // to the title bar): the size stays 960x540 and the loading screen, which lays out for it every frame, runs on.
    class WindowSizeClient final : public IGameClient
    {
      public:
        explicit WindowSizeClient(bool &verified) : verified_(verified) {}
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig c;
            c.showWindow = false;
            c.windowWidth = 1280;
            c.windowHeight = 720;
            c.audio.preferredBackend = AudioOutputBackend::NoSound;
            c.audioClipBackendFactory = CreateClip;
            return c;
        }
        void Initialize(const EngineServices &services) override
        {
            services_.emplace(services);
            visuals_.Initialize(*services.visual2DRendering, {1280, 720});
            Check(services.windowControl != nullptr, "Run lends its window control.");
            Check(!services.windowControl->SetClientSize(Changed), "The window changes size as the options do.");
        }
        bool Update(const UpdateContext &ctx) override
        {
            Check(ctx.totalSeconds < 15, "The window size checks did not finish.");
            if (!resized_)
                return true;
            if (!scene_)
            {
                Enter();
                return true;
            }
            scene_->Update(ctx, scenes_);
            playback_.Update();
            visuals_.Update(ctx.deltaSeconds);
            ++frames_;
            if (frames_ == 1)
            {
                const auto *settings = FindCanvasWith(visuals_, "Loading.Settings");
                Check(settings != nullptr, "The loading screen shows its play settings after one Update.");
                const Size viewport = settings != nullptr ? settings->ViewportSize() : Size{};
                Check(viewport.width == static_cast<float>(Changed.width) &&
                          viewport.height == static_cast<float>(Changed.height),
                      "The play settings are laid out for the window's size now, not the size the engine started at.");
                Collapse();
            }
            if (frames_ < CollapsedFrames)
                return true;
            Check(services_->window->ClientSize() == Changed, "The collapsed window keeps reporting its last size.");
            verified_ = true;
            return false;
        }
        void Render(const RenderContext &ctx) override
        {
            if (scene_)
                scene_->Render(ctx);
            visuals_.Render(ctx);
        }
        void OnResize(std::uint32_t width, std::uint32_t height) override
        {
            visuals_.OnResize(width, height);
            if (scene_)
                scene_->OnResize(width, height);
            resized_ = resized_ || WindowResolution{width, height} == Changed;
        }
        void Shutdown() noexcept override
        {
            if (scene_)
                scene_->Shutdown();
            scene_.reset();
            songSelect_.Reset();
            playback_.StopAll();
            visuals_.Shutdown();
            services_.reset();
        }

      private:
        static constexpr WindowResolution Changed{960, 540};
        // Updates of the loading screen in all, the ones after the collapse included.
        static constexpr int CollapsedFrames = 6;

        // What Windows sends when the client area is dragged down to nothing: a size with no height, then no width.
        void Collapse()
        {
            const HWND native = FindOwnEngineWindow();
            Check(native != nullptr, "The engine window exists.");
            if (native == nullptr)
                return;
            SendMessageW(native, WM_SIZE, SIZE_RESTORED, MAKELPARAM(Changed.width, 0));
            SendMessageW(native, WM_SIZE, SIZE_RESTORED, MAKELPARAM(0, Changed.height));
            Check(services_->window->ClientSize() == Changed, "A collapsed client area keeps the window's last size.");
        }

        // Song select's read of the BG for the window, then the play Scene for it, as the scene manager enters one.
        void Enter()
        {
            const auto background = assets_.ResolveDefaultSkin(L"Result/Background/Sky.png");
            const WindowResolution window = services_->window->ClientSize();
            Check(window == Changed, "The services report the window's size now.");
            songSelect_ = RequireImageLease(visuals_,
                background, ScreenImageFit({static_cast<float>(window.width), static_cast<float>(window.height)}));
            // Song select has shown it for a while: its read is done.
            services_->visual2DRendering->FinishImageLoads();
            auto loaded = TaikoMode{}.CreateSession(Pattern());
            Check(loaded.Succeeded(), "Window size fixture must load.");
            GameplayLaunchRequest request{"probe.ymp", {}, "probe-music.mp3", "Taiko"};
            request.backgroundPath = background;
            GameplayLaunchStore store;
            store.SetValidated(request, std::move(loaded.session));
            scene_ = std::make_unique<RhythmTestScene>(store, playback_, workers_, visuals_, skins_, theme_, assets_, false,
                                                       texts_, result_);
            scene_->Initialize(*services_);
            scene_->BeginScene();
            const auto *node = FindOnCanvases(visuals_, "Loading.Background");
            const auto *sprite = node ? node->GetComponent<SpriteVisualComponent>() : nullptr;
            Check(sprite && sprite->Style().normalImage.value == songSelect_.Get().value,
                  "The loading BG is read at the window's step now, the one song select holds.");
        }

        bool &verified_;
        bool resized_{};
        int frames_{};
        std::optional<EngineServices> services_;
        ScreenVisual2DManager visuals_;
        // Song select's lease of the BG; declared after visuals_, so it ends first (Shutdown also ends it).
        ImageLease songSelect_;
        ChartLoadWorkers workers_;
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        AudioPlaybackManager playback_;
        SceneManager scenes_;
        TextCatalog texts_{assets_};
        PlayResultSlot result_;
        std::unique_ptr<RhythmTestScene> scene_;
    };
    // Song select for the loading Esc checks: a route to return to, holding nothing of its own.
    class SongSelectStub final : public GameScene
    {
      public:
        void Update(const UpdateContext &, SceneManager &) override {}
        void Render(const RenderContext &) override {}
    };
    // Esc on the loading screen goes straight back to song select: no pause menu, no result, and whatever the play
    // Scene held is let go (canvases, image leases, voices, sound files) by the frame song select shows. Rounds
    // repeat the entry quickly in six ways:
    // 0. Esc in the play Scene's first frame (the chart still opening on a worker in every other such round);
    // 1. Esc after the loading screen showed for a while;
    // 2. a start key before the attempt was ready (it starts once ready), then Esc pauses, the menu's Retry, Esc in
    //    the Retry's fade (ignored), and Esc on the loading screen the Retry opened;
    // 3. Esc while the BG is still being read and the music still decoding (both slow): the decode is cancelled;
    // 4. a start key, then a hit sound fails to load and the menu opens; its Retry opens a loading screen that waits
    //    like a first entry (the early start key is forgotten), and Esc there;
    // 5. Esc while dragging the brightness slider: the dragged value is saved to Option.ini.
    // The hidden test window is never active, so without a start key the attempt waits on the loading screen.
    class LoadingEscapeClient final : public IGameClient
    {
        enum class Phase { SongSelect, Loading, Started, Menu, RetryFade, Reloaded, Failed, Dragging, Leaving };

      public:
        explicit LoadingEscapeClient(bool &verified) : verified_(verified) {}
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig c;
            c.showWindow = false;
            c.audio.preferredBackend = AudioOutputBackend::NoSound;
            c.audioClipBackendFactory = CreateClip;
            return c;
        }
        void Initialize(const EngineServices &services) override
        {
            rendering_ = std::make_unique<DrawnPanels>(*services.visual2DRendering);
            visuals_.Initialize(*rendering_, {1280, 720});
            background_ = assets_.ResolveDefaultSkin(L"Result/Background/Sky.png");
            services_.emplace(EngineServices{services.meshRendering, services.textRendering, *rendering_,
                                             services.audio, services.window});
            scenes_.Initialize(*services_);
            Check(scenes_.RegisterScene<SongSelectStub>(std::string(LobbySceneId), SceneRetention::KeepAlive),
                  "Register the song select stub.");
            std::error_code ignored;
            std::filesystem::remove_all(optionFolder_, ignored);
            std::filesystem::create_directories(optionFolder_, ignored);
            const auto loadWarning = options_.Load();
            Check(!loadWarning, "A new Option.ini loads with defaults.");
            Check(scenes_.RegisterScene<RhythmTestScene>(std::string(RhythmTestSceneId), SceneRetention::DestroyOnExit,
                                                         std::ref(store_), std::ref(playback_), std::ref(workers_),
                                                         std::ref(visuals_), std::cref(skins_), std::cref(theme_),
                                                         std::cref(assets_), false, std::ref(texts_),
                                                         std::ref(result_), std::ref(options_)),
                  "Register the play Scene.");
            Check(scenes_.Start(LobbySceneId), "Song select starts.");
            canvases_ = visuals_.CanvasCount();
            leases_ = visuals_.LiveLeases();
        }
        bool Update(const UpdateContext &ctx) override
        {
            if (ctx.totalSeconds >= TimeoutSeconds)
                std::fprintf(stderr,
                             "Loading Esc timeout: round=%d phase=%d scene=%s canvases=%zu leases=%zu voices=%zu "
                             "clips=%zu\n",
                             round_, static_cast<int>(phase_), std::string(scenes_.CurrentSceneId()).c_str(),
                             visuals_.CanvasCount(), visuals_.LiveLeases(), playback_.PlaybackCount(), liveClips);
            Check(ctx.totalSeconds < TimeoutSeconds, "The loading Esc checks timed out.");
            const auto drawn = rendering_->Take();
            InputStateTestAccess::Begin(input_);
            ticks_ = ctx.audio.CaptureClockSnapshot().performanceCounterTicks;
            if (!Step(drawn, ctx.totalSeconds))
            {
                std::printf("Loading Esc: %d rounds, longest leaving frame %.1f ms, all released within %.0f ms.\n",
                            Rounds, std::chrono::duration<double, std::milli>(longestLeave_).count(),
                            longestRelease_ * 1000.0);
                verified_ = true;
                return false;
            }
            const auto before = std::chrono::steady_clock::now();
            const UpdateContext update{ctx.deltaSeconds, ctx.totalSeconds, ctx.updateIndex, input_, ctx.audio,
                                       ctx.performance};
            static_cast<void>(scenes_.Update(update));
            if (phase_ == Phase::Leaving)
                longestLeave_ = std::max(longestLeave_, std::chrono::steady_clock::now() - before);
            playback_.Update();
            visuals_.Update(ctx.deltaSeconds);
            return true;
        }
        void Render(const RenderContext &ctx) override
        {
            scenes_.Render(ctx);
            visuals_.Render(ctx);
        }
        void OnResize(std::uint32_t width, std::uint32_t height) override
        {
            visuals_.OnResize(width, height);
            scenes_.OnResize(width, height);
        }
        void Shutdown() noexcept override
        {
            scenes_.Shutdown();
            playback_.StopAll();
            visuals_.Shutdown();
            failSampleLoads = false;
            musicDecodeMs = 0;
            std::error_code ignored;
            std::filesystem::remove_all(optionFolder_, ignored);
            services_.reset();
        }

      private:
        static constexpr int Kinds = 6, Rounds = 24, HeldFrames = 30, SlowReadMs = 1500;
        static constexpr double TimeoutSeconds = 120, FadeMargin = 0.4, SettleSeconds = 0.5, EscapeDuringRead = 0.15;
        // The brightness slider's row on the plate, in window pixels (GameplayLoadingSettings: the plate 304 wide,
        // 40 from the right, 150 high and centred; the track 20 from its left, 212 long, its row 60..96 from its top).
        static constexpr float PlateHeight = 150, TrackFromRight = 40 + 304 - 20, TrackLength = 212,
                               TrackAboveCentre = PlateHeight * .5F - 78;

        void Press(const std::uint16_t key)
        {
            InputStateTestAccess::Press(input_, key, ticks_);
            InputStateTestAccess::Release(input_, key, ticks_ + 1);
        }
        // Rests the pointer on the play settings plate (laid out in window pixels), which holds the start.
        void PointAtPlate()
        {
            const auto window = services_->window->ClientSize();
            InputStateTestAccess::Pointer(input_, static_cast<float>(window.width) - 192.0F,
                                          static_cast<float>(window.height) * 0.5F - 60.0F);
        }
        // Puts the pointer on the brightness track at percent of its length.
        void PointAtTrack(const int percent)
        {
            const auto window = services_->window->ClientSize();
            const float x = static_cast<float>(window.width) - TrackFromRight + TrackLength * percent / 100;
            InputStateTestAccess::Pointer(input_, x, static_cast<float>(window.height) * 0.5F - TrackAboveCentre);
        }
        void Enter(const double now)
        {
            const int kind = round_ % Kinds;
            GameplayLaunchRequest request{"probe.ymp", {}, "probe-music.mp3", "Taiko"};
            request.backgroundPath = background_;
            enteredAt_ = now;
            failSampleLoads = kind == 4;
            musicDecodeMs = kind == 3 ? SlowReadMs : 0;
            rendering_->slowImage = kind == 3 ? background_.filename() : std::filesystem::path{};
            rendering_->slowUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds{SlowReadMs};
            // Every other first-frame round opens its chart on a worker, which is still running when Esc comes.
            if (round_ % (Kinds * 2) == Kinds)
                store_.Set({"youmu loading escape no such chart.ymp", {}, "probe-music.mp3", "Taiko"});
            else
            {
                auto loaded = TaikoMode{}.CreateSession(Pattern());
                Check(loaded.Succeeded(), "Loading Esc fixture must load.");
                store_.SetValidated(request, std::move(loaded.session));
            }
            Check(scenes_.ChangeScene(RhythmTestSceneId), "Song select enters the play Scene.");
            phase_ = Phase::Loading;
            frames_ = 0;
        }
        void Leave()
        {
            leftAt_ = lastNow_;
            readingAtLeave_ = rendering_->SlowReading();
            cancelsAtLeave_ = musicDecodeCancels;
            Press(VK_ESCAPE);
            phase_ = Phase::Leaving;
            frames_ = 0;
        }
        [[nodiscard]] bool Released() const noexcept
        {
            const bool visuals = visuals_.CanvasCount() == canvases_ && visuals_.LiveLeases() == leases_;
            return visuals && playback_.PlaybackCount() == 0 && liveClips == 0;
        }
        // One step per frame; false once every round is done.
        bool Step(const DrawnPanels::Seen &drawn, const double now)
        {
            lastNow_ = now;
            ++frames_;
            const int kind = round_ % Kinds;
            const bool inPlay = scenes_.CurrentSceneId() == RhythmTestSceneId;
            switch (phase_)
            {
            case Phase::SongSelect:
                if (round_ == Rounds)
                    return false;
                Enter(now);
                return true;
            case Phase::Leaving:
                Check(!drawn.menu, "Esc on the loading screen opens no pause menu.");
                InputStateTestAccess::Button(input_, false);
                if (inPlay)
                {
                    Check(frames_ < 3, "Esc on the loading screen leaves for song select in the next frame.");
                    return true;
                }
                Check(scenes_.CurrentSceneId() == LobbySceneId && result_.Empty(),
                      "Esc on the loading screen goes back to song select with no result.");
                // Sound files end on the engine's audio ticks (retired clips), so this is a time, not a frame count.
                if (!Released())
                {
                    if (now - leftAt_ >= SettleSeconds)
                        std::fprintf(stderr, "Held after leaving: round=%d canvases=%zu/%zu leases=%zu/%zu voices=%zu "
                                             "clips=%zu\n",
                                     round_, visuals_.CanvasCount(), canvases_, visuals_.LiveLeases(), leases_,
                                     playback_.PlaybackCount(), liveClips);
                    Check(now - leftAt_ < SettleSeconds, "Leaving the loading screen lets go of all it held.");
                    return true;
                }
                longestRelease_ = std::max(longestRelease_, now - leftAt_);
                if (kind == 3)
                    Check(readingAtLeave_ && musicDecodeCancels == cancelsAtLeave_ + 1,
                          "Esc during the BG read and the music decode cancels the decode and drops the read.");
                if (kind == 5)
                    CheckSavedBrightness();
                ++round_;
                phase_ = Phase::SongSelect;
                return true;
            case Phase::Loading:
                Check(inPlay && !drawn.menu, "The loading screen stays until Esc or a start.");
                if (kind == 0)
                    Leave(); // The play Scene's first frame: nothing is ready yet.
                else if (kind == 1 && frames_ > HeldFrames)
                {
                    Check(!drawn.skip, "Without a start key the hidden window holds the attempt.");
                    Leave();
                }
                else if (kind == 2)
                {
                    Press('Q'); // Before the attempt is ready: it starts once ready.
                    PointAtPlate();
                    phase_ = Phase::Started;
                }
                else if (kind == 3 && drawn.loading && now - enteredAt_ >= EscapeDuringRead)
                    Leave(); // The BG still being read and the music still decoding.
                else if (kind == 4)
                {
                    Press('Q'); // Decided before the hit sounds fail.
                    phase_ = Phase::Failed;
                }
                else if (kind == 5 && drawn.loading)
                {
                    PointAtTrack(dragFrom_);
                    InputStateTestAccess::Button(input_, true);
                    phase_ = Phase::Dragging;
                    frames_ = 0;
                }
                return true;
            case Phase::Failed:
                if (!drawn.menu)
                    return true;
                // The failed preparation's menu selects Retry, which loads the hit sounds again (now readable).
                failSampleLoads = false;
                Press(VK_RETURN);
                retryAt_ = now;
                phase_ = Phase::RetryFade;
                escapeInFade_ = true; // No Esc in this fade: it is checked in kind 2.
                return true;
            case Phase::Dragging:
                PointAtTrack(dragTo_); // Still held.
                if (frames_ < 3)
                    return true;
                Leave(); // Esc with the slider in hand.
                return true;
            case Phase::Started:
                PointAtPlate();
                if (!drawn.skip)
                    return true;
                Press(VK_ESCAPE); // The attempt runs: Esc pauses as before.
                phase_ = Phase::Menu;
                return true;
            case Phase::Menu:
                PointAtPlate();
                Check(inPlay, "Esc after the start pauses the attempt and stays on the play screen.");
                if (!drawn.menu)
                    return true;
                // Down twice from Resume to Retry, then Enter, a key a frame.
                if (menuKeys_ < 2)
                {
                    Press(VK_DOWN);
                    ++menuKeys_;
                    return true;
                }
                Press(VK_RETURN);
                menuKeys_ = 0;
                retryAt_ = now;
                phase_ = Phase::RetryFade;
                return true;
            case Phase::RetryFade:
                if (kind == 2)
                    PointAtPlate();
                if (now - retryAt_ < GameplaySessionController::RetryFadeSeconds * 0.5)
                    return true;
                if (!escapeInFade_)
                {
                    Press(VK_ESCAPE); // The fade takes no input.
                    escapeInFade_ = true;
                    return true;
                }
                Check(inPlay, "Esc during a Retry's fade does not leave.");
                if (now - retryAt_ >= GameplaySessionController::RetryFadeSeconds + FadeMargin)
                {
                    phase_ = Phase::Reloaded;
                    frames_ = 0;
                }
                return true;
            case Phase::Reloaded:
                if (kind == 2)
                    PointAtPlate(); // The plate holds the restarted attempt on its loading screen.
                Check(inPlay && !drawn.menu && !drawn.skip,
                      "After the Retry the loading screen shows again, Esc in the fade opened no menu.");
                // After a failed preparation the early start key is forgotten: the loading screen waits as at first.
                if (kind == 4 && frames_ < HeldFrames)
                    return true;
                escapeInFade_ = false;
                Leave();
                return true;
            }
            return true;
        }
        // The slider's dragged value is in the options and in the file, and the next drag goes the other way.
        void CheckSavedBrightness()
        {
            Check(options_.Values().backgroundBrightness == dragTo_,
                  "Esc while dragging the brightness slider saves the dragged value.");
            Check(!options_.WriteFile(), "The game's exit writes the options.");
            OptionSettings reread(optionFolder_ / "Option.ini", assets_);
            const auto warning = reread.Load();
            Check(!warning && reread.Values().backgroundBrightness == dragTo_,
                  "The dragged brightness is in Option.ini.");
            std::swap(dragFrom_, dragTo_);
        }

        bool &verified_;
        Phase phase_{Phase::SongSelect};
        int round_{}, frames_{}, menuKeys_{};
        bool escapeInFade_{}, readingAtLeave_{};
        int dragFrom_{25}, dragTo_{75};
        std::size_t cancelsAtLeave_{};
        double retryAt_{}, leftAt_{}, lastNow_{}, longestRelease_{}, enteredAt_{};
        std::int64_t ticks_{};
        std::size_t canvases_{}, leases_{};
        std::chrono::steady_clock::duration longestLeave_{};
        std::filesystem::path background_;
        InputState input_;
        std::optional<EngineServices> services_;
        std::unique_ptr<DrawnPanels> rendering_;
        ScreenVisual2DManager visuals_;
        ChartLoadWorkers workers_;
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        AudioPlaybackManager playback_;
        TextCatalog texts_{assets_};
        PlayResultSlot result_;
        GameplayLaunchStore store_;
        const std::filesystem::path optionFolder_ = std::filesystem::temp_directory_path() / L"youmu-loading-escape";
        OptionSettings options_{optionFolder_ / "Option.ini", assets_};
        // Declared last: the play Scene it makes borrows everything above, and goes first.
        SceneManager scenes_;
    };
    // A chart that cannot be opened while its play screen loads: the loading screen names it, nothing is thrown, and
    // Esc returns to song select.
    class BrokenChartClient final : public IGameClient
    {
      public:
        explicit BrokenChartClient(bool &verified) : verified_(verified) {}
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig c;
            c.showWindow = false;
            c.audio.preferredBackend = AudioOutputBackend::NoSound;
            return c;
        }
        void Initialize(const EngineServices &services) override
        {
            visuals_.Initialize(*services.visual2DRendering, {1280, 720});
            // Song select is a route to return to; the logo stub is where the run stands until Esc asks for it.
            scenes_.Initialize(services);
            Check(scenes_.RegisterScene<SongSelectStub>(std::string(LobbySceneId), SceneRetention::KeepAlive),
                  "Register the song select stub.");
            Check(scenes_.RegisterScene<SongSelectStub>(std::string(LogoSceneId), SceneRetention::KeepAlive),
                  "Register the logo stub.");
            Check(scenes_.Start(LogoSceneId), "The logo stub starts.");
            GameplayLaunchStore store;
            store.Set({"youmu no such chart.ymp", {}, "unused.mp3", "Taiko"});
            scene_ = std::make_unique<RhythmTestScene>(store, playback_, workers_, visuals_, skins_, theme_, assets_, false, texts_, result_);
            scene_->Initialize(services);
            scene_->BeginScene();
        }
        bool Update(const UpdateContext &context) override
        {
            constexpr double TimeoutSeconds = 15;
            if (context.totalSeconds >= TimeoutSeconds)
                return false;
            scene_->Update(context, scenes_);
            visuals_.Update(context.deltaSeconds);
            if (Shows("youmu no such chart.ymp") && ++shownFrames_ >= 3)
            {
                // Shown and still running: the same frame again with Esc asks for song select, and the manager
                // moves there once the frame ends.
                InputState escape;
                InputStateTestAccess::Press(escape, VK_ESCAPE, context.audio.CaptureClockSnapshot().performanceCounterTicks);
                scene_->Update(UpdateContext{context.deltaSeconds, context.totalSeconds, context.updateIndex, escape, context.audio, context.performance}, scenes_);
                static_cast<void>(scenes_.Update(context));
                verified_ = scenes_.CurrentSceneId() == LobbySceneId;
                return false;
            }
            return true;
        }
        void Render(const RenderContext &context) override
        {
            scene_->Render(context);
            visuals_.Render(context);
        }
        void OnResize(std::uint32_t width, std::uint32_t height) override
        {
            visuals_.OnResize(width, height);
            if (scene_)
                scene_->OnResize(width, height);
        }
        void Shutdown() noexcept override
        {
            if (scene_)
                scene_->Shutdown();
            scene_.reset();
            scenes_.Shutdown();
            playback_.StopAll();
            visuals_.Shutdown();
        }

      private:
        [[nodiscard]] bool Shows(const std::string_view text)
        {
            const std::wstring wide(text.begin(), text.end());
            for (ScreenCanvasId id = 1; id <= 8; ++id)
                if (const auto *canvas = visuals_.FindCanvas(id))
                    if (const auto *location = Find(canvas->Root(), "Hud.Error.Location"))
                        if (const auto *label = location->GetComponent<TextVisualComponent>())
                            return label->Text() == wide;
            return false;
        }
        bool &verified_;
        int shownFrames_{};
        ScreenVisual2DManager visuals_;
        ChartLoadWorkers workers_;
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        SkinSetSelection skins_{assets_};
        AudioPlaybackManager playback_;
        SceneManager scenes_;
        TextCatalog texts_{assets_};
        PlayResultSlot result_;
        std::unique_ptr<RhythmTestScene> scene_;
    };
} // namespace
int main(int argc, char **argv)
{
    ReportTestFailuresWithoutWindows();
    try
    {
        if (argc > 1 && (std::string_view{argv[1]} == "--cold-start" || std::string_view{argv[1]} == "--cold-start-options"))
        {
            bool verified{};
            Check(Run(std::make_unique<ColdStartClient>(verified, std::string_view{argv[1]} == "--cold-start-options")) == 0 && verified,
                  "Cold-start presentation must deliver the very first visible-frame Don and Kat inputs.");
            std::puts("Cold-start first-frame Don/Kat input and presentation readiness passed.");
            return 0;
        }
        // One engine Run per process: a finished Run leaves its quit message on this thread.
        using Broken = BrokenImageClient::Broken;
        const std::string_view option = argc > 1 ? std::string_view{argv[1]} : std::string_view{};
        // --broken-skin-image: the file does not open. --broken-skin-read: it opens and its read fails on the worker.
        const bool brokenSkinRead = option == "--broken-skin-read";
        const bool brokenSkin = option == "--broken-skin-image" || brokenSkinRead;
        if (brokenSkin || option == "--broken-chart-background")
        {
            bool verified{};
            const Broken broken = brokenSkinRead ? Broken::SkinImageRead : Broken::SkinImageFile;
            Check(Run(std::make_unique<BrokenImageClient>(verified, brokenSkin ? broken : Broken::ChartBackground)) == 0 &&
                      verified,
                  "A broken image must settle the loading screen as before.");
            std::puts(brokenSkin ? "A broken skin image is replaced, the play goes on and the loading BG keeps its image."
                                 : "A broken chart BG only warns on the error line.");
            return 0;
        }
        if (argc > 1 && std::string_view{argv[1]} == "--broken-music")
        {
            bool verified{};
            Check(Run(std::make_unique<BrokenImageClient>(verified, Broken::Music)) == 0 && verified,
                  "Music that does not decode must warn on the error line while the play goes on.");
            std::puts("Music that does not decode plays the attempt without sound and warns on the error line.");
            return 0;
        }
        if (argc > 1 && std::string_view{argv[1]} == "--window-size")
        {
            bool verified{};
            Check(Run(std::make_unique<WindowSizeClient>(verified)) == 0 && verified,
                  "The play Scene must take the window's size now when it starts.");
            std::puts("After a resolution change the play Scene lays out and reads its BG for the new size.");
            return 0;
        }
        if (argc > 1 && std::string_view{argv[1]} == "--play-background")
        {
            bool verified{};
            Check(Run(std::make_unique<PlayBackgroundClient>(verified)) == 0 && verified,
                  "The play BG must follow song select's screen step through resizes, Retry and re-entry.");
            std::puts("The play BG shares song select's read, reads larger windows once and survives Retry and re-entry.");
            return 0;
        }
        if (argc > 1 && std::string_view{argv[1]} == "--skip-scene")
        {
            bool verified{};
            Check(Run(std::make_unique<SkipSceneClient>(verified)) == 0 && verified,
                  "The play Scene's SKIP button must follow the controller, the menu and ESC.");
            std::puts("SKIP shows before a late first note, hides under the menu, loses to ESC and skips once on a click.");
            return 0;
        }
        if (argc > 1 && std::string_view{argv[1]} == "--fail-scene")
        {
            // Optional: a file name prefix takes captures of the failure's moments ("-" for none), and a width and a
            // height after it are the window's, for the frame times it prints.
            const std::string_view prefix = argc > 2 ? std::string_view{argv[2]} : std::string_view{};
            const std::filesystem::path capturePrefix = prefix == "-" ? std::filesystem::path{} : std::filesystem::path{prefix};
            WindowResolution window{1280, 720};
            if (argc > 4)
                window = {static_cast<std::uint32_t>(std::atoi(argv[3])), static_cast<std::uint32_t>(std::atoi(argv[4]))};
            bool verified{};
            Check(Run(std::make_unique<FailSceneClient>(verified, capturePrefix, window)) == 0 && verified,
                  "The play Scene must show a failed play's failure over its cut screen.");
            std::puts("A failed play's screen is cut in two on the real renderer and its failure shows over it.");
            return 0;
        }
        if (argc > 1 && std::string_view{argv[1]} == "--rest-skip-scene")
        {
            // Optional: a file name prefix takes captures of the button (before the press, half full, nearly full),
            // and a number after it is the play screen's background brightness, 0 (black) to 100 (its own colour).
            constexpr int Bright = 100;
            const std::filesystem::path capturePrefix = argc > 2 ? std::filesystem::path{argv[2]} : std::filesystem::path{};
            const int brightness = argc > 3 ? std::atoi(argv[3]) : Bright;
            bool verified{};
            Check(Run(std::make_unique<RestSkipSceneClient>(verified, brightness, capturePrefix)) == 0 && verified,
                  "The play Scene's SKIP button must fill while it is held in a rest and move the clock when full.");
            std::puts("In a rest SKIP fills while the button is held, empties when let go and moves once full.");
            return 0;
        }
        if (argc > 1 && std::string_view{argv[1]} == "--loading-escape")
        {
            bool verified{};
            Check(Run(std::make_unique<LoadingEscapeClient>(verified)) == 0 && verified,
                  "Esc on the loading screen must go back to song select and let go of everything it held.");
            std::puts("Esc on the loading screen goes back to song select without a menu or result, releasing it all.");
            return 0;
        }
        if (argc > 1 && std::string_view{argv[1]} == "--broken-chart")
        {
            bool verified{};
            Check(Run(std::make_unique<BrokenChartClient>(verified)) == 0 && verified,
                  "A chart that does not open must be named on the loading screen, with Esc back to song select.");
            std::puts("A chart that does not open is named on the loading screen and Esc goes back to song select.");
            return 0;
        }
        TestMenu();
        TestSkipButton();
        TestSkipSpans();
        TestAudioDriftLog();
        TestSavedChoiceAndValueText();
        TestEmptyGameplayEntry();
        TestActualMusicSeek();
        bool verified{};
        Check(Run(std::make_unique<PauseClient>(verified)) == 0 && verified,
              "Native pause transport must complete.");
        std::puts("Pause menu, note restoration, eligibility, music source seeks and native rendering passed.");
        return 0;
    }
    catch (const std::exception &e)
    {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
