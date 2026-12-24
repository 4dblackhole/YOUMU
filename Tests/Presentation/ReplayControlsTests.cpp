#include <Windows.h>
#include "CanvasQueries.h"
#include "GameScene/RhythmTestScene/Submodules/ReplayControls.h"
#include "Presentation/UiKit.h"
#include "TestAssets.h"
#include "YOUMUAssets.h"
#include "../TestFailureReporting.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace PhantomCore;

namespace PhantomCore
{
struct InputStateTestAccess
{
    static void Begin(InputState &input) { input.BeginUpdate(); }
    static void Press(InputState &input, std::uint16_t key) { input.SetKey(key, true, 1); }
    static void Release(InputState &input, std::uint16_t key) { input.SetKey(key, false, 1); }
    static void Pointer(InputState &input, Point at, bool inside)
    {
        input.SetMousePosition(static_cast<std::int32_t>(std::lround(at.x)), static_cast<std::int32_t>(std::lround(at.y)), inside);
    }
    static void Button(InputState &input, bool down) { input.SetMouseButton(MouseButton::Left, down, 1); }
    // What the engine does when another program's window comes to the front.
    static void LoseWindow(InputState &input) { input.Reset(); }
};
} // namespace PhantomCore

namespace
{
    void Check(const bool value, const std::string &message)
    {
        if (value)
            return;
        std::fprintf(stderr, "CHECK FAILED: %s\n", message.c_str());
        throw std::runtime_error(message);
    }

    class NullRenderer final : public Visual2DRenderSystem
    {
      public:
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &, ImageFit) override
        {
            return ImageHandle{++loadedImages_};
        }
        std::optional<Size> GetImageSize(ImageHandle) const noexcept override { return Size{32, 32}; }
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
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override
        {
        }

