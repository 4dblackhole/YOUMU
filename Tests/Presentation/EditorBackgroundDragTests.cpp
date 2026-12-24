#include "EditorBackgroundDragTests.h"
#include "Editing/ChartEditor.h"
#include "EditorScene/Submodules/EditorNodes.h"
#include "EditorTestScreen.h"
#include "Presentation/PositionDrag.h"
#include "ScopedTestFolder.h"
#include "TestAssets.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

using namespace PhantomCore;

namespace
{
    namespace fs = std::filesystem;
    using Clock = std::chrono::steady_clock;

    void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    void Write(const fs::path &path, const std::string &text)
    {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }
    [[nodiscard]] std::string ReadAll(const fs::path &path)
    {
        std::ifstream file(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), {}};
    }
    // The file's BG offset line.
    [[nodiscard]] std::string OffsetLine(const std::string &file)
    {
        const auto begin = file.find("offset:");
        Check(begin != std::string::npos, "The chart file has its BG offset.");
        return file.substr(begin, file.find('\n', begin) - begin);
    }

    // Fractions a drag along the other axis and a save must keep.
    constexpr PositionValue Authored{25.125, -40.333333333333336};

    [[nodiscard]] PositionValue OffsetOf(const PatternDocument &pattern)
    {
        return {pattern.backgroundOffsetX, pattern.backgroundOffsetY};
    }

    // The preview box in the 720-high frame (Metadata's third column, under two file rows), from its top-left.
    [[nodiscard]] Rect PreviewBox(const float frameWidth)
    {
        const float inner = frameWidth - 24 * 2 - 48 * 3;
        const float column = inner / 3.85F, width = inner * 1.05F / 3.85F;
        return {24 + (column + 48) * 2, 36 + 14 + 36 + 62 * 2 + 20, width, width * 9 / 16};
    }

    // The editor on a chart with a BG, driven by the pointer in frame units whatever the window's size.
    class Screen final : public EditorTestScreen
    {
      public:
        using EditorTestScreen::EditorTestScreen;

        void Window(const int width, const int height)
        {
            Resize(width, height);
            pixels_ = static_cast<float>(height) / 720.0F;
            frame_ = static_cast<float>(width) / pixels_;
            box_ = PreviewBox(frame_);
        }
        // Points are from the preview's centre, y down.
        void PressBox(const Point at) { Down(PixelX(at), PixelY(at)); }
        void HoldBox(const Point at) { Hold(PixelX(at), PixelY(at)); }
        void DropBox(const Point at) { Up(PixelX(at), PixelY(at)); }
        // The offset a drag of pixels `at` makes, in whole play screen units; y up.
        [[nodiscard]] PositionValue Units(const Point at) const
        {
            const float unit = box_.height / 720.0F;
            const float x = static_cast<float>(PixelX(at) - PixelX({})) / pixels_ / unit;
            const float y = static_cast<float>(PixelY({}) - PixelY(at)) / pixels_ / unit;
            return {std::round(x), std::round(y)};
        }
        // The pattern's and the BG's fields in the order Metadata declares them.
        [[nodiscard]] const Visual2DNode &Field(const std::size_t index) const
        {
            std::size_t seen = 0;
            for (const auto &child : Node("Editor.Metadata").Children())
            {
                if (child->Name() == "Field.Box" && seen++ == index)
                    return *child->Children().back();
            }
            throw std::runtime_error("Metadata has its fields.");
        }
        [[nodiscard]] std::wstring Shown(const std::size_t index) const
        {
            return std::wstring(Field(index).GetComponent<TextFieldComponent>()->Text());
        }
        [[nodiscard]] bool Shows(const PositionValue value) const
        {
            return Shown(FieldX) == editor_nodes::NumberText(value.x) && Shown(FieldY) == editor_nodes::NumberText(value.y);
        }
        // How far the drawn BG's left edge stands from the preview's, in play screen units; none while no BG is drawn.
        [[nodiscard]] std::optional<double> DrawnShift() const
        {
            const float left = box_.x;
            const float halfFrame = frame_ * .5F;
            for (const DrawPacket &packet : Packets())
            {
                const bool picture = std::holds_alternative<ImagePacket>(packet.content);
                const float frameLeft = packet.bounds.x + halfFrame;
                const bool inside = frameLeft >= left - 1 && frameLeft + packet.bounds.width <= left + box_.width + 1;
                if (picture && inside && packet.bounds.height > LargestIcon)
                    return (frameLeft - left) / (box_.height / 720.0F);
            }
            return std::nullopt;
        }
        static constexpr std::size_t FieldX = 8, FieldY = 9;

      private:
        static constexpr float LargestIcon = 60;
        [[nodiscard]] int PixelX(const Point at) const
        {
            return static_cast<int>(std::lround((box_.x + box_.width * .5F + at.x) * pixels_));
        }
        [[nodiscard]] int PixelY(const Point at) const
        {
            return static_cast<int>(std::lround((box_.y + box_.height * .5F + at.y) * pixels_));
        }
        float pixels_{1}, frame_{1280};
        Rect box_{PreviewBox(1280)};
    };

    // The shared drag on its own: whole steps, an untouched axis, the range and -0.
    void TestPositionDrag()
    {
        PositionDrag drag({100, 100}, Authored);
        drag.Follow({130, 100}, {.5F, -.5F});
        Check(drag.Value() == PositionValue{85, Authored.y}, "A moved axis lands on whole steps; the other keeps its value.");
        drag.Follow({100.2F, 99.9F}, {.5F, -.5F});
        Check(drag.Value() == Authored, "Less than half a step moves nothing.");
        drag.Follow({100, 100 - 20}, {.5F, -.5F});
        Check(drag.Value() == PositionValue{Authored.x, 0} && !std::signbit(drag.Value().y),
              "A value that rounds to nothing is 0, not -0.");
        drag.Follow({1000, 1000}, {1, 1}, {{0, 0}, {50, 60}});
        Check(drag.Value() == PositionValue{50, 60}, "The range holds the value.");
        drag.Follow({-1000, -1000}, {1, 1}, {{0, 0}, {50, 60}});
        Check(drag.Value() == PositionValue{0, 0} && drag.From() == Authored, "The start is kept for a cancel.");
    }

    void TestDrags(Screen &screen)
    {
        EditorWorkspace &state = screen.State();
        const auto offset = [&screen] { return OffsetOf(screen.Pattern()); };
        const auto revision = [&state] { return state.Document().Revision(); };
        const auto sum = [](const PositionValue from, const PositionValue by) -> PositionValue
        { return {by.x == 0 ? from.x : std::round(from.x + by.x), by.y == 0 ? from.y : std::round(from.y + by.y)}; };
        Check(screen.Shows(Authored) && !state.Document().Dirty(), "Metadata opens on the file's offset.");

        // Pressed and let go without moving.
        const auto opened = revision();
        screen.PressBox({10, 10});
        screen.HoldBox({10, 10});
        screen.DropBox({10, 10});
        Check(revision() == opened && offset() == Authored && !state.Document().Dirty(), "A press alone is no edit.");

        // Right and up: the preview and the fields follow, the document waits for the release.
        auto before = revision();
        const Point to{40, -20};
        screen.PressBox({});
        Check(screen.Shows(Authored), "A press alone moves nothing.");
        screen.HoldBox({15, 5});
        screen.HoldBox(to);
        const PositionValue moved = sum(Authored, screen.Units(to));
        Check(moved.x > 150 && moved.y > 30, "The preview is much smaller than the play screen.");
        Check(screen.Shows(moved) && revision() == before && !state.Document().Dirty(),
              "A drag shows its offset and leaves the chart as it is until the release.");
        const auto shift = screen.DrawnShift();
        Check(shift.has_value() && std::abs(*shift - moved.x) < 1, "The picture in the preview follows the pointer.");
        screen.DropBox(to);
        Check(offset() == moved && screen.Shows(moved) && state.Document().Dirty(), "The release makes the edit.");
        state.Undo();
        screen.Frame();
        Check(offset() == Authored && screen.Shows(Authored) && !state.Document().Dirty(),
              "One Undo takes the whole drag back, fractions included.");
        state.Redo();
        screen.Frame();
        Check(offset() == moved && screen.Shows(moved), "Redo moves it again.");
        state.Undo();
        screen.Frame();

        // Straight sideways: y keeps its fraction.
        screen.PressBox({});
        screen.HoldBox({30, 0});
        screen.DropBox({30, 0});
        Check(offset() == PositionValue{sum(Authored, screen.Units({30, 0})).x, Authored.y},
              "A drag along one axis keeps the other's fraction.");
        state.Undo();
        screen.Frame();

        // Out of the preview, over the fields of other columns and to the window's corner, then back in to the start.
        before = revision();
        screen.PressBox({});
        const Point corner{-800, 380};
        screen.HoldBox({-400, 200});
        screen.HoldBox(corner);
        Check(screen.Shows(sum(Authored, screen.Units(corner))), "A drag goes on outside the preview.");
        Check(!screen.DrawnShift().has_value(), "A picture moved wholly out of the preview is not drawn.");
        screen.HoldBox({});
        screen.DropBox({});
        Check(revision() == before && screen.Shows(Authored), "A drag that ends where it began is no edit.");
        screen.PressBox({});
        screen.HoldBox(corner);
        screen.DropBox(corner);
        const PositionValue away = sum(Authored, screen.Units(corner));
        Check(offset() == away, "A release outside the preview counts.");
        // The picture is out of sight; the preview still takes a drag that brings it back.
        screen.PressBox({-100, 50});
        screen.HoldBox({20, 0});
        screen.DropBox({20, 0});
        Check(offset().x > away.x && offset().y > away.y, "A picture out of sight is dragged back.");
        state.Undo();
        state.Undo();
        screen.Frame();
        Check(offset() == Authored, "Two drags are two edits.");

        // Out of the window: the picture waits where the pointer was last seen, and a release there counts, as in the
        // options.
        screen.PressBox({});
        screen.HoldBox(to);
        screen.Hold(-50, 400);
        Check(screen.Shows(moved) && offset() == Authored, "Outside the window a drag stays at its last place.");
        screen.HoldBox({15, 5});
        Check(screen.Shows(sum(Authored, screen.Units({15, 5}))), "A pointer back in the window goes on dragging.");
        screen.HoldBox(to);
        screen.Up(-50, 400);
        screen.Frame();
        Check(offset() == moved && screen.Shows(moved), "A release outside the window makes the edit.");
        state.Undo();
        screen.Frame();

        // Escape in a drag: back where it was, the editor stays open, and the button still held moves nothing more.
        before = revision();
        screen.PressBox({});
        screen.HoldBox(to);
        screen.Key(VK_ESCAPE);
        Check(screen.Shows(Authored) && !screen.Left(), "Escape puts the picture back.");
        screen.HoldBox({60, 30});
        screen.DropBox({60, 30});
        Check(revision() == before && screen.Shows(Authored), "A cancelled drag makes no edit at its release.");

        // What cuts a drag short: a release never seen, an Undo under it, another tab, another window size.
        screen.PressBox({});
        screen.HoldBox(to);
        screen.Frame(); // The button is up and its release was missed (the window lost the focus).
        screen.HoldBox(to);
        Check(revision() == before && screen.Shows(Authored), "A release that was missed cancels the drag.");
        screen.PressBox({});
        screen.HoldBox(to);
        screen.DropBox(to);
        screen.PressBox({});
        screen.HoldBox({-30, -30});
        state.Undo();
        screen.HoldBox({-35, -35});
        screen.DropBox({-35, -35});
        Check(offset() == Authored && screen.Shows(Authored), "An Undo under a drag ends it.");
        before = revision();
        screen.PressBox({});
        screen.HoldBox(to);
        state.SelectTab(EditorTab::Compose);
        screen.HoldBox(to);
        screen.DropBox(to);
        state.SelectTab(EditorTab::Metadata);
        screen.Frame();
        Check(revision() == before && screen.Shows(Authored), "Leaving the tab cancels the drag.");
    }

    // Center, and a number typed right before a drag.
    void TestFields(Screen &screen, const TextCatalog &texts)
    {
        EditorWorkspace &state = screen.State();
        const auto offset = [&screen] { return OffsetOf(screen.Pattern()); };
        const auto center = texts.Get("Options.screenPositionCenter");
        screen.Press(screen.Button(center));
        Check(offset() == PositionValue{} && screen.Shows({}), "Center takes the offset to 0.");
        const auto before = state.Document().Revision();
        screen.Press(screen.Button(center));
        Check(state.Document().Revision() == before, "Center on a centred BG is no edit.");
        state.Undo();
        screen.Frame();
        Check(offset() == Authored && screen.Shows(Authored), "One Undo takes Center back.");

        screen.Press(screen.Field(Screen::FieldX));
        const_cast<Visual2DNode &>(screen.Field(Screen::FieldX)).GetComponent<TextFieldComponent>()->SetText(L"12.5");
        screen.PressBox({});
        Check(offset() == PositionValue{12.5, Authored.y}, "A press on the preview commits the number being typed.");
        screen.HoldBox({0, -10});
        screen.DropBox({0, -10});
        Check(offset().x == 12.5 && offset().y > Authored.y, "The drag starts from the typed number.");
        state.Undo();
        state.Undo();
        screen.Frame();
        Check(offset() == Authored, "The number and the drag are an edit each.");
    }

    // The same distance on screen is the same offset at every window size: the scale follows the shown preview.
    void TestWindowSizes(Screen &screen)
    {
        struct Window
        {
            int width, height;
        };
        for (const Window window : {Window{1920, 1080}, Window{2560, 1080}, Window{960, 540}, Window{1280, 720}})
        {
            // Resized in the middle of a drag: the preview moved under the pointer, so the drag ends.
            screen.PressBox({});
            screen.HoldBox({20, 20});
            screen.Window(window.width, window.height);
            Check(screen.Shows(Authored) && OffsetOf(screen.Pattern()) == Authored, "A resize cancels the drag.");
            const Point to{36, -24};
            screen.PressBox({});
            screen.HoldBox(to);
            screen.DropBox(to);
            const PositionValue by = screen.Units(to);
            Check(OffsetOf(screen.Pattern()) == PositionValue{std::round(Authored.x + by.x), std::round(Authored.y + by.y)},
                  "A drag moves the BG with the pointer at " + std::to_string(window.width) + " wide.");
            const auto shift = screen.DrawnShift();
            Check(shift.has_value() && std::abs(*shift - OffsetOf(screen.Pattern()).x) < 2, "The preview shows it there.");
            screen.State().Undo();
            screen.Frame();
        }
    }

    // Fast drags over and over: an edit each, no node, lease or read left behind, and a frame's time.
    void TestStress(Screen &screen)
    {
        constexpr int Drags = 1000, Holds = 8, UndoLimit = 32;
        EditorWorkspace &state = screen.State();
        screen.Render();
        const auto nodes = screen.NodeCount(), leases = screen.Leases();
        const auto loads = screen.ImageLoads();
        std::vector<double> frames;
        const auto revision = state.Document().Revision();
        for (int drag = 0; drag < Drags; ++drag)
        {
            const float side = drag % 2 == 0 ? 1.0F : -1.0F;
            screen.PressBox({});
            for (int hold = 1; hold <= Holds; ++hold)
            {
                const auto begin = Clock::now();
                screen.HoldBox({side * 9 * static_cast<float>(hold), side * -5 * static_cast<float>(hold)});
                screen.Render();
                frames.push_back(std::chrono::duration<double, std::milli>(Clock::now() - begin).count());
            }
            if (drag % 10 == 9)
                screen.Key(VK_ESCAPE);
            screen.DropBox({side * 72, side * -40});
        }
        Check(state.Document().Revision() == revision + Drags - Drags / 10, "Every drag not cancelled is one edit.");
        Check(screen.NodeCount() == nodes && screen.Leases() == leases && screen.ImageLoads() == loads,
              "Drags leave no node or image behind and read the BG no more.");
        const PositionValue last = OffsetOf(screen.Pattern());
        for (int undo = 0; undo < UndoLimit * 2; ++undo)
            state.Undo();
        screen.Frame();
        Check(OffsetOf(screen.Pattern()) != last && screen.Shows(OffsetOf(screen.Pattern())),
              "A full history undoes its last drags.");
        std::ranges::sort(frames);
        std::cout << "Editor background drag: " << frames.size() << " dragged frames, median " << frames[frames.size() / 2]
                  << " ms, 99% " << frames[frames.size() * 99 / 100] << " ms, longest " << frames.back() << " ms."
                  << std::endl;
    }
} // namespace

