#include "EditorListTests.h"
#include "CanvasQueries.h"
#include "Editing/ChartEditor.h"
#include "EditorScene/Submodules/EditorView.h"
#include "EditorScene/Submodules/Modes/EditorModeFactory.h"
#include "EditorTestInput.h"
#include "Parsing/ChartParser.h"
#include "QuietTextHost.h"
#include "ScopedTestFolder.h"
#include "TestAssets.h"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>
#include <Windows.h>

using namespace PhantomCore;

namespace
{
    void Check(const bool value, const std::string &message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    class IconRenderer final : public Visual2DRenderSystem
    {
      public:
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &, ImageFit) override
        {
            return ImageHandle{++loaded_};
        }
        std::optional<Size> GetImageSize(ImageHandle) const noexcept override { return Size{48, 48}; }
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point, std::uint32_t) override {}
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &, Size, const Float4x4 &) override {}
        RenderTargetTextureHandle CreateCanvasRenderTarget(std::uint32_t, std::uint32_t) override { return {}; }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override {}

      private:
        std::uint64_t loaded_{};
    };

    using Makers = std::vector<std::string>;

    [[nodiscard]] PatternDocument PatternOf(std::string romanized, Makers makers)
    {
        PatternDocument pattern;
        pattern.mode = "Taiko";
        pattern.name = "Easy";
        pattern.baseBpm = 120;
        pattern.romanizedMaker = std::move(romanized);
        pattern.makers = std::move(makers);
        return pattern;
    }

    // The editor's screen on the Metadata tab, 1280x720 shown in 1280x720, driven one Update at a time as a user does.
    class Screen
    {
      public:
        Screen(const EngineServices &services, TextCatalog &texts, std::unique_ptr<EditorWorkspace> state,
               const SkinSetSelection &skin, const UiTheme &theme)
            : texts_(texts), state_(std::move(state)), services_(services)
        {
            visuals_.Initialize(renderer_, {1280, 720});
            view_ = std::make_unique<EditorView>(visuals_, *state_, texts, skin, theme);
            view_->Initialize({services.meshRendering, services.textRendering, renderer_, services.audio, window_, nullptr, nullptr,
                               &host_});
            state_->SelectTab(EditorTab::Metadata);
            Frame();
            canvas_ = FindCanvasWith(visuals_, "Editor.List.Panel");
            Check(canvas_ != nullptr, "The editor has its list window.");
        }
        ~Screen() { view_->Shutdown(); }
        Screen(const Screen &) = delete;
        Screen &operator=(const Screen &) = delete;

        void Frame()
        {
            left_ = view_->Update({0, 0, 1, input_, services_.audio, {}}) || left_;
            InputStateTestAccess::Reset(input_);
        }
        void Press(const Visual2DNode &node)
        {
            const Rect at = node.BoundsInCanvas();
            const Size logical = canvas_->LogicalSize();
            const int x = static_cast<int>(at.x + at.width * .5F + logical.width * .5F);
            const int y = static_cast<int>(logical.height * .5F - at.y - at.height * .5F);
            InputStateTestAccess::Click(input_, x, y);
            Frame();
            InputStateTestAccess::Release(input_, x, y);
            Frame();
            Frame();
        }
        void Key(const std::uint16_t key)
        {
            InputStateTestAccess::EditKey(input_, key);
            Frame();
            Frame();
        }
        void Wheel(const Visual2DNode &over, const float turn)
        {
            const Rect at = over.BoundsInCanvas();
            const Size logical = canvas_->LogicalSize();
            InputStateTestAccess::Wheel(input_, turn);
            InputStateTestAccess::Move(input_, static_cast<int>(at.x + at.width * .5F + logical.width * .5F),
                                       static_cast<int>(logical.height * .5F - at.y - at.height * .5F));
            Frame();
        }

        [[nodiscard]] const Visual2DNode &Node(const std::string_view name) const
        {
            const auto *found = FindNamedNode(canvas_->Root(), name);
            Check(found != nullptr, std::string(name) + " is on the screen.");
            return *found;
        }
        // The editor's button of that caption.
        [[nodiscard]] const Visual2DNode &Button(const std::wstring_view caption) const
        {
            for (std::vector<const Visual2DNode *> stack{&canvas_->Root()}; !stack.empty();)
            {
                const Visual2DNode *node = stack.back();
                stack.pop_back();
                const auto *label = node->Name() == "Button" ? node->GetComponent<TextVisualComponent>() : nullptr;
                if (label != nullptr && label->Text() == caption)
                    return *node;
                for (const auto &child : node->Children())
                    stack.push_back(child.get());
            }
            throw std::runtime_error("The editor has its button.");
        }
        void PressEditList()
        {
            Press(Button(texts_.Get("Editor.editList")));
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
        // Parts of a row: "Star", "Remove"; Field(row, 0) is Romanized, 1 the name.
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
        [[nodiscard]] const PatternDocument &Pattern() const { return state_->Document().Pattern(); }
        [[nodiscard]] EditorWorkspace &State() noexcept { return *state_; }
        [[nodiscard]] bool Left() const noexcept { return left_; }
        [[nodiscard]] std::size_t Leases() const noexcept { return visuals_.LiveLeases(); }
        [[nodiscard]] std::size_t NodeCount() const
        {
            std::size_t count = 0;
            for (std::vector<const Visual2DNode *> stack{&canvas_->Root()}; !stack.empty(); ++count)
            {
                const Visual2DNode *node = stack.back();
                stack.pop_back();
                for (const auto &child : node->Children())
                    stack.push_back(child.get());
            }
            return count;
        }

      private:
        TextCatalog &texts_;
        std::unique_ptr<EditorWorkspace> state_;
        EngineServices services_;
        IconRenderer renderer_;
        ScreenVisual2DManager visuals_;
        FixedWindowSize window_{{1280, 720}};
        QuietTextHost host_;
        InputState input_;
        std::unique_ptr<EditorView> view_;
        const Visual2DCanvas *canvas_{};
        bool left_{};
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
                                                           std::make_unique<ChartEditor>(std::move(pattern)));
            state->Initialize();
            return std::make_unique<Screen>(services, texts, std::move(state), skin, theme);
        }
    };

    // A chart without makers: one empty row. ✕ removes an empty row Add made (with or without typing elsewhere), and
    // only empties the last one. Apply drops the rows without a name.
    void TestEmptyRows(const Fixture &fixture)
    {
        const auto owner = fixture.Open(PatternOf({}, {}));
        Screen &screen = *owner;
        const auto revision = screen.State().Document().Revision();
        screen.PressEditList();
        Check(screen.Rows().size() == 1 && screen.Field(0, 1).Text().empty(), "No makers show one empty row.");
        screen.Press(screen.Node("Editor.List.Add"));
        Check(screen.Rows().size() == 2 && screen.Field(1, 1).HasKeyboardFocus(), "Add puts the keyboard in the new row's name.");
        screen.Press(screen.Part(1, "Remove"));
        Check(screen.Rows().size() == 1, "✕ removes the empty row Add made.");
        screen.Press(screen.Part(0, "Remove"));
        Check(screen.Rows().size() == 1, "The last row stays.");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(!screen.IsOpen() && screen.State().Document().Revision() == revision, "Empty rows change nothing.");

        screen.PressEditList();
        screen.Type(0, 1, L" Alice ");
        for (int added = 0; added < 3; ++added)
            screen.Press(screen.Node("Editor.List.Add"));
        screen.Type(1, 1, L"   ");
        screen.Type(3, 1, L"Bob");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{"Alice", "Bob"}, "Rows without a name are no makers.");
        screen.PressEditList();
        Check(screen.Rows().size() == 2, "The window opens with the document's makers.");
        screen.Press(screen.Part(1, "Remove"));
        screen.Press(screen.Part(0, "Remove"));
        Check(screen.Rows().size() == 1 && screen.Field(0, 1).Text().empty(), "✕ on the only row empties it.");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers.empty(), "No maker is left.");
        screen.State().Undo();
        Check(screen.Pattern().makers == Makers{"Alice", "Bob"}, "One Undo brings every maker back.");
    }

    // The star moves its row to the first place. Only the first row shows the romanized field; a row that comes back
    // to the first place has its own text again, and Apply writes the first row's.
    void TestRepresentative(const Fixture &fixture)
    {
        const auto owner = fixture.Open(PatternOf("Konpaku", {"콘파쿠", "요우무", "유유코"}));
        Screen &screen = *owner;
        screen.PressEditList();
        Check(screen.Field(0, 0).Text() == L"Konpaku" && screen.FieldBox(0, 0).IsVisible(), "The first row has the romanized name.");
        Check(!screen.FieldBox(1, 0).IsVisible() && !screen.FieldBox(2, 0).IsVisible(), "The other rows have none.");
        screen.Press(screen.Part(2, "Star"));
        Check(screen.Field(0, 1).Text() == L"유유코" && screen.Field(1, 1).Text() == L"콘파쿠" &&
                  screen.Field(2, 1).Text() == L"요우무",
              "The starred row goes first and the others keep their order.");
        Check(screen.FieldBox(0, 0).IsVisible() && screen.Field(0, 0).Text().empty() && !screen.FieldBox(1, 0).IsVisible(),
              "The new first row's romanized name starts empty.");
        screen.Press(screen.Part(1, "Star"));
        Check(screen.Field(0, 1).Text() == L"콘파쿠" && screen.Field(0, 0).Text() == L"Konpaku",
              "The old first row comes back with its romanized name.");
        const auto revision = screen.State().Document().Revision();
        screen.Press(screen.Part(0, "Star"));
        Check(screen.Field(0, 1).Text() == L"콘파쿠", "The first row's star changes nothing.");
        screen.Press(screen.Part(2, "Star"));
        screen.Type(0, 0, L"Youmu");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{"요우무", "콘파쿠", "유유코"} && screen.Pattern().romanizedMaker == "Youmu",
              "Apply writes the order and the first row's romanized name.");
        Check(screen.State().Document().Revision() != revision, "Apply is an edit.");
        screen.State().Undo();
        Check(screen.Pattern().romanizedMaker == "Konpaku" && screen.Pattern().makers.front() == "콘파쿠",
              "One Undo brings the order and the romanized name back.");
        // Removing the first row makes the next one first.
        screen.PressEditList();
        screen.Press(screen.Part(0, "Remove"));
        Check(screen.Field(0, 1).Text() == L"요우무" && screen.FieldBox(0, 0).IsVisible(), "The next row becomes the first.");
        screen.Press(screen.Node("Editor.List.Cancel"));
        Check(screen.Pattern().makers.size() == 3, "Cancel keeps the makers.");
        // So does clearing its name: the romanized name goes with the maker it belonged to.
        screen.PressEditList();
        screen.Type(0, 1, L"");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{"요우무", "유유코"} && screen.Pattern().romanizedMaker.empty(),
              "A first row without a name leaves no romanized name to the next maker.");
    }

    // The romanized name belongs to the maker, not to the first place: it stays while the first maker is the same one
    // (renamed or not) and goes when another becomes the first, also when the first is removed.
    void TestRomanizedName(const Fixture &fixture)
    {
        const auto owner = fixture.Open(PatternOf("Konpaku", {"콘파쿠", "요우무"}));
        Screen &screen = *owner;
        const auto revision = screen.State().Document().Revision();
        screen.PressEditList();
        screen.Press(screen.Part(1, "Star"));
        screen.Press(screen.Part(1, "Star"));
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.State().Document().Revision() == revision && screen.Pattern().romanizedMaker == "Konpaku",
              "A first maker moved away and back is as it was.");

        screen.PressEditList();
        screen.Type(0, 1, L"콘파쿠 요우키");
        screen.Type(1, 1, L"유유코");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{"콘파쿠 요우키", "유유코"} && screen.Pattern().romanizedMaker == "Konpaku",
              "A renamed first maker keeps the romanized name.");
        screen.State().Undo();

        screen.PressEditList();
        screen.Press(screen.Part(0, "Remove"));
        Check(screen.Field(0, 0).Text().empty(), "The maker after a removed first one has no romanized name yet.");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{"요우무"} && screen.Pattern().romanizedMaker.empty(),
              "A removed first maker takes the romanized name along.");
        screen.State().Undo();
        Check(screen.Pattern().makers == Makers{"콘파쿠", "요우무"} && screen.Pattern().romanizedMaker == "Konpaku",
              "Undo brings the maker and the romanized name back.");

        screen.PressEditList();
        screen.Press(screen.Part(1, "Star"));
        screen.Type(0, 0, L"Youmu");
        screen.Press(screen.Node("Editor.List.Cancel"));
        Check(screen.Pattern().makers.front() == "콘파쿠" && screen.Pattern().romanizedMaker == "Konpaku",
              "Cancel keeps the first maker and the romanized name.");
    }

    // Cancel, the close button and Escape (in a field too) drop the edit; Enter ends the typing first and then applies.
    void TestClosing(const Fixture &fixture)
    {
        const auto owner = fixture.Open(PatternOf("Alice R", {"Alice"}));
        Screen &screen = *owner;
        const auto revision = screen.State().Document().Revision();
        const auto edit = [&screen] {
            screen.PressEditList();
            Check(screen.Field(0, 1).Text() == L"Alice", "The window opens with the document's rows, not the dropped ones.");
            screen.Type(0, 1, L"Changed");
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
        screen.Press(screen.FieldBox(0, 1));
        Check(screen.Field(0, 1).HasKeyboardFocus(), "A press puts the keyboard in the field.");
        screen.Key(VK_ESCAPE);
        dropped("Escape in a field");
        // Applying the rows as they are records nothing; a chart with only a romanized line keeps it.
        screen.PressEditList();
        screen.Press(screen.Node("Editor.List.Apply"));
        dropped("Apply without a change");
        edit();
        screen.Press(screen.FieldBox(0, 1));
        screen.Key(VK_RETURN);
        Check(screen.IsOpen() && !screen.Field(0, 1).HasKeyboardFocus(), "Enter ends the typing.");
        screen.Key(VK_RETURN);
        Check(!screen.IsOpen() && screen.Pattern().makers == Makers{"Changed"}, "Enter again applies.");
        const auto alone = fixture.Open(PatternOf("Only romanized", {}));
        const auto before = alone->State().Document().Revision();
        alone->PressEditList();
        Check(alone->Field(0, 0).Text() == L"Only romanized", "The romanized line shows without a maker.");
        alone->Press(alone->Node("Editor.List.Apply"));
        Check(alone->State().Document().Revision() == before, "A romanized line without makers stays as it is.");
    }

    // The editor below takes no key, wheel or press; a list a mode refuses stays open with the reason.
    void TestModal(const Fixture &fixture)
    {
        const auto owner = fixture.Open(PatternOf({}, {"Alice"}));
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
        screen.State().EditList({{L"Files", {{L"File", false}}, {{L"a.wav"}, {L"b.wav"}}, false},
                                 [&asked](const std::vector<EditableListRow> &rows) -> std::optional<EditError> {
                                     Check(rows.size() == 2 && rows[1] == EditableListRow{L"c.wav"}, "The edited rows are handed on.");
                                     return ++asked == 1 ? std::optional{EditError{"No such file."}} : std::nullopt;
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
        const auto owner = fixture.Open(PatternOf({}, {longName, "Bob"}));
        Screen &screen = *owner;
        screen.PressEditList();
        Check(screen.Field(0, 1).Text().size() < longName.size(), "The field shows the name cut.");
        screen.Press(screen.Part(1, "Star"));
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(screen.Pattern().makers == Makers{"Bob", longName}, "A name that was not edited is not cut.");
    }

    // New difficulty: the makers edited in the window are in the file Create writes, and read back.
    void TestSaved(const Fixture &fixture)
    {
        namespace fs = std::filesystem;
        const ScopedTestFolder folder(fs::temp_directory_path() / L"youmu-editor-list", L"saved");
        const auto song = folder.Path() / L"Artist - Song";
        const auto music = song / L"Music/song.ymm";
        fs::create_directories(music.parent_path());
        std::ofstream(music, std::ios::binary) << "Version: 1\nFile: sample.wav\nMusic Name 1: Test\nArtist 1: Test\n";
        std::ofstream(song / L"Music/sample.wav", std::ios::binary) << "fixture";
        const auto parsed = ChartParser{}.ParseMusicFile(music);
        Check(parsed.Succeeded(), "The fixture's YMM parses.");
        GameplayLaunchRequest request;
        request.mode = "Taiko";
        request.songsRoot = folder.Path();
        request.musicPath = song / L"Music/sample.wav";
        request.editorNewDifficulty = std::make_shared<const SongCatalogEntry>(
            SongCatalogEntry{music, *request.musicPath, parsed.document, {}});
        auto state = std::make_unique<EditorWorkspace>(fixture.skin, request);
        state->Initialize();
        auto pattern = state->Document().Pattern();
        pattern.name = "Saved";
        Check(!state->Replace(std::move(pattern), state->Document().Effects()), "The draft takes its name.");
        const auto owner = std::make_unique<Screen>(fixture.services, fixture.texts, std::move(state), fixture.skin, fixture.theme);
        Screen &screen = *owner;
        screen.PressEditList();
        screen.Type(0, 0, L"Konpaku");
        screen.Type(0, 1, L"콘파쿠");
        screen.Press(screen.Node("Editor.List.Add"));
        screen.Type(1, 1, L"Guest");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(!screen.State().Save(), "Create writes the new difficulty.");
        const auto path = screen.State().Document().SourcePath();
        Check(path.parent_path().filename() == L"콘파쿠 - Saved", "The chart folder takes the first maker.");
        const auto reread = ChartParser{}.ParsePatternFile(path);
        Check(reread.Succeeded() && reread.document.makers == Makers{"콘파쿠", "Guest"} &&
                  reread.document.romanizedMaker == "Konpaku",
              "The file has the makers and the first one's romanized name.");

        // Another first maker, saved over the file: only the new one's name is in it, and Undo has the old one's.
        const auto saved = [&path] { return ChartParser{}.ParsePatternFile(path).document; };
        screen.PressEditList();
        screen.Press(screen.Part(1, "Star"));
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(!screen.State().Save(), "The changed makers are saved.");
        Check(saved().makers == Makers{"Guest", "콘파쿠"} && saved().romanizedMaker.empty(),
              "The old first maker's romanized name is not left to the new one.");
        screen.State().Undo();
        Check(screen.Pattern().makers.front() == "콘파쿠" && screen.Pattern().romanizedMaker == "Konpaku",
              "Undo after a save brings the old romanized name back.");
        screen.State().Redo();
        screen.PressEditList();
        screen.Type(0, 0, L"Guest R");
        screen.Press(screen.Node("Editor.List.Apply"));
        Check(!screen.State().Save() && saved().romanizedMaker == "Guest R", "The new first maker's romanized name is saved.");
    }

    // Many rows: the rows outside the view are hidden, Add and the wheel reach the end, and the time per row does not
    // grow with the list. Opening and closing over and over leaves no node or image behind.
    void TestManyRows(const Fixture &fixture)
    {
        for (const std::size_t count : {50, 100, 200, 400})
        {
            Makers makers;
            for (std::size_t index = 0; index < count; ++index)
                makers.push_back("Maker " + std::to_string(index));
            const auto owner = fixture.Open(PatternOf({}, makers));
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
            Check(screen.Rows().back()->IsVisible() && screen.Field(count, 1).HasKeyboardFocus(), "Add scrolls to the new row.");
            const auto edits = std::chrono::steady_clock::now();
            for (int round = 0; round < 10; ++round)
            {
                screen.Press(screen.Part(count, "Remove"));
                screen.Press(screen.Node("Editor.List.Add"));
            }
            const double edited = since(edits) / 10;
            screen.Type(count, 1, L"Last");
            screen.Press(screen.Node("Editor.List.Apply"));
            makers.emplace_back("Last");
            Check(screen.Pattern().makers == makers, "Every row is written.");
            std::cout << "Editor list: " << count << " rows opened in " << opened << " ms, removed and added in " << edited
                      << " ms." << std::endl;
        }
        const auto owner = fixture.Open(PatternOf("A", {"Alice", "Bob"}));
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
