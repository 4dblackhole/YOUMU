#include "EditorListTests.h"
#include "Editing/ChartEditor.h"
#include "EditorScene/Submodules/Modes/EditorModeFactory.h"
#include "EditorTestScreen.h"
#include "Parsing/ChartParser.h"
#include "TestAssets.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <Windows.h>
#include "../ChartFixtures.h"

using namespace PhantomCore;

namespace
{
    void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    using Makers = std::vector<PatternMaker>;
    // The window's columns.
    constexpr std::size_t Name = 0, Romanized = 1;

    [[nodiscard]] PatternDocument PatternOf(Makers makers)
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.name = "Easy";
        pattern.baseBpm = 120;
        pattern.makers = std::move(makers);
        return pattern;
    }

    // The editor's screen with its list window.
    class Screen final : public EditorTestScreen
    {
      public:
        Screen(const EngineServices &services, TextCatalog &texts, std::unique_ptr<EditorWorkspace> state,
               const SkinSetSelection &skin, const UiTheme &theme)
            : EditorTestScreen(services, texts, std::move(state), skin, theme), texts_(texts)
        {
        }

        // Chart by's Edit list: the Pattern column's, right of the Song column's Title and Artist lists.
        void PressEditList()
        {
            const auto buttons = Buttons(texts_.Get("Editor.editList"));
            Check(!buttons.empty(), "The Metadata tab has an Edit list button.");
            const auto left = [](const Visual2DNode *node) { return node->BoundsInCanvas().x; };
            Press(*std::ranges::max(buttons, {}, left));
            Check(IsOpen(), "Edit list opens the window.");
        }
        [[nodiscard]] bool IsOpen() const { return Node("Editor.List.Overlay").IsVisible(); }
        // The rows from the top: the scroll content keeps them in the order they were made, so they go by their place.
        [[nodiscard]] std::vector<Visual2DNode *> Rows() const
        {
            std::vector<Visual2DNode *> rows;
            for (std::vector<const Visual2DNode *> stack{&Node("Editor.List.View")}; !stack.empty();)
            {
                const Visual2DNode *node = stack.back();
                stack.pop_back();
                for (const auto &child : node->Children())
                {
                    stack.push_back(child.get());
                    if (child->Name() == "Editor.List.Row")
                        rows.push_back(child.get());
                }
            }
            std::ranges::sort(rows, [](const auto *a, const auto *b) { return a->Bounds().y > b->Bounds().y; });
            return rows;
        }
        // Parts of a row: "Star", "Remove".
        [[nodiscard]] Visual2DNode &Part(const std::size_t row, const std::string_view name) const
        {
            for (const auto &child : Rows().at(row)->Children())
                if (child->Name() == name)
                    return *child;
            throw std::runtime_error("A row has its part.");
        }
        [[nodiscard]] Visual2DNode &FieldBox(const std::size_t row, const std::size_t column) const
        {
            std::size_t seen = 0;
            for (const auto &child : Rows().at(row)->Children())
                if (child->Name() == "Field" && seen++ == column)
                    return *child;
            throw std::runtime_error("A row has its field.");
        }
        [[nodiscard]] TextFieldComponent &Field(const std::size_t row, const std::size_t column) const
        {
            return ui_modal::FieldInput(FieldBox(row, column));
        }
        void Type(const std::size_t row, const std::size_t column, const std::wstring &text) const
        {
            Field(row, column).SetText(text);
        }

      private:
        TextCatalog &texts_;
    };

    // What every case below starts from.
    struct Fixture
    {
        const EngineServices &services;
        TextCatalog &texts;
        const SkinSetSelection &skin;
        const UiTheme &theme;

        [[nodiscard]] std::unique_ptr<Screen> Open(PatternDocument pattern) const
        {
            auto state = std::make_unique<EditorWorkspace>(skin, CreateEditorMode("Taiko"),
                                                           MakeEditorPtr(std::move(pattern)));
            state->Initialize();
            return std::make_unique<Screen>(services, texts, std::move(state), skin, theme);
        }
    };

    // A chart without makers: one empty row. ✕ removes an empty row Add made (with or without typing elsewhere), and
    // only empties the last one. Apply drops the rows without a name.
    void TestEmptyRows(const Fixture &fixture)
    {
        const auto owner = fixture.Open(PatternOf({}));
        Screen &screen = *owner;
        const auto revision = screen.State().Document().Revision();
        screen.PressEditList();
        Check(screen.Rows().size() == 1 && screen.Field(0, Name).Text().empty(), "No makers show one empty row.");
        screen.Press(screen.Node("Editor.List.Add"));
        Check(screen.Rows().size() == 2 && screen.Field(1, Name).HasKeyboardFocus(), "Add puts the keyboard in the new row's name.");
        screen.Press(screen.Part(1, "Remove"));
        Check(screen.Rows().size() == 1, "✕ removes the empty row Add made.");
        screen.Press(screen.Part(0, "Remove"));
        Check(screen.Rows().size() == 1, "The last row stays.");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(!screen.IsOpen() && screen.State().Document().Revision() == revision, "Empty rows change nothing.");

        screen.PressEditList();
        screen.Type(0, Name, L" Alice ");
        for (int added = 0; added < 3; ++added)
            screen.Press(screen.Node("Editor.List.Add"));
        screen.Type(1, Name, L"   ");
        screen.Type(3, Name, L"Bob");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{{"Alice", ""}, {"Bob", ""}}, "Rows without a name are no makers.");
        screen.PressEditList();
        Check(screen.Rows().size() == 2, "The window opens with the document's makers.");
        screen.Press(screen.Part(1, "Remove"));
        screen.Press(screen.Part(0, "Remove"));
        Check(screen.Rows().size() == 1 && screen.Field(0, Name).Text().empty(), "✕ on the only row empties it.");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers.empty(), "No maker is left.");
        screen.State().Undo();
        Check(screen.Pattern().makers == Makers{{"Alice", ""}, {"Bob", ""}}, "One Undo brings every maker back.");
    }

    // The star moves its row, with both names, to the first place.
    void TestRepresentative(const Fixture &fixture)
    {
        const Makers before{{"콘파쿠", "Konpaku"}, {"요우무", "Youmu"}, {"유유코", ""}};
        const auto owner = fixture.Open(PatternOf(before));
        Screen &screen = *owner;
        screen.PressEditList();
        Check(screen.Rows().size() == 3 && screen.Field(0, Name).Text() == L"콘파쿠" &&
                  screen.Field(1, Romanized).Text() == L"Youmu",
              "Every row shows its maker's name and romanized name.");
        Check(screen.FieldBox(0, Name).BoundsInCanvas().x < screen.FieldBox(0, Romanized).BoundsInCanvas().x,
              "The name stands before its romanized name.");
        screen.Press(screen.Part(2, "Star"));
        Check(screen.Field(0, Name).Text() == L"유유코" && screen.Field(1, Name).Text() == L"콘파쿠" &&
                  screen.Field(2, Name).Text() == L"요우무",
              "The starred row goes first and the others keep their order.");
        Check(screen.Field(0, Romanized).Text().empty() && screen.Field(1, Romanized).Text() == L"Konpaku" &&
                  screen.Field(2, Romanized).Text() == L"Youmu",
              "A romanized name goes with its maker.");
        screen.Press(screen.Part(0, "Star"));
        Check(screen.Field(0, Name).Text() == L"유유코", "The first row's star changes nothing.");
        screen.Type(0, Romanized, L" Yuyuko ");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{{"유유코", "Yuyuko"}, {"콘파쿠", "Konpaku"}, {"요우무", "Youmu"}},
              "Apply writes the order and every romanized name.");
        screen.State().Undo();
        Check(screen.Pattern().makers == before, "One Undo brings the makers back.");
        // There and back is no edit.
        const auto revision = screen.State().Document().Revision();
        screen.PressEditList();
        screen.Press(screen.Part(1, "Star"));
        screen.Press(screen.Part(1, "Star"));
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.State().Document().Revision() == revision, "A first maker moved away and back is as it was.");
    }

    // A romanized name stays with its maker when the name is corrected and goes when the maker does.
    void TestRomanizedName(const Fixture &fixture)
    {
        const Makers before{{"콘파쿠", "Konpaku"}, {"요우무", "Youmu"}};
        const auto owner = fixture.Open(PatternOf(before));
        Screen &screen = *owner;
        screen.PressEditList();
        screen.Type(0, Name, L"콘파쿠 요우키");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{{"콘파쿠 요우키", "Konpaku"}, {"요우무", "Youmu"}},
              "A corrected name keeps its romanized name.");
        screen.State().Undo();
        screen.PressEditList();
        screen.Press(screen.Part(0, "Remove"));
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{{"요우무", "Youmu"}}, "A removed maker takes the romanized name along.");
        screen.State().Undo();
        screen.PressEditList();
        screen.Type(0, Name, L"");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{{"요우무", "Youmu"}}, "A row without a name is no maker.");
        screen.State().Undo();
        screen.PressEditList();
        screen.Press(screen.Part(1, "Star"));
        screen.Type(0, Romanized, L"Other");
        screen.Press(screen.Node("Editor.List.Cancel"));
        Check(screen.Pattern().makers == before, "Cancel keeps the makers.");
    }

    // Cancel, the close button and Escape (in a field too) drop the edit; Enter ends the typing first and then applies.
    void TestClosing(const Fixture &fixture)
    {
        const auto owner = fixture.Open(PatternOf({{"Alice", "Alice R"}}));
        Screen &screen = *owner;
        const auto revision = screen.State().Document().Revision();
        const auto edit = [&screen] {
            screen.PressEditList();
            Check(screen.Field(0, Name).Text() == L"Alice", "The window opens with the document's rows, not the dropped ones.");
            screen.Type(0, Name, L"Changed");
        };
        const auto dropped = [&](const std::string &how) {
            Check(!screen.IsOpen() && screen.State().Document().Revision() == revision, how + " drops the edit.");
            Check(!screen.Left(), how + " stays in the editor.");
        };
        edit();
        screen.Press(screen.Node("Editor.List.Cancel"));
        dropped("Cancel");
        edit();
        screen.Press(screen.Node("Editor.List.Close"));
        dropped("The close button");
        edit();
        screen.Key(VK_ESCAPE);
        dropped("Escape");
        edit();
        screen.Press(screen.FieldBox(0, Name));
        Check(screen.Field(0, Name).HasKeyboardFocus(), "A press puts the keyboard in the field.");
        screen.Key(VK_ESCAPE);
        dropped("Escape in a field");
        // Applying the rows as they are records nothing; a chart with only a romanized line keeps it.
        screen.PressEditList();
        screen.Press(screen.Node("Editor.List.Apply"));
        dropped("Apply without a change");
        edit();
        screen.Press(screen.FieldBox(0, Name));
        screen.Key(VK_RETURN);
        Check(screen.IsOpen() && !screen.Field(0, Name).HasKeyboardFocus(), "Enter ends the typing.");
        screen.Key(VK_RETURN);
        Check(!screen.IsOpen() && screen.Pattern().makers == Makers{{"Changed", "Alice R"}}, "Enter again applies.");
        const auto alone = fixture.Open(PatternOf({{"", "Only romanized"}}));
        const auto before = alone->State().Document().Revision();
        alone->PressEditList();
        Check(alone->Field(0, Romanized).Text() == L"Only romanized", "The romanized line shows without a maker.");
        alone->Press(alone->Node("Editor.List.Apply"));
        Check(alone->State().Document().Revision() == before, "A romanized name without its maker stays as it is.");
    }

    // The editor below takes no key, wheel or press; a list a mode refuses stays open with the reason.
    void TestModal(const Fixture &fixture)
    {
        const auto owner = fixture.Open(PatternOf({{"Alice", ""}}));
        Screen &screen = *owner;
        Check(!screen.State().AddNote({1, {}}, 1) && !screen.State().Seek(1000), "The fixture has a note and a time.");
        screen.Frame();
        const auto revision = screen.State().Document().Revision();
        const double time = screen.State().TimeMilliseconds();
        screen.PressEditList();
        for (const std::uint16_t key : {VK_SPACE, VK_DELETE, VK_LEFT, VK_RIGHT})
            screen.Key(key);
        screen.Key('X');
        screen.Wheel(screen.Node("Editor.Footer"), -1);
        Check(screen.State().TimeMilliseconds() == time && !screen.State().Playing(), "Keys and the wheel leave the time alone.");
        Check(screen.State().Document().Revision() == revision && screen.State().Tab() == EditorTab::Metadata,
              "The editor below takes no press or key.");
        screen.Press(screen.Button(fixture.texts.Get("Editor.back")));
        Check(screen.IsOpen() && !screen.Left(), "Back is under the window.");
        screen.Key(VK_ESCAPE);

        int asked = 0;
        screen.State().EditList({{L"Files", {L"File"}, {{L"a.wav"}, {L"b.wav"}}, false},
                                 [&asked](const std::vector<EditableListRow> &rows) -> std::optional<EditorMessage>
                                 {
                                     Check(rows.size() == 2 && rows[1] == EditableListRow{L"c.wav"}, "The edited rows are handed on.");
                                     return ++asked == 1 ? std::optional{EditorMessage::Literal("No such file.")}
                                                         : std::nullopt;
                                 }});
        screen.Frame();
        Check(screen.IsOpen() && screen.Rows().size() == 2, "A list of another shape opens in the same window.");
        Check(std::ranges::none_of(screen.Rows().front()->Children(), [](const auto &child) { return child->Name() == "Star"; }),
              "A list without stars has none.");
        screen.Type(1, 0, L"c.wav");
        screen.Press(screen.Node("Editor.List.Apply"));
        const auto &status = screen.Node("Editor.List.StatusText");
        Check(screen.IsOpen() && status.GetComponent<TextVisualComponent>()->Text() == L"No such file.",
              "A refused list stays open with the reason.");
        Check(screen.Field(1, 0).Text() == L"c.wav", "A refusal keeps what was typed.");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(!screen.IsOpen() && asked == 2, "The list closes once it is taken.");
        screen.PressEditList();
        Check(!screen.Node("Editor.List.Status").IsVisible(), "The next list starts without the old reason.");
    }

    // A name longer than a field holds is kept whole unless it was edited.
    void TestLongText(const Fixture &fixture)
    {
        const std::string longName(1500, 'a');
        const auto owner = fixture.Open(PatternOf({{longName, longName}, {"Bob", ""}}));
        Screen &screen = *owner;
        screen.PressEditList();
        Check(screen.Field(0, Name).Text().size() < longName.size(), "The field shows the name cut.");
        screen.Press(screen.Part(1, "Star"));
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{{"Bob", ""}, {longName, longName}}, "A name that was not edited is not cut.");
    }

    // New difficulty: the makers edited in the window are in the file Create writes, and read back.
    void TestSaved(const Fixture &fixture)
    {
        const NewDifficultyFolder song(L"maker-list");
        auto state = song.Open(fixture.skin, "Saved");
        const auto owner = std::make_unique<Screen>(fixture.services, fixture.texts, std::move(state), fixture.skin, fixture.theme);
        Screen &screen = *owner;
        screen.PressEditList();
        screen.Type(0, Name, L"콘파쿠");
        screen.Type(0, Romanized, L"Konpaku");
        screen.Press(screen.Node("Editor.List.Add"));
        screen.Type(1, Name, L"Guest");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(!screen.State().Save(), "Create writes the new difficulty.");
        const auto path = screen.State().Document().SourcePath();
        Check(path.parent_path().filename() == L"콘파쿠 - Saved", "The chart folder takes the first maker.");
        const auto saved = [&path] { return ChartParser{}.ParsePatternFile(path); };
        Check(saved().Succeeded() && saved().document.makers == Makers{{"콘파쿠", "Konpaku"}, {"Guest", ""}},
              "The file has every maker with the romanized name.");

        // Another first maker, saved over the file and read back; Undo after the save has the old order.
        screen.PressEditList();
        screen.Press(screen.Part(1, "Star"));
        screen.Type(0, Romanized, L"Guest R");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(!screen.State().Save() && saved().document.makers == Makers{{"Guest", "Guest R"}, {"콘파쿠", "Konpaku"}},
              "The changed makers are saved, each with the romanized name.");
        screen.State().Undo();
        Check(screen.Pattern().makers == Makers{{"콘파쿠", "Konpaku"}, {"Guest", ""}}, "Undo after a save brings the old makers back.");
    }

    // Many rows: the rows outside the view are hidden, Add and the wheel reach the end, and the time per row does not
    // grow with the list. Opening and closing over and over leaves no node or image behind.
    void TestManyRows(const Fixture &fixture)
    {
        for (const std::size_t count : {50, 100, 200, 400})
        {
            Makers makers;
            for (std::size_t index = 0; index < count; ++index)
                makers.push_back({"Maker " + std::to_string(index), "R" + std::to_string(index)});
            const auto owner = fixture.Open(PatternOf(makers));
            Screen &screen = *owner;
            const auto began = std::chrono::steady_clock::now();
            const auto since = [](const auto start) {
                return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            };
            screen.PressEditList();
            const double opened = since(began);
            const auto shown = [&screen] {
                return std::ranges::count_if(screen.Rows(), [](const auto *row) { return row->IsVisible(); });
            };
            // A button gets its icon's node in its own Update.
            const auto painted = [&screen] {
                return std::ranges::all_of(screen.Rows(), [](const auto *row) {
                    const auto star = std::ranges::find_if(row->Children(), [](const auto &child) { return child->Name() == "Star"; });
                    return !row->IsVisible() || !(*star)->Children().empty();
                });
            };
            Check(screen.Rows().size() == count && shown() == 6, "Six of the rows show.");
            Check(painted(), "The rows are painted in the frame they first show in.");
            screen.Wheel(screen.Node("Editor.List.View"), -1);
            Check(!screen.Rows().front()->IsVisible() && shown() == 6, "The wheel scrolls the rows.");
            Check(painted(), "A row scrolled into the view is painted at once.");
            screen.Press(screen.Node("Editor.List.Add"));
            Check(screen.Rows().back()->IsVisible() && screen.Field(count, Name).HasKeyboardFocus(), "Add scrolls to the new row.");
            const auto edits = std::chrono::steady_clock::now();
            for (int round = 0; round < 10; ++round)
            {
                screen.Press(screen.Part(count, "Remove"));
                screen.Press(screen.Node("Editor.List.Add"));
            }
            const double edited = since(edits) / 10;
            screen.Type(count, Name, L"Last");
            screen.Press(screen.Node("Editor.List.Apply"));
            makers.push_back({"Last", ""});
            Check(screen.Pattern().makers == makers, "Every row is written.");
            std::cout << "Editor list: " << count << " rows opened in " << opened << " ms, removed and added in " << edited
                      << " ms." << std::endl;
        }
        const auto owner = fixture.Open(PatternOf({{"Alice", "A"}, {"Bob", ""}}));
        Screen &screen = *owner;
        screen.PressEditList();
        screen.Key(VK_ESCAPE);
        const std::size_t nodes = screen.NodeCount(), leases = screen.Leases();
        for (int round = 0; round < 100; ++round)
        {
            screen.PressEditList();
            screen.Press(screen.Node("Editor.List.Add"));
            screen.Press(screen.Part(1, "Star"));
            if (round % 2 == 0)
                screen.Key(VK_ESCAPE);
            screen.Press(screen.Node(round % 2 == 0 ? "Editor.Metadata" : "Editor.List.Apply"));
        }
        screen.PressEditList();
        screen.Key(VK_ESCAPE);
        Check(screen.NodeCount() == nodes && screen.Leases() == leases, "A hundred openings leave no node or image behind.");
    }
} // namespace

void TestEditorList(const EngineServices &services, TextCatalog &texts)
{
    const BuiltInAssets assets = InstallTestAssets();
    SkinSetSelection skin{assets};
    const UiFonts fonts{assets};
    const auto theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
    const Fixture fixture{services, texts, skin, *theme};
    TestEmptyRows(fixture);
    TestRepresentative(fixture);
    TestRomanizedName(fixture);
    TestClosing(fixture);
    TestModal(fixture);
    TestLongText(fixture);
    TestSaved(fixture);
    TestManyRows(fixture);
    std::cout << "Editor list window: rows, star, Apply, Cancel, modal, long names, saved file and many rows passed." << std::endl;
}
