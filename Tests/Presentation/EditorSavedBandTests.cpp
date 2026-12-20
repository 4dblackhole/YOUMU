#include "EditorSavedBandTests.h"
#include "EditorScene/Submodules/EditorLayout.h"
#include "EditorScene/Submodules/EditorNodes.h"
#include "EditorTestScreen.h"
#include "TestAssets.h"
#include <Windows.h>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>

using namespace PhantomCore;

namespace
{
    void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    // The editor on a new difficulty that Create has written, with the band hidden again.
    class SavedScreen final : public EditorTestScreen
    {
      public:
        SavedScreen(const EngineServices &services, TextCatalog &texts, std::unique_ptr<EditorWorkspace> state,
                    const SkinSetSelection &skin, const UiTheme &theme)
            : EditorTestScreen(services, texts, std::move(state), skin, theme)
        {
        }
        [[nodiscard]] bool Shown() const
        {
            return Node("Editor.Saved").IsVisible();
        }
        [[nodiscard]] std::wstring Text(const std::string_view name) const
        {
            return std::wstring(Node(name).GetComponent<TextVisualComponent>()->Text());
        }
        // How visible "Saved" is.
        [[nodiscard]] float Opacity() const
        {
            return Node("Editor.Saved.Title").GetComponent<TextVisualComponent>()->TextColor().alpha;
        }
        void PressSave()
        {
            Chord(VK_LCONTROL, 'S');
        }
        // A change to save.
        void Edit()
        {
            auto pattern = State().Document().Pattern();
            pattern.tags.push_back("t" + std::to_string(pattern.tags.size()));
            Check(!State().Replace(std::move(pattern), State().Document().Effects()), "The fixture takes an edit.");
        }
        [[nodiscard]] std::filesystem::path Path()
        {
            return State().Document().SourcePath();
        }
    };

    struct Fixture
    {
        const EngineServices &services;
        TextCatalog &texts;
        const SkinSetSelection &skin;
        const UiTheme &theme;

        [[nodiscard]] std::unique_ptr<SavedScreen> Open(const NewDifficultyFolder &folder) const
        {
            auto screen = std::make_unique<SavedScreen>(services, texts, folder.Open(skin, "Easy"), skin, theme);
            Check(!screen->Shown(), "Opening the editor shows no band.");
            screen->PressSave();
            Check(screen->Shown(), "Create shows the band: it writes the files.");
            screen->Pass(5);
            Check(!screen->Shown(), "The band goes by itself.");
            return screen;
        }
    };

    // Two seconds whole, 0.3 fading, then gone; a save while it shows or fades starts it over.
    void TestTime(const Fixture &fixture)
    {
        const NewDifficultyFolder folder(L"band-time");
        const auto owner = fixture.Open(folder);
        SavedScreen &screen = *owner;
        screen.Edit();
        screen.PressSave();
        Check(screen.Shown() && screen.Opacity() == 1.0F && !screen.State().Document().Dirty(),
              "A save shows the band whole.");
        Check(screen.Text("Editor.Saved.Title") == L"Saved" &&
                  screen.Text("Editor.Saved.File") == screen.Path().filename().wstring(),
              "The band says Saved and the file's name.");
        Check(screen.Text("Editor.Status").empty(), "The status line says nothing about a save.");
        screen.Pass(1.95);
        Check(screen.Opacity() == 1.0F, "The band is whole for two seconds.");
        screen.Pass(.2);
        Check(std::abs(screen.Opacity() - .5F) < .01F && screen.Shown(),
              "Half of the fade is over 0.15 seconds into it.");
        std::vector<DrawPacket> fill;
        screen.Node("Editor.Saved").GetComponent<SpriteVisualComponent>()->AppendDrawPackets(fill);
        Check(std::abs(fill.at(0).color.alpha - fixture.theme.Editor().savedBand.alpha * .5F) < .01F,
              "The band fades with its texts.");
        screen.PressSave();
        Check(screen.Opacity() == 1.0F, "A save while the band fades shows it whole again.");
        screen.Pass(1.5);
        screen.PressSave();
        screen.Pass(1.5);
        Check(screen.Opacity() == 1.0F, "A save while the band shows starts its two seconds over.");
        screen.Pass(.75);
        Check(screen.Shown() && screen.Opacity() < 1.0F, "The band fades after the last save's two seconds.");
        screen.Pass(.1);
        Check(!screen.Shown(), "The band is gone after the fade.");
        // Another change of the status line is not a save.
        screen.State().SetStatus(EditorMessage::Literal("Probe"));
        screen.Frame();
        Check(!screen.Shown() && screen.Text("Editor.Status") == L"Probe",
              "An error goes to the status line without a band.");
        screen.PressSave();
        Check(screen.Shown() && screen.Text("Editor.Status").empty(), "A save takes the last error away.");
    }