void TestEditorBackgroundDrag(const EngineServices &services, TextCatalog &texts)
{
    TestPositionDrag();
    const ScopedTestFolder fixture(fs::temp_directory_path() / L"youmu-editor-bg-drag", L"song");
    const auto song = fixture.Path() / L"Test - Drag";
    const auto ymp = song / L"Chart/Tester - Drag/chart.ymp";
    const auto yme = ymp.parent_path() / L"chart.yme";
    const auto bg = song / L"BG/bg.png";
    Write(song / L"Music/drag.ymm", "Version: 1\nFile: sample.wav\nMusic Name 1: Drag\nArtist 1: Test\n");
    Write(song / L"Music/sample.wav", "fixture");
    Write(bg, "picture");
    PatternDocument pattern;
    pattern.mode = "Taiko";
    pattern.baseBpm = 120;
    pattern.effectFile = "chart.yme";
    pattern.backgroundFile = "bg.png";
    pattern.backgroundOffsetX = Authored.x;
    pattern.backgroundOffsetY = Authored.y;
    pattern.notes.push_back({{0, {0, 4}}, 1});
    Write(ymp, ChartEditor::WritePattern(pattern));
    Write(yme, ChartEditor::WriteEffects({}));
    const std::string authoredLine = OffsetLine(ReadAll(ymp));

    GameplayLaunchRequest request;
    request.mode = "Taiko";
    request.patternPath = ymp;
    request.effectPath = yme;
    request.songsRoot = fixture.Path();
    const BuiltInAssets assets = InstallTestAssets();
    SkinSetSelection skin{assets};
    const UiFonts fonts{assets};
    const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
    const auto open = [&] {
        auto state = std::make_unique<EditorWorkspace>(skin, request);
        state->Initialize();
        return std::make_unique<Screen>(services, texts, std::move(state), skin, *theme);
    };
    {
        const auto screen = open();
        // Another value edited and saved: the offset's line stays as the file had it.
        auto header = screen->Pattern();
        header.name = "Renamed";
        Check(!screen->State().ReplaceHeader(std::move(header)) && !screen->State().Save(), "The chart is saved.");
        Check(ReadAll(ymp).find("Renamed") != std::string::npos && OffsetLine(ReadAll(ymp)) == authoredLine,
              "A save that did not touch the offset writes it as it was.");
        screen->Frame();
        TestDrags(*screen);
        TestFields(*screen, texts);
        TestWindowSizes(*screen);
        TestStress(*screen);
        screen->PressBox({});
        screen->HoldBox({25, 25});
        screen->DropBox({25, 25});
        const PositionValue saved = OffsetOf(screen->Pattern());
        Check(!screen->State().Save(), "The dragged chart is saved.");
        const auto reread = ChartParser{}.ParsePatternFile(ymp);
        Check(reread.Succeeded() && OffsetOf(reread.document) == saved, "The file holds the dragged offset.");
        // Closed in the middle of a drag.
        screen->PressBox({});
        screen->HoldBox({5, 5});
    }
    // Without its file the chart has no BG to drag; its offset stays as it is.
    fs::remove(bg);
    const auto screen = open();
    const auto before = screen->State().Document().Revision();
    screen->PressBox({});
    screen->HoldBox({40, 20});
    screen->DropBox({40, 20});
    Check(screen->State().Document().Revision() == before, "A chart without a BG takes no drag.");
    std::cout << "Editor background drag: preview, fields, Center, cancels, window sizes and saves passed." << std::endl;
}