      private:
        std::uint64_t loadedImages_{};
    };

    constexpr RhythmTime Seconds(const double seconds)
    {
        return RhythmTime{static_cast<std::int64_t>(seconds * 1'000'000.0)};
    }

    // The controls on a screen without a GPU, driven by a pointer and keys, and the state a replay would give them.
    // Tests keep it on the heap: the theme and the input's event buffer are large for a stack frame.
    class Desk final
    {
      public:
        explicit Desk(const std::uint32_t width = 1280, const std::uint32_t height = 720)
            : width_(width), height_(height), texts{assets}, fonts{assets}, theme{fonts}
        {
            visuals.Initialize(renderer, {static_cast<float>(width), static_cast<float>(height)});
            state.span.end = Seconds(100);
            state.time = Seconds(50);
            state.playing = true;
            state.tag = texts.Get("Replay.tag");
            controls.emplace(visuals, theme, texts);
        }
        ~Desk()
        {
            controls.reset();
            visuals.Shutdown();
        }
        Desk(const Desk &) = delete;
        Desk &operator=(const Desk &) = delete;

        void Show(const std::vector<PlayControlEvent> &events = {})
        {
            controls->Show(events, width_, height_);
            static_cast<void>(Frame());
        }
        void Resize(const std::uint32_t width, const std::uint32_t height)
        {
            width_ = width;
            height_ = height;
            visuals.OnResize(width, height);
            controls->OnResize(width, height);
        }
        // One Update with what the input holds now; the presses and releases of this frame then end.
        ReplayCommands Frame(const double seconds = 0.01)
        {
            // The engine reads the pointer's place before every Update.
            InputStateTestAccess::Pointer(input, pointer_, inside_);
            const ReplayCommands commands = controls->Update(input, state, seconds);
            visuals.Update(seconds);
            InputStateTestAccess::Begin(input);
            return commands;
        }
        ReplayCommands Key(const std::uint16_t key)
        {
            InputStateTestAccess::Press(input, key);
            const ReplayCommands commands = Frame();
            InputStateTestAccess::Release(input, key);
            Check(Empty(Frame()), "Letting a key go asks for nothing.");
            return commands;
        }
        void MoveTo(const Point window, const bool inside = true)
        {
            pointer_ = window;
            inside_ = inside;
        }
        ReplayCommands Down(const Point window)
        {
            MoveTo(window);
            InputStateTestAccess::Button(input, true);
            return Frame();
        }
        ReplayCommands Up()
        {
            InputStateTestAccess::Button(input, false);
            return Frame();
        }
        // A press and a release on the middle of a button; what the release asked for.
        ReplayCommands Click(const std::string_view name)
        {
            Check(Empty(Down(WindowPoint(Middle(name)))), "A button acts on its release.");
            return Up();
        }
        [[nodiscard]] const Visual2DNode &Node(const std::string_view name) const
        {
            const auto *node = FindOnCanvases(visuals, name);
            if (node == nullptr)
                throw std::runtime_error("Missing node " + std::string(name));
            return *node;
        }
        [[nodiscard]] std::wstring Text(const std::string_view name) const
        {
            return std::wstring(Node(name).GetComponent<TextVisualComponent>()->Text());
        }
        [[nodiscard]] Point Middle(const std::string_view name) const
        {
            const Rect bounds = Node(name).BoundsInCanvas();
            return {bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
        }
        // Canvas coordinates (from the centre, Y up) to the window's pixels (from its top left).
        [[nodiscard]] Point WindowPoint(const Point canvas) const
        {
            const float scale = static_cast<float>(height_) / 720.0F;
            return {static_cast<float>(width_) / 2 + canvas.x * scale, static_cast<float>(height_) / 2 - canvas.y * scale};
        }
        // The window's point on the bar at share (0 to 1) of its times.
        [[nodiscard]] Point BarPoint(const float share) const
        {
            return WindowPoint({BarX(share), Middle("Replay.Bar").y});
        }
        [[nodiscard]] float BarX(const float share) const
        {
            const Rect bar = Node("Replay.Bar").BoundsInCanvas();
            const float knob = theme.Replay().bar.knobSize.width;
            return bar.x + knob / 2 + (bar.width - knob) * share;
        }
        [[nodiscard]] float KnobX() const { return Middle("Slider.Knob").x; }

        [[nodiscard]] static bool Empty(const ReplayCommands &commands)
        {
            const bool transport = commands.play.has_value() || commands.speed.has_value();
            return !transport && !commands.seek.has_value() && !commands.back;
        }

      private:
        std::uint32_t width_, height_;
        Point pointer_{};
        bool inside_{};

      public:
        NullRenderer renderer;
        ScreenVisual2DManager visuals;
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts;
        const UiFonts fonts;
        const UiTheme theme;
        InputState input;
        ReplayControlsState state;
        std::optional<ReplayControls> controls;
    };

    // A pixel of a 100 second bar on 1280x720 is about 0.15 seconds, so the tests point between whole seconds.
    [[nodiscard]] bool NearSeconds(const std::optional<RhythmTime> time, const double seconds)
    {
        return time.has_value() && std::abs(static_cast<double>(time->count()) / 1e6 - seconds) < 0.3;
    }

    void TestButtonsAndKeys()
    {
        const auto owned = std::make_unique<Desk>();
        Desk &desk = *owned;
        Check(Desk::Empty(desk.Frame()) && desk.visuals.CanvasCount() == 0, "Hidden controls make no Canvas and ask nothing.");
        Check(Desk::Empty(desk.Key(VK_SPACE)) && Desk::Empty(desk.Key(VK_ESCAPE)), "Hidden controls take no key.");
        desk.Show();

        Check(desk.Click("Replay.Back").back && desk.Key(VK_ESCAPE).back, "Back and Esc go back.");
        Check(desk.Click("Replay.Play").play == false && desk.Key(VK_SPACE).play == false, "A playing replay is stopped.");
        desk.state.playing = false;
        Check(desk.Click("Replay.Play").play == true && desk.Key(VK_SPACE).play == true, "A stopped replay plays.");

        Check(desk.Click("Replay.JumpBack").seek == Seconds(45) && desk.Key(VK_LEFT).seek == Seconds(45), "-5s.");
        Check(desk.Click("Replay.JumpAhead").seek == Seconds(55) && desk.Key(VK_RIGHT).seek == Seconds(55), "+5s.");
        InputStateTestAccess::Press(desk.input, VK_LEFT);
        InputStateTestAccess::Press(desk.input, VK_RIGHT);
        Check(Desk::Empty(desk.Frame()), "Left and Right together stay.");

        Check(desk.Click("Replay.Faster").speed == 1.25 && desk.Click("Replay.Slower").speed == 0.75, "0.25 a step.");
        Check(Desk::Empty(desk.Click("Replay.Rate")), "1.00x has nothing to reset.");
        // A button lets go of a press that leaves it.
        static_cast<void>(desk.Down(desk.WindowPoint(desk.Middle("Replay.Back"))));
        desk.MoveTo(desk.WindowPoint({0, 0}));
        Check(Desk::Empty(desk.Up()), "A press dragged off its button asks nothing.");

        desk.controls->Hide();
        Check(!desk.controls->Visible() && Desk::Empty(desk.Key(VK_SPACE)), "Hidden again, no key acts.");
        desk.controls->Shutdown();
        Check(desk.visuals.CanvasCount() == 0, "The Canvas is owned and released.");
        desk.Show();
        Check(desk.Key(VK_ESCAPE).back && desk.visuals.CanvasCount() == 1, "The controls show again after Shutdown.");
    }

    void TestSpeeds()
    {
        const auto owned = std::make_unique<Desk>();
        Desk &desk = *owned;
        desk.Show();
        int steps = 0;
        while (const auto next = desk.Click("Replay.Slower").speed)
        {
            desk.state.speed = *next;
            ++steps;
        }
        Check(steps == 3 && desk.state.speed == 0.25 && !desk.Node("Replay.Slower").IsEnabled(), "0.25x is the slowest.");
        static_cast<void>(desk.Frame());
        Check(desk.Text("Replay.Rate") == L"0.25x", "The speed shows two decimals.");
        steps = 0;
        while (const auto next = desk.Click("Replay.Faster").speed)
        {
            desk.state.speed = *next;
            ++steps;
        }
        Check(steps == 7 && desk.state.speed == 2.0 && !desk.Node("Replay.Faster").IsEnabled(), "2.00x is the fastest.");
        Check(desk.Node("Replay.Slower").IsEnabled(), "Away from an end both steps work.");
        const auto line = [&desk] {
            return desk.Node("Replay.Rate").GetComponent<ButtonStyleComponent>()->Style().underlineHeight;
        };
        Check(line() > 0, "A changed speed has its gold line.");
        Check(desk.Click("Replay.Rate").speed == 1.0, "The value goes back to 1.00x.");
        desk.state.speed = 1.0;
        static_cast<void>(desk.Frame());
        Check(line() == 0 && desk.Text("Replay.Rate") == L"1.00x", "1.00x has no line.");
    }

    void TestJumpEdges()
    {
        const auto owned = std::make_unique<Desk>();
        Desk &desk = *owned;
        desk.Show();
        desk.state.time = Seconds(2);
        Check(desk.Key(VK_LEFT).seek == RhythmTime{}, "-5s stops at the start.");
        desk.state.time = RhythmTime{};
        Check(Desk::Empty(desk.Key(VK_LEFT)), "At the start -5s has nowhere to go.");
        desk.state.time = Seconds(-1.5);
        Check(Desk::Empty(desk.Key(VK_LEFT)), "Before the start -5s does not jump ahead.");
        Check(desk.Key(VK_RIGHT).seek == Seconds(3.5) && desk.Text("Replay.Time") == L"0:00", "A lead-in shows 0:00.");
        desk.state.time = Seconds(98);
        Check(desk.Key(VK_RIGHT).seek == Seconds(100), "+5s stops at the end.");
        desk.state.time = Seconds(102);
        Check(Desk::Empty(desk.Key(VK_RIGHT)) && desk.Key(VK_LEFT).seek == Seconds(97), "Past the end only -5s moves.");
        desk.state.span.end = RhythmTime{};
        Check(Desk::Empty(desk.Key(VK_LEFT)) && Desk::Empty(desk.Key(VK_RIGHT)), "Without a length nothing is sought.");
        desk.state.span = {Seconds(5), Seconds(5)};
        Check(Desk::Empty(desk.Key(VK_LEFT)) && Desk::Empty(desk.Key(VK_RIGHT)), "Two equal ends leave no way.");
        desk.state.span = {};
        Check(Desk::Empty(desk.Click("Replay.JumpBack")) && Desk::Empty(desk.Click("Replay.Bar")),
              "Without a length the bar and its buttons are off.");
        // Presses add up when the scene reports the sought time.
        desk.state.span.end = Seconds(100);
        desk.state.time = Seconds(10);
        for (int press = 0; press < 12; ++press)
            if (const auto seek = desk.Key(VK_RIGHT).seek)
                desk.state.time = *seek;
        Check(desk.state.time == Seconds(70), "Twelve quick presses are a minute.");
    }

    void TestBar()
    {
        const auto owned = std::make_unique<Desk>();
        Desk &desk = *owned;
        desk.Show();
        Check(std::abs(desk.KnobX() - desk.BarX(0.5F)) < 0.5F && desk.Text("Replay.Time") == L"0:50", "The knob shows the time.");
        Check(desk.Text("Replay.Length") == L"1:40", "The length stands after the bar.");

        // A press alone seeks, on its release.
        Check(Desk::Empty(desk.Down(desk.BarPoint(0.255F))), "The press only moves the knob.");
        Check(std::abs(desk.KnobX() - desk.BarX(0.255F)) < 1 && desk.Text("Replay.Time") == L"0:25", "The knob is at the press.");
        Check(NearSeconds(desk.Up().seek, 25.5), "The release seeks there.");
        desk.state.time = Seconds(25);

        // A drag: one seek, whatever happened on the way.
        static_cast<void>(desk.Down(desk.BarPoint(0.255F)));
        for (int step = 0; step <= 50; ++step)
        {
            desk.MoveTo(desk.BarPoint(0.255F + 0.01F * static_cast<float>(step)));
            desk.state.time += Seconds(0.01);
            Check(Desk::Empty(desk.Frame()), "A drag asks for nothing on its way.");
        }
        Check(desk.Text("Replay.Time") == L"1:15" && std::abs(desk.KnobX() - desk.BarX(0.755F)) < 1,
              "The knob and the time follow the drag, not the replay.");
        Check(NearSeconds(desk.Up().seek, 75.5) && Desk::Empty(desk.Frame()), "One seek at the release.");

        // Past the ends, also outside the window.
        static_cast<void>(desk.Down(desk.BarPoint(0.5F)));
        desk.MoveTo({-300, 900}, false);
        static_cast<void>(desk.Frame());
        Check(desk.Text("Replay.Time") == L"0:00" && desk.Up().seek == RhythmTime{}, "Left of the window is the start.");
        static_cast<void>(desk.Down(desk.BarPoint(0.5F)));
        desk.MoveTo({5000, -40}, false);
        static_cast<void>(desk.Frame());
        Check(desk.Text("Replay.Time") == L"1:40" && desk.Up().seek == Seconds(100), "Right of the window is the end.");
        desk.MoveTo({-300, 900}, false);
        Check(Desk::Empty(desk.Frame()), "The pointer outside asks nothing after the drag.");

        // The strip over and under the 8 high bar takes the press too; the screen over the strip does not.
        const Point bar = desk.BarPoint(0.4F);
        static_cast<void>(desk.Down({bar.x, bar.y - 20}));
        Check(NearSeconds(desk.Up().seek, 40), "A press a little over the bar counts.");
        static_cast<void>(desk.Down({bar.x, bar.y - 30}));
        Check(Desk::Empty(desk.Up()), "A press over the strip does not.");
    }

    [[nodiscard]] PlayControlEvent Event(const PlayControlType type, const double from, const double to)
    {
        return {type, Seconds(from), Seconds(to), 0, false};
    }

    [[nodiscard]] std::vector<const Visual2DNode *> MarksOf(const Desk &desk)
    {
        std::vector<const Visual2DNode *> marks;
        for (const auto &child : desk.Node("Replay.Bar").Children())
            if (child->Name() == "Replay.Mark")
                marks.push_back(child.get());
        return marks;
    }

    // The shown hint's "name note"; empty while none shows.
    [[nodiscard]] std::wstring HintText(const Desk &desk)
    {
        std::wstring text;
        ForEachTestCanvas(desk.visuals, [&text](const Visual2DCanvas &canvas) {
            for (const char *name : {"Tooltip.Label", "Tooltip.Note"})
                if (const auto *node = FindNamedNode(canvas.Root(), name))
                    text += (text.empty() ? L"" : L" ") + std::wstring(node->GetComponent<TextVisualComponent>()->Text());
        });
        return text;
    }

    [[nodiscard]] std::wstring HintAt(Desk &desk, const Point canvas)
    {
        desk.MoveTo(desk.WindowPoint({0, 100}));
        static_cast<void>(desk.Frame(1.0));
        desk.MoveTo(desk.WindowPoint(canvas));
        static_cast<void>(desk.Frame(1.0));
        static_cast<void>(desk.Frame(1.0));
        return HintText(desk);
    }

    // A play starts before the chart's 0: the bar's left end is its start.
    void TestLeadIn()
    {
        const auto owned = std::make_unique<Desk>();
        Desk &desk = *owned;
        desk.state.span = {Seconds(-2), Seconds(98)};
        desk.state.time = Seconds(-2);
        desk.Show({Event(PlayControlType::Pause, 23, 23), Event(PlayControlType::Pause, -2, -2)});
        Check(std::abs(desk.KnobX() - desk.BarX(0)) < 0.5F && desk.Text("Replay.Time") == L"0:00", "The start is the left end.");
        Check(Desk::Empty(desk.Key(VK_LEFT)) && desk.Key(VK_RIGHT).seek == Seconds(3), "Jumps from the start.");
        desk.state.time = Seconds(1);
        Check(desk.Key(VK_LEFT).seek == Seconds(-2), "-5s goes back into the lead-in.");
        static_cast<void>(desk.Down(desk.BarPoint(0.5F)));
        Check(NearSeconds(desk.Up().seek, 48), "The bar reads from its start.");
        static_cast<void>(desk.Down(desk.BarPoint(0.5F)));
        desk.MoveTo({-300, 700}, false);
        static_cast<void>(desk.Frame());
        Check(desk.Up().seek == Seconds(-2), "The left end keeps the whole lead-in.");
        const Rect bar = desk.Node("Replay.Bar").BoundsInCanvas();
        Check(HintAt(desk, {desk.BarX(0.25F), bar.y + bar.height / 2 + 18}) == L"Pause 0:23.0", "Marks count from the start.");
        // Another start moves the knob and the marks.
        desk.state.span.start = Seconds(-27);
        desk.state.time = Seconds(23);
        static_cast<void>(desk.Frame());
        Check(std::abs(desk.KnobX() - desk.BarX(0.4F)) < 0.5F, "A new start places the knob again.");
        Check(HintAt(desk, {desk.BarX(0.4F), bar.y + bar.height / 2 + 18}) == L"Pause 0:23.0", "And the marks.");
    }

    void TestDragInterrupted()
    {
        const auto owned = std::make_unique<Desk>();
        Desk &desk = *owned;
        desk.Show();
        const auto drag = [&desk] {
            static_cast<void>(desk.Down(desk.BarPoint(0.5F)));
            desk.MoveTo(desk.BarPoint(0.905F));
            static_cast<void>(desk.Frame());
            Check(desk.Text("Replay.Time") == L"1:30", "The drag is on.");
        };
        // Another window comes to the front.
        drag();
        InputStateTestAccess::LoseWindow(desk.input);
        Check(Desk::Empty(desk.Frame()) && Desk::Empty(desk.Frame()), "A lost window ends the drag without a seek.");
        Check(desk.Text("Replay.Time") == L"0:50" && std::abs(desk.KnobX() - desk.BarX(0.5F)) < 1, "The knob returns.");
        // The next press works.
        static_cast<void>(desk.Down(desk.BarPoint(0.2F)));
        Check(NearSeconds(desk.Up().seek, 20), "The bar works after a lost drag.");

        // Esc leaves; the release after it asks nothing.
        drag();
        InputStateTestAccess::Press(desk.input, VK_ESCAPE);
        const ReplayCommands left = desk.Frame();
        Check(left.back && !left.seek, "Esc during a drag only goes back.");
        InputStateTestAccess::Release(desk.input, VK_ESCAPE);
        Check(Desk::Empty(desk.Up()), "The dropped drag's release asks nothing.");

        // The keys of the transport during a drag.
        drag();
        InputStateTestAccess::Press(desk.input, VK_RIGHT);
        Check(Desk::Empty(desk.Frame()), "The drag decides the time, not Right.");
        InputStateTestAccess::Release(desk.input, VK_RIGHT);
        InputStateTestAccess::Press(desk.input, VK_SPACE);
        Check(desk.Frame().play == false, "Space still stops the replay under a drag.");
        InputStateTestAccess::Release(desk.input, VK_SPACE);
        Check(NearSeconds(desk.Up().seek, 90.5), "The drag goes on through Space.");

        // The length and the window change under the drag.
        drag();
        desk.state.span.end = Seconds(200);
        static_cast<void>(desk.Frame());
        Check(desk.Text("Replay.Time") == L"3:01" && desk.Text("Replay.Length") == L"3:20", "The drag reads the new length.");
        Check(NearSeconds(desk.Up().seek, 181), "The seek is in the new length.");
        desk.state.span.end = Seconds(100);
        static_cast<void>(desk.Frame());
        drag();
        desk.Resize(1920, 1080);
        desk.MoveTo(desk.BarPoint(0.3F));
        static_cast<void>(desk.Frame());
        Check(NearSeconds(desk.Up().seek, 30), "A drag goes on in a resized window.");
        drag();
        desk.state.span.end = RhythmTime{};
        static_cast<void>(desk.Frame());
        Check(Desk::Empty(desk.Up()), "A length that went away takes the drag with it.");
        desk.state.span.end = Seconds(100);
        static_cast<void>(desk.Frame());
        drag();
        desk.controls->Hide();
        desk.Show();
        Check(Desk::Empty(desk.Up()), "Hiding ends the drag.");
    }

    void TestMarks()
    {
        const auto owned = std::make_unique<Desk>();
        Desk &desk = *owned;
        desk.Show({Event(PlayControlType::Skip, 1, 12), Event(PlayControlType::Pause, 40, 40),
                   Event(PlayControlType::Rewind, 40, 30), Event(PlayControlType::Pause, 60, 60),
                   Event(PlayControlType::Resume, 60, 59), Event(PlayControlType::Retire, 80, 80)});
        const auto marks = MarksOf(desk);
        Check(marks.size() == 5, "Retire has no mark; the others have one each.");
        const Rect bar = desk.Node("Replay.Bar").BoundsInCanvas();
        const float middle = bar.y + bar.height / 2;
        int flags = 0, over = 0, under = 0;
        for (const Visual2DNode *mark : marks)
        {
            const Rect bounds = mark->BoundsInCanvas();
            Check(mark->IsVisible() && bounds.y >= bar.y && bounds.y + bounds.height <= bar.y + bar.height,
                  "A mark shows inside the strip.");
            const bool flag = FindNamedNode(*mark, "Replay.Mark.Flag") != nullptr;
            flags += static_cast<int>(flag);
            over += static_cast<int>(bounds.y + bounds.height > middle + 10);
            under += static_cast<int>(bounds.y + bounds.height <= middle - 4 + 0.01F);
        }
        Check(flags == 2 && over == 2 && under == 3, "Pauses stand over the bar, clock moves under it.");

        // Hints name the mark and its times.
        Check(HintAt(desk, {desk.BarX(0.4F), middle + 18}) == L"Pause 0:40.0", "A pause's hint.");
        Check(HintAt(desk, {desk.BarX(0.35F), middle - 13}) == L"Rewind 0:40.0 → 0:30.0", "A rewind's hint.");
        Check(HintAt(desk, {desk.BarX(0.06F), middle - 9}) == L"Skip 0:01.0 → 0:12.0", "A skip's hint.");
        Check(HintAt(desk, {desk.BarX(0.595F), middle - 9}) == L"Resume 1:00.0 → 0:59.0", "A resume's hint.");
        const auto *plate = FindOnCanvases(desk.visuals, "Tooltip.Plate");
        Check(plate != nullptr && plate->BoundsInCanvas().y >= bar.y + bar.height, "The hint covers neither bar nor marks.");
        // Straight from one mark to the next the hint changes with the pointer.
        desk.MoveTo(desk.WindowPoint({desk.BarX(0.35F), middle - 13}));
        static_cast<void>(desk.Frame(1.0));
        static_cast<void>(desk.Frame(1.0));
        Check(HintText(desk) == L"Rewind 0:40.0 → 0:30.0", "The next mark's hint replaces the last one's.");
        Check(HintAt(desk, {desk.BarX(0.8F), middle + 18}).empty(), "No mark, no hint.");

        // The arrowhead stands at the arrival: the left end going back, the right end skipping ahead.
        const auto arrowSide = [&marks](const PlayControlType type, const Desk &on) {
            const float from = on.BarX(type == PlayControlType::Skip ? 0.01F : 0.4F);
            const float to = on.BarX(type == PlayControlType::Skip ? 0.12F : 0.3F);
            return std::ranges::any_of(marks, [from, to](const Visual2DNode *mark) {
                const auto *arrow = FindNamedNode(*mark, "Replay.Mark.Arrow");
                if (arrow == nullptr)
                    return false;
                const Rect bounds = arrow->BoundsInCanvas(), whole = mark->BoundsInCanvas();
                const float x = bounds.x + bounds.width / 2;
                const bool holds = whole.x <= std::min(from, to) && whole.x + whole.width >= std::max(from, to);
                return holds && std::abs(x - to) < 1;
            });
        };
        Check(arrowSide(PlayControlType::Rewind, desk) && arrowSide(PlayControlType::Skip, desk), "Arrows at the arrivals.");

        // The bar takes a press on a mark.
        static_cast<void>(desk.Down(desk.WindowPoint({desk.BarX(0.4F), middle + 18})));
        Check(NearSeconds(desk.Up().seek, 40), "A press on a flag seeks to it.");

        // Another length moves them; a hint does not stay where its mark was.
        Check(HintAt(desk, {desk.BarX(0.4F), middle + 18}) == L"Pause 0:40.0", "A hint before the length changes.");
        desk.state.span.end = Seconds(200);
        static_cast<void>(desk.Frame());
        static_cast<void>(desk.Frame());
        Check(HintText(desk).empty(), "The mark went away under a resting pointer, and its hint with it.");
        Check(HintAt(desk, {desk.BarX(0.2F), middle + 18}) == L"Pause 0:40.0", "The marks follow the length.");
        desk.state.span.end = RhythmTime{};
        static_cast<void>(desk.Frame());
        Check(std::ranges::none_of(MarksOf(desk), [](const auto *mark) { return mark->IsVisible(); }),
              "Without a length no mark has a place.");
        // Another replay's marks replace them.
        desk.state.span.end = Seconds(100);
        desk.Show({Event(PlayControlType::Pause, 10, 10)});
        Check(MarksOf(desk).size() == 1, "The next replay shows only its own marks.");
    }

    void TestCrowdedMarks()
    {
        const auto owned = std::make_unique<Desk>();
        Desk &desk = *owned;
        // Two brackets over each other, marks at both ends, beyond them and at one point.
        desk.Show({Event(PlayControlType::Rewind, 60, 20), Event(PlayControlType::Resume, 41, 39),
                   Event(PlayControlType::Resume, 70, 70), Event(PlayControlType::Pause, 0, 0),
                   Event(PlayControlType::Pause, 100, 100), Event(PlayControlType::Pause, 103, 103),
                   Event(PlayControlType::Rewind, 103, -2)});
        const Rect bar = desk.Node("Replay.Bar").BoundsInCanvas();
        const float middle = bar.y + bar.height / 2;
        for (const Visual2DNode *mark : MarksOf(desk))
        {
            const Rect bounds = mark->BoundsInCanvas();
            Check(bounds.x >= bar.x - 0.01F && bounds.x + bounds.width <= bar.x + bar.width + 0.01F,
                  "Marks at and past the ends stay on the bar.");
            Check(bounds.width >= 4, "A resume without a lead-in is still seen.");
        }
        Check(HintAt(desk, {desk.BarX(0.4F), middle - 9}) == L"Resume 0:41.0 → 0:39.0", "The short bracket is on top.");
        Check(HintAt(desk, {desk.BarX(0.25F), middle - 13}) == L"Rewind 1:00.0 → 0:20.0", "The long one beside it.");
        Check(HintAt(desk, {desk.BarX(0.9F), middle - 13}) == L"Rewind 1:43.0 → 0:00.0", "The longest one elsewhere.");
        Check(HintAt(desk, {desk.BarX(0.0F), middle + 18}) == L"Pause 0:00.0", "A mark at the very start has its hint.");
        Check(HintAt(desk, {desk.BarX(1.0F), middle + 18}) == L"Pause 1:40.0", "One at the very end too.");
    }

    void TestLayouts()
    {
        struct Screen
        {
            std::uint32_t width, height;
        };
        // 4:3, 16:9, 16:10, 21:9, 32:9 and a 4K 16:9.
        for (const Screen screen : {Screen{1024, 768}, {1280, 720}, {1280, 800}, {2560, 1080}, {3840, 1080}, {3840, 2160}})
        {
            const std::string at = " at " + std::to_string(screen.width) + "x" + std::to_string(screen.height);
            const auto owned = std::make_unique<Desk>(screen.width, screen.height);
            Desk &desk = *owned;
            desk.state.span.end = Seconds(46 * 60 + 11);
            desk.Show({Event(PlayControlType::Pause, 100, 100)});
            const float half = 720.0F * static_cast<float>(screen.width) / static_cast<float>(screen.height) / 2;
            const Rect strip = desk.Node("Replay.Strip").BoundsInCanvas();
            Check(std::abs(strip.x + half) < 0.1F && std::abs(strip.width - half * 2) < 0.1F, "The strip fills the width" + at);
            Check(std::abs(strip.y + 360) < 0.1F && std::abs(strip.height - 48) < 0.1F, "The strip is at the bottom" + at);
            float right = strip.x;
            for (const char *name : {"Replay.Back", "Replay.Play", "Replay.JumpBack", "Replay.JumpAhead", "Replay.Time",
                                     "Replay.Bar", "Replay.Length", "Replay.Slower", "Replay.Rate", "Replay.Faster"})
            {
                const Rect part = desk.Node(name).BoundsInCanvas();
                Check(part.x >= right - 0.01F, std::string(name) + " stands after the part before it" + at);
                Check(part.y >= strip.y - 0.01F && part.y + part.height <= strip.y + strip.height + 0.01F,
                      std::string(name) + " stays in the strip" + at);
                right = part.x + part.width;
            }
            Check(right <= half - 23.9F, "The speed ends inside the screen" + at);
            Check(desk.Node("Replay.Bar").BoundsInCanvas().width > 400, "The bar has room" + at);
            const Rect tag = desk.Node("Replay.Tag").BoundsInCanvas();
            Check(std::abs(tag.x - (-half + 32)) < 0.1F && std::abs(tag.y + tag.height - (360 - 92)) < 0.1F,
                  "The plate is at the top left" + at);
            static_cast<void>(desk.Down(desk.BarPoint(0.5F)));
            const auto seek = desk.Up().seek;
            Check(seek && std::abs(static_cast<double>(seek->count()) / 1e6 - 1385.5) < 5, "The bar seeks" + at);
        }
    }

    void TestTagAndTheme()
    {
        const auto owned = std::make_unique<Desk>();
        Desk &desk = *owned;
        desk.Show();
        Check(desk.Text("Replay.Tag.Text") == L"REPLAY", "A replay says so.");
        const float replay = desk.Node("Replay.Tag").NodeSize().width;
        desk.state.tag = desk.texts.Get("Replay.autoPlay");
        static_cast<void>(desk.Frame());
        Check(desk.Text("Replay.Tag.Text") == L"AUTO PLAY" && desk.Node("Replay.Tag").NodeSize().width > replay,
              "Auto play has its own plate, as wide as its text.");
        desk.state.tag = {};
        static_cast<void>(desk.Frame());
        Check(!desk.Node("Replay.Tag").IsVisible(), "No text, no plate.");
    }

    // Quick repeated use: shows and hides, drags, jumps and speeds in turn. The nodes stay as many as at the start and
    // every command stays in range.
    void TestRepeatedUse()
    {
        const auto owned = std::make_unique<Desk>();
        Desk &desk = *owned;
        std::vector<PlayControlEvent> events;
        for (int index = 0; index < 500; ++index)
            events.push_back(Event(static_cast<PlayControlType>(index % 3), index * 0.2, index * 0.1));
        const auto began = std::chrono::steady_clock::now();
        desk.Show(events);
        const std::size_t children = desk.Node("Replay.Bar").Children().size();
        for (int round = 0; round < 1'000; ++round)
        {
            if (round % 50 == 0)
            {
                desk.controls->Hide();
                desk.Show(events);
            }
            static_cast<void>(desk.Down(desk.BarPoint(static_cast<float>(round % 11) / 10)));
            desk.MoveTo(desk.BarPoint(static_cast<float>(round % 7) / 6));
            static_cast<void>(desk.Frame());
            const auto seek = desk.Up().seek;
            Check(seek && *seek >= RhythmTime{} && *seek <= desk.state.span.end, "Every seek is on the bar.");
            desk.state.time = *seek;
            if (const auto jump = desk.Key((round % 2) != 0 ? VK_LEFT : VK_RIGHT).seek)
                desk.state.time = *jump;
            if (const auto speed = desk.Click((round % 16) < 8 ? "Replay.Faster" : "Replay.Slower").speed)
                desk.state.speed = *speed;
            Check(desk.state.speed >= 0.25 && desk.state.speed <= 2.0, "Every speed is in range.");
            if (const auto play = desk.Key(VK_SPACE).play)
                desk.state.playing = *play;
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        Check(desk.Node("Replay.Bar").Children().size() == children && desk.visuals.CanvasCount() == 1,
              "Repeated use leaves no nodes behind.");
        std::cout << "1000 rounds with 500 marks: " << seconds << " s\n";
    }
} // namespace

int main()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        TestButtonsAndKeys();
        TestSpeeds();
        TestJumpEdges();
        TestBar();
        TestLeadIn();
        TestDragInterrupted();
        TestMarks();
        TestCrowdedMarks();
        TestLayouts();
        TestTagAndTheme();
        TestRepeatedUse();
        std::cout << "Replay controls tests passed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