    // A save that fails shows its alert and no band; the next one that succeeds shows it.
    void TestFailure(const Fixture &fixture)
    {
        const NewDifficultyFolder folder(L"band-failure");
        const auto owner = fixture.Open(folder);
        SavedScreen &screen = *owner;
        screen.Edit();
        // A recovery file left by an earlier save stops this one.
        auto left = screen.Path();
        left += L".editor.bak";
        std::ofstream(left, std::ios::binary) << "left over";
        screen.PressSave();
        Check(!screen.Shown() && screen.State().Document().Dirty(),
              "A failed save shows no band and keeps the change.");
        Check(screen.Node("Alert.Overlay").IsVisible(), "A failed save shows its alert.");
        std::filesystem::remove(left);
        screen.Frame(); // An alert takes keys from the frame after it opened.
        screen.Key(VK_ESCAPE);
        Check(!screen.Node("Alert.Overlay").IsVisible() && !screen.Shown(), "Closing the alert shows no band.");
        screen.PressSave();
        Check(screen.Shown() && !screen.State().Document().Dirty(), "The save after it succeeds and shows the band.");
    }

    // What lies under the band takes its presses, and editing and playback go on.
    void TestPassesInput(const Fixture &fixture)
    {
        const NewDifficultyFolder folder(L"band-input");
        const auto owner = fixture.Open(folder);
        SavedScreen &screen = *owner;
        // Metadata: a field under the band takes the keyboard.
        const Rect band = [&screen]
        {
            screen.PressSave();
            return screen.Node("Editor.Saved").BoundsInCanvas();
        }();
        const Visual2DNode *under = nullptr;
        for (const auto &child : screen.Node("Editor.Metadata").Children())
        {
            const Rect bounds = child->BoundsInCanvas();
            const Point middle{bounds.x + bounds.width * .5F, bounds.y + bounds.height * .5F};
            if (child->Name() == "Field.Box" && band.Contains(middle))
                under = child.get();
        }
        if (under == nullptr)
            throw std::runtime_error("The fixture has a field under the band.");
        screen.Press(*under);
        Check(screen.Shown() && under->Children().back()->GetComponent<TextFieldComponent>()->HasKeyboardFocus(),
              "A press on the band reaches the field under it.");
        screen.Key(VK_ESCAPE);
        // Compose: the ruler reaches under it and takes a press, and the time still moves.
        screen.State().SelectTab(EditorTab::Compose);
        screen.State().ShowView(ComposeView::Realtime);
        screen.PressSave();
        const Rect ruler = editor_layout::RealtimePlaces(1280, DefaultEditorSplitHeight).ruler;
        // Below the divider's press area, which reaches SplitHit into the ruler.
        const float pressY = ruler.y + editor_layout::SplitHit + 2;
        Check(pressY > 312 && pressY < 408, "The ruler's top lies under the band.");
        const double before = screen.State().TimeMilliseconds();
        screen.PressAt(static_cast<int>(ruler.x + ruler.width * .5F), static_cast<int>(pressY));
        Check(screen.Shown() && screen.State().TimeMilliseconds() > before, "A press on the band reaches the ruler.");
        Check(!screen.State().Seek(250) && screen.State().TimeMilliseconds() == 250, "The time moves under the band.");
        screen.Edit();
        screen.Frame();
        Check(screen.Shown() && screen.State().Document().Dirty(), "An edit under the band is an edit.");
    }

    // The band goes on over a change of the tab, is cut to the frame, and leaving while it shows is clean.
    void TestAcrossScreens(const Fixture &fixture)
    {
        const NewDifficultyFolder folder(L"band-screens");
        auto owner = fixture.Open(folder);
        SavedScreen &screen = *owner;
        screen.PressSave();
        screen.Pass(2.15);
        const float fading = screen.Opacity();
        screen.State().SelectTab(EditorTab::Audio);
        screen.Frame();
        Check(screen.Shown() && screen.Opacity() == fading, "A tab change leaves the fade as it was.");
        screen.State().SelectTab(EditorTab::Compose);
        screen.Pass(.2);
        Check(!screen.Shown(), "The fade ends on the new tab.");
        // The band spans the frame and stands in its middle.
        const Rect band = screen.Node("Editor.Saved").BoundsInCanvas();
        Check(band.width == 1280 && band.height == 96 && band.y == -48, "The band crosses the middle of the frame.");
        screen.PressSave();
        screen.Key(VK_ESCAPE);
        Check(screen.Left(), "Escape leaves while the band shows.");
        owner.reset(); // The borrow checks end the test when the shell kept the band.
    }

    // A name longer than the band is cut, and whole again in a wider frame.
    void TestLongName(const UiTheme &theme)
    {
        Visual2DCanvas canvas{{1280, 720}};
        auto &frame = canvas.CreateNode(Anchor::Center, "Frame");
        auto &band = EditorSavedBand::Create(frame, theme);
        band.Resize(1280);
        const std::wstring name = std::wstring(120, L'a') + L".ymp";
        band.Show(L"Saved", name);
        const auto shown = [&frame]
        {
            return std::wstring(FindNamedNode(frame, "Editor.Saved.File")->GetComponent<TextVisualComponent>()->Text());
        };
        Check(shown().size() == name.size() || shown().ends_with(L"…"),
              "A name that does not fit ends in an ellipsis.");
        band.Resize(640);
        Check(shown().size() < name.size() && shown().ends_with(L"…"), "A narrow frame cuts the name.");
        band.Resize(2560);
        Check(shown() == name, "A wide frame shows the whole name again.");
    }

    // A thousand saves with the band showing: the screen makes no node and no image more, and each takes the same time.
    void TestManySaves(const Fixture &fixture)
    {
        const NewDifficultyFolder folder(L"band-many");
        const auto owner = fixture.Open(folder);
        SavedScreen &screen = *owner;
        screen.PressSave();
        const std::size_t nodes = screen.NodeCount(), leases = screen.Leases();
        const auto run = [&screen](const int saves)
        {
            const auto began = std::chrono::steady_clock::now();
            for (int save = 0; save < saves; ++save)
            {
                screen.PressSave();
                screen.Pass(save % 3 == 0 ? 2.1 : .01);
            }
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count() / saves;
        };
        const double first = run(500), second = run(500);
        Check(screen.State().Saves() == 1002, "Every save is counted once.");
        Check(screen.Shown() && screen.NodeCount() == nodes && screen.Leases() == leases,
              "A thousand saves leave the nodes and images as they were.");
        std::cout << "Editor saved band stress: " << first << " ms a save, then " << second << " ms." << std::endl;
    }
} // namespace

void TestEditorSavedBand(const EngineServices &services, TextCatalog &texts)
{
    const BuiltInAssets assets = InstallTestAssets();
    SkinSetSelection skin{assets};
    const UiFonts fonts{assets};
    const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
    const Fixture fixture{services, texts, skin, *theme};
    TestTime(fixture);
    TestFailure(fixture);
    TestPassesInput(fixture);
    TestAcrossScreens(fixture);
    TestLongName(*theme);
    TestManySaves(fixture);
    std::cout << "Editor saved band: time, failure, input under it, tabs, leaving, long name and many saves passed."
              << std::endl;
}
