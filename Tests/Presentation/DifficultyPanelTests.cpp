#include "MusicSelectTestInput.h"
#include "App/DifficultyDisplay.h"
#include "Catalog/ChartHash.h"
#include "GameScene/MusicSelectScene/Submodules/DifficultyPanel.h"
#include "GameScene/MusicSelectScene/Submodules/MusicSelectView.h"
#include "Parsing/ChartParser.h"
#include "Presentation/DisplayText.h"
#include "Presentation/NodeParts.h"
#include "Presentation/RectangleBatchVisual.h"
#include "Presentation/UiKit.h"
#include "ScopedTestFolder.h"
#include "TestAssets.h"
#include "../CommandChecks.h"
#include "../SongSelectionEdits.h"
#include <Windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

using namespace PhantomCore;

namespace
{
    // How long a test waits for a value; it ends only one that hangs.
    constexpr auto Patience = std::chrono::seconds{60};

    void Check(const bool value, const char *const message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    Visual2DNode *Find(Visual2DNode &node, const std::string_view name)
    {
        if (node.Name() == name)
            return &node;
        for (const auto &child : node.Children())
            if (auto *const found = Find(*child, name))
                return found;
        return nullptr;
    }
    Visual2DNode &Need(Visual2DNode &node, const std::string_view name)
    {
        auto *const found = Find(node, name);
        if (found == nullptr)
            throw std::runtime_error("No node named " + std::string(name) + ".");
        return *found;
    }
    std::wstring TextOf(Visual2DNode &node)
    {
        const auto *const text = node.GetComponent<TextVisualComponent>();
        return text != nullptr ? std::wstring(text->Text()) : std::wstring{};
    }
    // A chart file of `notes` 16th notes with runs of one colour, and its catalog entry.
    SongCatalogPattern WriteChart(const std::filesystem::path &file, const std::size_t notes)
    {
        std::string text = "Version: 1\nPattern Name: Test\nBase BPM: 170\n[Difficulty]\nMode: Taiko\nJudgeLevel: 50.00\n[Pattern]\n";
        for (std::size_t note = 0; note < notes; ++note)
            text += std::format("{}/16,{},0\n{}", note % 16, note / 3 % 2 + 1, note % 16 == 15 ? "--\n" : "");
        std::ofstream(file, std::ios::binary) << text;
        SongCatalogPattern pattern;
        pattern.patternPath = file;
        pattern.pattern = ChartParser{}.ParsePattern(text).document;
        pattern.noteCount = notes;
        pattern.chartHash = TryChartFileHash(file).value();
        return pattern;
    }

    // One row of the list as it is shown.
    struct ShownRow
    {
        std::wstring name;
        std::array<std::wstring, 3> values;
        bool chosen{};
        NodeId id;
    };
    std::vector<ShownRow> RowsIn(Visual2DNode &root)
    {
        std::vector<ShownRow> rows;
        auto &content = ui_kit::View(Need(root, "Difficulty.Styles")).Content();
        for (const auto &child : content.Children())
        {
            if (child->Name() != "Difficulty.Style" || !child->IsVisible())
                continue;
            rows.push_back({TextOf(Need(*child, "Name")),
                            {TextOf(Need(*child, "Difficulty.physical")), TextOf(Need(*child, "Difficulty.reading")),
                             TextOf(Need(*child, "Difficulty.total"))},
                            Need(*child, "Mark").IsVisible(), child->Id()});
        }
        return rows;
    }
    std::vector<std::wstring> NamesIn(Visual2DNode &root)
    {
        std::vector<std::wstring> names;
        for (auto &row : RowsIn(root))
            names.push_back(std::move(row.name));
        return names;
    }
    ShownRow ChosenIn(Visual2DNode &root)
    {
        const auto rows = RowsIn(root);
        Check(std::ranges::count_if(rows, &ShownRow::chosen) == 1, "One row is chosen.");
        return *std::ranges::find_if(rows, &ShownRow::chosen);
    }
    // The names the choices hold, in the module's order.
    std::vector<std::wstring> NamesOf(const TextCatalog &texts, const DifficultyTool tool, const DifficultyStrokes strokes)
    {
        std::vector<std::wstring> names;
        for (const auto &style : DifficultyRules::Styles())
            if (style.tool == tool && style.strokes <= strokes)
                names.push_back(DifficultyStyleName(texts, style.name));
        return names;
    }
    // The first way of playing with the lowest total, among those the choices hold.
    std::wstring EasiestIn(const TextCatalog &texts, const std::vector<StyleGrades> &grades, const DifficultyGoal goal,
                           const DifficultyTool tool, const DifficultyStrokes strokes)
    {
        const auto styles = DifficultyRules::Styles();
        std::optional<std::size_t> easiest;
        const auto total = [&](const std::size_t style) { return grades[style][static_cast<std::size_t>(goal)].total; };
        for (std::size_t style = 0; style < styles.size(); ++style)
        {
            if (styles[style].tool != tool || styles[style].strokes > strokes)
                continue;
            if (!easiest || total(style) < total(*easiest))
                easiest = style;
        }
        return DifficultyStyleName(texts, styles[easiest.value()].name);
    }
    std::size_t VisibleNamed(Visual2DNode &root, const std::string_view name)
    {
        std::size_t count = 0;
        for (const auto &child : root.Children())
            count += child->Name() == name && child->IsVisible() ? 1U : 0U;
        return count;
    }
    std::size_t RectanglesIn(Visual2DNode &graph)
    {
        std::vector<DrawPacket> packets;
        Need(graph, "Lines").GetComponent<RectangleBatchVisual>()->AppendDrawPackets(packets);
        const auto *const batch = packets.empty() ? nullptr : std::get_if<RectangleBatchPacket>(&packets.front().content);
        return batch != nullptr ? batch->rectangles->size() : 0;
    }

    // Draws nothing; every picture is there.
    class Renderer final : public Visual2DRenderSystem
    {
      public:
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &, ImageFit) override
        {
            return ImageHandle{++id_};
        }
        std::variant<ImageHandle, std::string> CreateCanvasImage(const Visual2DCanvas &, const std::uint32_t width,
                                                                 const std::uint32_t height) override
        {
            if (full)
                return std::string("No descriptor is free.");
            ++drawn;
            pixels = {width, height};
            return ImageHandle{++id_};
        }
        std::optional<Size> GetImageSize(ImageHandle) const noexcept override { return Size{96, 96}; }
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point, std::uint32_t) override {}
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &, Size, const Float4x4 &) override {}
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t, std::uint32_t) override
        {
            return {};
        }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override {}

        // The images made of a Canvas: how many, and the last one's pixels.
        std::size_t drawn{};
        std::array<std::uint32_t, 2> pixels{};
        bool full{}; // No image can be made of a Canvas.

      private:
        std::uint64_t id_{};
    };

    // The panel on its own Canvas over charts of its own, which it measures.
    struct Fixture
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        std::unique_ptr<Visual2DCanvas> canvas = std::make_unique<Visual2DCanvas>(Size{1280, 720}, CanvasScaleMode::Fixed);
        TextCatalog texts{"Client/Texts/Languages"};
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        std::unique_ptr<const UiTheme> theme = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        SkinSetSelection skin{assets};
        const ScopedTestFolder folder{std::filesystem::absolute("build/difficulty-panel-tests"), L"run"};
        ChartDifficulties difficulties{std::nullopt, DifficultyRules{}};
        DifficultyDetails details{difficulties};
        std::optional<DifficultyPanel> panel;

        // With pictures, the graph is an image of the renderer's.
        explicit Fixture(const bool pictures = false)
        {
            if (pictures)
                visuals.Initialize(renderer, {1280, 720});
            panel.emplace(*canvas, texts, skin, *theme, pictures ? &visuals : nullptr);
        }
        ~Fixture()
        {
            panel.reset();
            canvas.reset();
        }
        Fixture(const Fixture &) = delete;
        Fixture &operator=(const Fixture &) = delete;

        [[nodiscard]] Visual2DNode &Root() const { return canvas->Root(); }
        void Frame()
        {
            static_cast<void>(difficulties.Poll());
            details.Poll();
            panel->Follow(details);
        }
        template <class Done> void Until(const char *const what, const Done done)
        {
            const auto deadline = std::chrono::steady_clock::now() + Patience;
            while (!done())
            {
                Check(std::chrono::steady_clock::now() < deadline, what);
                Frame();
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            Frame();
        }
        void Send(const std::string_view name, const Action::Change change)
        {
            Action action;
            action.source = Need(Root(), name).Id();
            action.change = change;
            panel->ProcessAction(action);
            Frame();
        }
        void Click(const std::string_view name) { Send(name, Action::Clicked{}); }
        void Pick(const std::string_view group, const std::size_t index) { Send(group, Action::SelectionChanged{index}); }
        void ClickRow(const std::size_t row)
        {
            Action action;
            action.source = RowsIn(Root())[row].id;
            action.change = Action::Clicked{};
            panel->ProcessAction(action);
            Frame();
        }
        [[nodiscard]] std::wstring Goal(const std::string_view name) const
        {
            return TextOf(Need(Need(Root(), "Difficulty.Goal." + std::string(name)), "Value"));
        }
        [[nodiscard]] std::wstring Shown(const double grade, const DifficultyScale scale) const
        {
            return display_text::Difficulty(details.Rules().Shown(grade, scale));
        }
    };

    void TestStyleNames()
    {
        TextCatalog texts("Client/Texts/Languages");
        const auto styles = DifficultyRules::Styles();
        for (const auto &style : styles)
        {
            const auto found = std::ranges::find(DifficultyStyleTexts, style.name, &DifficultyStyleText::style);
            Check(found != DifficultyStyleTexts.end() && !texts.Get(found->textKey).empty(),
                  "Every way of playing the module measures has a name in the texts.");
        }
        Check(DifficultyStyleTexts.size() == styles.size(), "The texts name no way of playing that is not measured.");
        Check(DifficultyStyleName(texts, "kkdd1") == L"kkdd 1" && DifficultyStyleName(texts, "new way") == L"new way",
              "A way of playing the texts do not know shows the module's name.");
        std::vector<std::wstring> names;
        for (const auto &style : styles)
            names.push_back(DifficultyStyleName(texts, style.name));
        std::ranges::sort(names);
        Check(std::ranges::adjacent_find(names) == names.end(), "No two ways of playing have one name.");
        const auto english = NamesOf(texts, DifficultyTool::Keyboard, DifficultyStrokes::Two);
        for (const auto language : {Language::Korean, Language::Japanese})
        {
            texts.SetLanguage(language);
            Check(NamesOf(texts, DifficultyTool::Keyboard, DifficultyStrokes::Two) == english,
                  "The names of the ways of playing are the same in every language.");
        }
    }

    void TestPanel()
    {
        Fixture f;
        const auto chart = WriteChart(f.folder.Path() / "chart.ymp", 96);
        const auto key = DifficultyKeyOf(chart).value();
        const DifficultyView view;
        f.details.Show(chart.patternPath, key, 1.0);
        f.panel->Open(view);
        f.Frame();
        auto &graph = Need(f.Root(), "Difficulty.Graph");
        // Not measured yet: the names, no value anywhere, and the graph's bare axis.
        auto rows = RowsIn(f.Root());
        const auto dash = std::wstring(display_text::NoValue);
        const auto none = [&](const ShownRow &row) { return std::ranges::all_of(row.values, [&](const auto &value) { return value == dash; }); };
        Check(rows.size() == 19 && rows.front().name == L"One Handed" && std::ranges::all_of(rows, none),
              "A chart not measured yet lists the ways of playing without values.");
        Check(std::ranges::none_of(rows, &ShownRow::chosen) && f.Goal("96") == dash, "Nothing is chosen and no goal has a value.");
        Check(VisibleNamed(graph, "Time") == 0 && VisibleNamed(graph, "Value") == 0 && RectanglesIn(graph) == 1,
              "The graph is its bare axis.");
        // Every way of playing has its place, before there are values and whatever they are.
        const auto places = NamesIn(f.Root());
        Check(places == NamesOf(f.texts, DifficultyTool::Keyboard, DifficultyStrokes::Two), "The rows are in the module's order.");
        const auto &list = ui_kit::View(Need(f.Root(), "Difficulty.Styles"));
        const auto listBounds = Need(f.Root(), "Difficulty.Styles").BoundsInCanvas();
        const auto lastRow = f.canvas->FindNode(rows.back().id)->BoundsInCanvas();
        Check(!list.IsScrollable() && lastRow.y >= listBounds.y - .5F, "The longest list is shown whole.");
        const auto window = Need(f.Root(), "Difficulty.Panel").BoundsInCanvas();
        Check(window.width == 1000 && window.y >= -360 && window.y + window.height <= 360, "The panel fits the screen at its own size.");
        f.ClickRow(3);
        Check(f.details.Graph() == nullptr, "A row without values has no graph to ask for.");

        f.difficulties.SetCharts({{chart.patternPath, key, *chart.noteCount}});
        f.difficulties.Start();
        f.Until("The table comes.", [&] { return f.details.Table() != nullptr; });
        f.Until("The graph comes.", [&] { return f.details.Graph() != nullptr; });
        const auto &table = *f.details.Table();
        const auto styles = DifficultyRules::Styles();
        rows = RowsIn(f.Root());
        Check(NamesIn(f.Root()) == places && std::ranges::none_of(rows, none), "The values come without moving a row.");
        const auto easiest = [&](const std::vector<StyleGrades> &grades, const DifficultyGoal goal, const DifficultyTool tool,
                                 const DifficultyStrokes strokes) { return EasiestIn(f.texts, grades, goal, tool, strokes); };
        const auto listed = GradesFor(f.difficulties.Find(key)->styles, view.basis, view.strokes, view.type)[static_cast<std::size_t>(view.goal)];
        const auto first = ChosenIn(f.Root());
        Check(first.name == easiest(table.buzzing, view.goal, DifficultyTool::Keyboard, view.strokes) && first.name != places.front(),
              "The easiest is chosen first, wherever its row is.");
        Check(first.values[2] == f.Shown(listed, view.scale) && f.Goal("96") == f.Shown(listed, view.scale),
              "It has the value the song list shows.");
        Check(VisibleNamed(graph, "Time") >= 2 && VisibleNamed(graph, "Value") >= 2 && RectanglesIn(graph) > 100,
              "Its graph is drawn with its times and values.");

        // Another row: its goals, and then its graph.
        const auto second = rows.back();
        f.ClickRow(rows.size() - 1);
        Check(f.Goal("96") == second.values[2] && RowsIn(f.Root()).back().chosen, "A clicked row shows its goals.");
        f.Until("The other graph comes.", [&] { return f.details.Graph() != nullptr; });
        Check(TextOf(Need(graph, "Style")) == second.name, "The graph names its way of playing.");
        // Another goal changes the values, not the rows' places nor the chosen way of playing.
        for (const auto &goal : DifficultyGoalChoices)
        {
            f.Click("Difficulty.Goal." + std::string(goal.name));
            const auto chosen = ChosenIn(f.Root());
            Check(NamesIn(f.Root()) == places && chosen.name == second.name && chosen.values[2] == f.Goal(goal.name),
                  "A goal keeps the rows' places and the chosen one.");
        }
        f.Click("Difficulty.Goal.perfect");
        // One stroke, and drums: only the ways of playing they hold.
        f.Pick("Difficulty.Strokes", 0);
        Check(NamesIn(f.Root()) == NamesOf(f.texts, DifficultyTool::Keyboard, DifficultyStrokes::One),
              "One stroke leaves the double strokes out and keeps the order.");
        Check(ChosenIn(f.Root()).name == easiest(table.buzzing, DifficultyGoal::Perfect, DifficultyTool::Keyboard, DifficultyStrokes::One),
              "The easiest takes the place of a double stroke.");
        f.Pick("Difficulty.Tool", 1);
        Check(NamesIn(f.Root()) == NamesOf(f.texts, DifficultyTool::Drum, DifficultyStrokes::One) &&
                  ChosenIn(f.Root()).name == easiest(table.buzzing, DifficultyGoal::Perfect, DifficultyTool::Drum, DifficultyStrokes::One) &&
                  std::ranges::all_of(RowsIn(f.Root()), [](const ShownRow &row) { return row.name.starts_with(L"Stick "); }),
              "Drums have their own ways of playing, and the easiest takes the place of one they lack.");
        f.Pick("Difficulty.Strokes", 1);
        f.Pick("Difficulty.Tool", 0);
        f.Click("Difficulty.Goal.fullcombo");
        // Every row's total, from the table in the module's order.
        const auto showsAll = [&](const std::vector<StyleGrades> &grades) {
            std::vector<std::wstring> totals;
            for (std::size_t style = 0; style < styles.size(); ++style)
                if (styles[style].tool == DifficultyTool::Keyboard)
                    totals.push_back(f.Shown(grades[style][static_cast<std::size_t>(DifficultyGoal::FullCombo)].total, view.scale));
            return NamesIn(f.Root()) == places && std::ranges::equal(RowsIn(f.Root()), totals, {}, [](const ShownRow &row) { return row.values[2]; });
        };
        Check(showsAll(table.buzzing), "The panel starts with mono buzz.");
        f.Click("Difficulty.MonoBuzz");
        Check(showsAll(table.plain) && !ui_kit::SwitchOf(Need(f.Root(), "Difficulty.MonoBuzz")).IsOn(),
              "Mono buzz off shows the values without it.");

        // The parameters in the graph's place.
        auto &parameters = Need(f.Root(), "Difficulty.Parameters");
        Check(!parameters.IsVisible() && graph.IsVisible(), "The graph comes first.");
        f.Pick("Difficulty.Tabs", 1);
        auto &content = ui_kit::View(Need(parameters, "View")).Content();
        Check(parameters.IsVisible() && !graph.IsVisible() && VisibleNamed(content, "Name") == f.details.Rules().Parameters().size(),
              "Parameters lists every number.");
        Check(ui_kit::View(Need(parameters, "View")).IsScrollable(), "They scroll.");
        const auto shows = [&](const std::wstring_view text) {
            return std::ranges::any_of(content.Children(), [&](const auto &child) { return child->Name() == "Value" && TextOf(*child) == text; });
        };
        const auto settings = f.details.Rules().Parameters();
        Check(std::ranges::find(settings, std::string("0.3333333333333333"), &DifficultyParameter::text) != settings.end() &&
                  shows(L"0.3333") && !shows(L"0.3333333333333333"),
              "A long fraction is shown with four digits and measured with all of them.");
        Check(shows(L"0.925") && shows(L"4000") && shows(L"none"), "Short numbers and words are shown as they are.");

        // Escape and Enter close it; what was chosen here is gone the next time.
        for (const auto closing : {VK_ESCAPE, VK_RETURN})
        {
            InputState input;
            InputStateTestAccess::Key(input, static_cast<std::uint16_t>(closing), true);
            f.panel->ProcessInput(input, {});
            Check(!f.panel->IsVisible(), "Escape and Enter close the panel.");
            f.panel->Open({DifficultyScale::Stars, DifficultyGoal::Accuracy85, DifficultyType::Physical, {}, DifficultyStrokes::One});
            f.Frame();
        }
        const auto stars = GradesFor(f.difficulties.Find(key)->styles, {}, DifficultyStrokes::One, DifficultyType::Total)[static_cast<std::size_t>(DifficultyGoal::Accuracy85)];
        Check(ChosenIn(f.Root()).values[2] == f.Shown(stars, DifficultyScale::Stars) && graph.IsVisible() &&
                  ui_kit::SwitchOf(Need(f.Root(), "Difficulty.MonoBuzz")).IsOn(),
              "It opens with the song list's view and nothing left of the last time.");
        f.Click("Difficulty.Apply");
        Check(!f.panel->IsVisible(), "Done closes the panel.");

        // The options' tool and way of playing: the panel opens on them, with the number the song list shows.
        const auto styleOf = [&styles](const DifficultyTool tool, const DifficultyStrokes strokes) {
            const auto found = std::ranges::find_if(
                styles, [=](const DifficultyStyle &style) { return style.tool == tool && style.strokes == strokes; });
            return static_cast<std::size_t>(found - styles.begin());
        };
        const auto chosenTab = [&f](const std::string_view group) { return ui_kit::TabsOf(Need(f.Root(), group)).Chosen(); };
        const auto opens = [&](const DifficultyBasis &basis, const DifficultyStrokes played, const DifficultyStrokes shown,
                               const std::string &what) {
            DifficultyView chosen{DifficultyScale::Level, DifficultyGoal::Accuracy96, DifficultyType::Total, basis, played};
            const auto listedAs = [&](const DifficultyType type) {
                return f.Shown(GradesFor(f.difficulties.Find(key)->styles, basis, played, type)[static_cast<std::size_t>(chosen.goal)], chosen.scale);
            };
            f.panel->Open(chosen);
            f.Frame();
            const auto row = ChosenIn(f.Root());
            const auto number = listedAs(DifficultyType::Total);
            const auto name = basis.style ? DifficultyStyleName(f.texts, styles[*basis.style].name)
                                          : easiest(table.buzzing, chosen.goal, basis.tool, played);
            Check(chosenTab("Difficulty.Tool") == static_cast<std::size_t>(basis.tool) &&
                      chosenTab("Difficulty.Strokes") == static_cast<std::size_t>(shown) &&
                      NamesIn(f.Root()) == NamesOf(f.texts, basis.tool, shown),
                  (what + " (tool, strokes and rows)").c_str());
            Check(row.name == name && row.values[2] == number && f.Goal("96") == number,
                  (what + " (chosen row and its number)").c_str());
            Check(row.values[0] == listedAs(DifficultyType::Physical), (what + " (its Physical is the list's)").c_str());
            // The list's type changes nothing here: the same row, its three values and its goals' totals.
            chosen.type = DifficultyType::Physical;
            f.panel->Open(chosen);
            f.Frame();
            const auto again = ChosenIn(f.Root());
            Check(again.name == row.name && again.values == row.values && f.Goal("96") == number,
                  (what + " (whatever the list's type)").c_str());
            // The graph of the way of playing it opened on comes and is drawn, in place of the one shown before.
            f.Until("The graph of the opened way of playing comes.", [&] { return f.details.Graph() != nullptr; });
            Check(TextOf(Need(graph, "Style")) == name && RectanglesIn(graph) > 100, (what + " (its graph is drawn)").c_str());
        };
        const auto oneStroke = styleOf(DifficultyTool::Keyboard, DifficultyStrokes::One);
        const auto twoStrokes = styleOf(DifficultyTool::Keyboard, DifficultyStrokes::Two);
        const auto drum = styleOf(DifficultyTool::Drum, DifficultyStrokes::One);
        Check(std::max({oneStroke, twoStrokes, drum}) < styles.size(), "The module has such ways of playing.");
        opens({DifficultyTool::Drum, std::nullopt}, DifficultyStrokes::One, DifficultyStrokes::One, "The drum's easiest opens on the drum");
        opens({DifficultyTool::Drum, drum}, DifficultyStrokes::Two, DifficultyStrokes::Two, "A way of playing of the drum opens chosen");
        opens({DifficultyTool::Keyboard, oneStroke}, DifficultyStrokes::Two, DifficultyStrokes::Two,
              "A one-stroke way of playing opens chosen under the played strokes");
        opens({DifficultyTool::Keyboard, twoStrokes}, DifficultyStrokes::One, DifficultyStrokes::Two,
              "A two-stroke way of playing opens on Stroke 2 whatever is played");
        opens({DifficultyTool::Keyboard, twoStrokes}, DifficultyStrokes::Two, DifficultyStrokes::Two,
              "A two-stroke way of playing opens chosen");
        // What is chosen in the panel afterwards is the panel's alone, and the easiest takes over as before.
        f.Pick("Difficulty.Strokes", 0);
        Check(ChosenIn(f.Root()).name == easiest(table.buzzing, DifficultyGoal::Accuracy96, DifficultyTool::Keyboard, DifficultyStrokes::One),
              "Leaving the strokes of the opened way of playing gives its place to the easiest.");
        opens({}, DifficultyStrokes::Two, DifficultyStrokes::Two, "Nothing chosen opens on the keyboard's easiest again");
        f.panel->Dismiss();
        // Another chart: its values in the same places.
        const auto other = WriteChart(f.folder.Path() / "other.ymp", 40);
        f.details.Show(other.patternPath, DifficultyKeyOf(other).value(), 1.0);
        f.panel->Open(view);
        f.Frame();
        Check(NamesIn(f.Root()) == places, "A chart without values has the same rows.");
        f.difficulties.SetCharts({{other.patternPath, DifficultyKeyOf(other).value(), *other.noteCount}});
        f.Until("The other table comes.", [&] { return f.details.Table() != nullptr; });
        Check(NamesIn(f.Root()) == places && ChosenIn(f.Root()).name == easiest(f.details.Table()->buzzing, view.goal, DifficultyTool::Keyboard, view.strokes),
              "Another chart keeps the rows' places and has its own easiest.");
        // A narrower window scales the panel down whole.
        f.canvas->SetFixedLogicalSize({800, 720});
        f.panel->Open(view);
        f.Frame();
        const auto bounds = Need(f.Root(), "Difficulty.Panel").BoundsInCanvas();
        Check(bounds.width <= 800.5F && bounds.x >= -400.5F, "A window narrower than the panel scales it down.");
    }

    // At another Accelerate the panel shows the values the list has, carried over, and the measured ones once they are there:
    // table, goals and graph change together.
    void TestPanelRates()
    {
        Fixture f;
        const auto chart = WriteChart(f.folder.Path() / "chart.ymp", 96);
        const auto key = DifficultyKeyOf(chart).value();
        const auto &rules = f.details.Rules();
        const auto measure = [&](const DifficultyRate rate) {
            f.difficulties.SetCharts({{chart.patternPath, key, *chart.noteCount, rate}});
            f.Until("The chart is measured at the rate.", [&] {
                const auto *const value = f.difficulties.Find(key);
                return value != nullptr && value->rate == rate;
            });
        };
        f.difficulties.Start();
        measure({});
        const auto kept = f.difficulties.Find(key)->styles;
        const DifficultyView view;
        // The chosen row and the goals are what the list shows at the multiplier, worked out from a rate's values.
        const auto shows = [&](const ListedStyles &styles, const DifficultyRate measured, const double multiplier, const std::string &what) {
            f.Until("The graph comes.", [&] { return f.details.Graph() != nullptr; });
            const auto row = ChosenIn(f.Root());
            const auto conversion = rules.ConversionTo(multiplier, measured);
            for (const auto type : {DifficultyType::Total, DifficultyType::Physical})
            {
                const auto grades = GradesFor(styles, view.basis, view.strokes, type, conversion);
                const auto number = f.Shown(grades[static_cast<std::size_t>(view.goal)], view.scale);
                Check(row.values[type == DifficultyType::Physical ? 0 : 2] == number, (what + " (row)").c_str());
                Check(type == DifficultyType::Physical || f.Goal("96") == number, (what + " (goal)").c_str());
            }
            double hardest = 0;
            for (const auto &hit : f.details.Graph()->hits)
                hardest = std::max(hardest, hit.total);
            return hardest;
        };
        const auto open = [&](const double multiplier) {
            f.details.Show(chart.patternPath, key, multiplier);
            f.panel->Open(view);
            f.Until("The table comes.", [&] { return f.details.Table() != nullptr; });
        };
        open(1.0);
        const auto plain = shows(kept, {}, 1.0, "The chart as it is");
        const auto end = f.details.Graph()->hits.back().time;
        open(1.02);
        const auto slightly = shows(kept, {}, 1.02, "Between two steps");
        const auto fast = DifficultyRate::Nearest(1.5);
        open(1.52);
        const auto estimated = shows(kept, {}, 1.52, "Before it is measured");
        Check(plain < slightly && slightly < estimated, "A faster play asks more of every hit.");
        // The list's measurement ends while the panel is open: the chosen row stays and takes its measured values.
        const auto row = ChosenIn(f.Root()).name;
        const auto styles = DifficultyRules::Styles();
        const auto style = static_cast<std::size_t>(std::ranges::find_if(styles, [&](const DifficultyStyle &each) {
                                                        return DifficultyStyleName(f.texts, each.name) == row;
                                                    }) - styles.begin());
        measure(fast);
        const auto measured = f.difficulties.Find(key)->styles;
        Check(measured != kept, "The faster chart has its own values.");
        f.Until("The panel takes them.", [&] {
            const auto grades = GradesFor(measured, {view.basis.tool, style}, view.strokes, view.type, rules.ConversionTo(1.52, fast));
            const auto chosen = ChosenIn(f.Root());
            return chosen.name == row && chosen.values[2] == f.Shown(grades[static_cast<std::size_t>(view.goal)], view.scale);
        });
        // Opened again it starts from the easiest one of the measured values, as the list does.
        open(1.52);
        static_cast<void>(shows(measured, fast, 1.52, "Measured"));
        Check(f.details.Graph()->hits.size() == *chart.noteCount && std::abs((f.details.Graph()->hits.back().time - end).count()) <= 1,
              "Its graph stands in the chart's own time.");
    }

    // Opening, clicking every row and closing again and again: what is shown is always the last thing asked for.
    void TestFastClicks()
    {
        Fixture f;
        const auto chart = WriteChart(f.folder.Path() / "chart.ymp", 64);
        const auto key = DifficultyKeyOf(chart).value();
        f.difficulties.SetCharts({{chart.patternPath, key, *chart.noteCount}});
        f.difficulties.Start();
        f.Until("The chart is measured.", [&] { return f.difficulties.Find(key) != nullptr; });
        auto longest = std::chrono::steady_clock::duration::zero();
        for (std::size_t turn = 0; turn < 60; ++turn)
        {
            const auto began = std::chrono::steady_clock::now();
            f.details.Show(chart.patternPath, key, 1.0);
            f.panel->Open({});
            f.Frame();
            for (std::size_t row = 0; row < RowsIn(f.Root()).size(); ++row)
                f.ClickRow(row);
            f.Pick("Difficulty.Tool", turn % 2);
            f.panel->Dismiss();
            f.details.Close();
            longest = std::max(longest, std::chrono::steady_clock::now() - began);
        }
        f.details.Show(chart.patternPath, key, 1.0);
        f.panel->Open({});
        f.Frame();
        f.ClickRow(5);
        const auto chosen = RowsIn(f.Root())[5].name;
        f.Until("The last graph comes.", [&] { return f.details.Graph() != nullptr; });
        Check(TextOf(Need(f.Root(), "Style")) == chosen && f.details.Graph()->hits.size() == *chart.noteCount, "The last row's graph is shown.");
        std::cout << "Difficulty panel: 60 openings with every row clicked, the longest opening "
                  << std::chrono::duration<double, std::milli>(longest).count() << " ms.\n";
    }

    // The graph is one image, drawn again only when the graph is another one, and let go with the panel.
    void TestGraphImage()
    {
        Fixture f(true);
        const auto chart = WriteChart(f.folder.Path() / "chart.ymp", 96);
        const auto key = DifficultyKeyOf(chart).value();
        const auto closed = f.visuals.LiveLeases();
        f.difficulties.SetCharts({{chart.patternPath, key, *chart.noteCount}});
        f.difficulties.Start();
        f.details.Show(chart.patternPath, key, 1.0);
        f.panel->Open({});
        f.Until("The graph comes.", [&] { return f.details.Graph() != nullptr; });
        const auto lines = [&]() -> Visual2DNode & { return Need(Need(f.Root(), "Difficulty.Graph"), "Lines"); };
        const auto shown = [&] { return ui_node::Require<SpriteVisualComponent>(lines()).Style().normalImage; };
        Check(shown() && lines().GetComponent<RectangleBatchVisual>() == nullptr && f.visuals.LiveLeases() == closed + 1,
              "The graph is one image and no rectangle.");
        const auto bounds = lines().BoundsInCanvas();
        const auto same = [](const float value, const float other) { return std::abs(value - other) < .001F; };
        Check(same(bounds.x, std::round(bounds.x)) && same(bounds.y, std::round(bounds.y)), "The image starts at a pixel of the window.");
        Check(same(bounds.width, static_cast<float>(f.renderer.pixels[0])) && same(bounds.height, static_cast<float>(f.renderer.pixels[1])),
              "Each pixel of the image is a pixel of the window.");

        // What leaves the graph as it is leaves its image.
        const auto unchanged = [&](const char *const what, const auto &change) {
            const auto image = shown();
            const auto drawn = f.renderer.drawn;
            change();
            f.Frame();
            Check(f.renderer.drawn == drawn && shown().value == image.value, what);
        };
        unchanged("Frames draw it no more.", [&] { f.Frame(); });
        unchanged("Clicking the chosen row keeps it.", [&] {
            const auto rows = RowsIn(f.Root());
            f.ClickRow(static_cast<std::size_t>(std::ranges::find_if(rows, &ShownRow::chosen) - rows.begin()));
        });
        unchanged("A look at the parameters keeps it.", [&] {
            f.Pick("Difficulty.Tabs", 1);
            f.Pick("Difficulty.Tabs", 0);
        });
        unchanged("The same texts and window keep it.", [&] { f.panel->RefreshTexts(); });
        // What changes the graph draws it again, in one image as before.
        const auto changed = [&](const char *const what, const auto &change) {
            const auto image = shown();
            change();
            f.Until(what, [&] { return f.details.Graph() != nullptr; });
            Check(shown().value != image.value && f.visuals.LiveLeases() == closed + 1, what);
        };
        changed("Another way of playing has its own.", [&] { f.ClickRow(RowsIn(f.Root()).size() - 1); });
        changed("A smaller window has its own.", [&] {
            f.canvas->SetFixedLogicalSize({800, 720});
            f.panel->Layout();
        });
        // While the parameters are shown nothing is drawn for the graph; it is there when it is shown.
        f.Pick("Difficulty.Tabs", 1);
        const auto before = f.renderer.drawn;
        f.ClickRow(0);
        f.Until("The hidden graph comes.", [&] { return f.details.Graph() != nullptr; });
        Check(f.renderer.drawn == before, "A hidden graph draws no image.");
        f.Pick("Difficulty.Tabs", 0);
        Check(f.renderer.drawn == before + 1 && TextOf(Need(f.Root(), "Style")) == RowsIn(f.Root())[0].name,
              "Showing the graph draws the chosen one.");

        // Closing lets it go; opening again draws it.
        f.panel->Dismiss();
        Check(f.visuals.LiveLeases() == closed && Find(f.Root(), "Lines") == nullptr, "The closed panel has no image.");
        f.panel->Open({});
        f.Frame();
        Check(f.visuals.LiveLeases() == closed + 1, "The open panel has one again.");

        // Every row, goal and choice, again and again.
        std::size_t most = 0;
        for (std::size_t turn = 0; turn < 40; ++turn)
        {
            for (std::size_t row = 0; row < RowsIn(f.Root()).size(); ++row)
            {
                f.ClickRow(row);
                most = std::max(most, f.visuals.LiveLeases());
            }
            f.Click("Difficulty.Goal." + std::string(DifficultyGoalChoices[turn % DifficultyGoalChoices.size()].name));
            f.Pick("Difficulty.Tool", turn % 2);
            f.Click("Difficulty.MonoBuzz");
            f.Until("The graph of the turn comes.", [&] { return f.details.Graph() != nullptr; });
            most = std::max(most, f.visuals.LiveLeases());
            if (turn % 4 != 0)
                continue;
            f.panel->Dismiss();
            Check(f.visuals.LiveLeases() == closed, "Closing in the middle leaves nothing.");
            f.panel->Open({});
            f.Frame();
        }
        Check(most == closed + 1, "There is never a second image.");
        std::cout << "Difficulty graph image: " << f.renderer.drawn << " drawn over 40 turns of every choice, at most one alive.\n";

        // Without room for an image the rectangles are drawn themselves.
        f.panel->Dismiss();
        f.renderer.full = true;
        f.panel->Open({});
        f.Frame(); // Asks for the easiest way's graph in place of the last one's.
        f.Until("The graph comes without an image.", [&] { return f.details.Graph() != nullptr; });
        Check(RectanglesIn(Need(f.Root(), "Difficulty.Graph")) > 100 && f.visuals.LiveLeases() == closed,
              "A graph without an image draws its rectangles.");
        f.panel.reset();
        Check(f.visuals.LiveLeases() == 0, "The panel's end lets every image go.");
    }

    // A chart of tens of thousands of notes draws one rectangle a pixel for each line.
    void TestLongGraph()
    {
        Fixture f;
        Visual2DNode &body = f.canvas->CreateNode(Anchor::BottomLeft, "Body");
        body.SetSize({952, 480});
        DifficultyGraphView view(*f.theme, *f.canvas, body, nullptr);
        view.RefreshTexts(f.texts);
        view.Layout({440, 108, 512, 372}, 0.5F);
        DifficultyGraph graph;
        for (int hit = 0; hit < 30'000; ++hit)
            graph.hits.push_back({RhythmTime{hit * 80'000LL}, 50.0 + hit % 97, 40.0 + hit % 61, 90.0 + hit % 113});
        const auto began = std::chrono::steady_clock::now();
        view.Show(L"원핸드", &graph, f.details.Rules(), DifficultyScale::Level);
        const auto took = std::chrono::steady_clock::now() - began;
        auto &area = Need(f.Root(), "Difficulty.Graph");
        const auto rectangles = RectanglesIn(area);
        Check(rectangles > 2000 && rectangles < 3 * 512 * 2 + 20, "The lines take a rectangle a pixel however many notes there are.");
        const auto plotTop = area.NodeSize().height;
        std::vector<DrawPacket> packets;
        Need(area, "Lines").GetComponent<RectangleBatchVisual>()->AppendDrawPackets(packets);
        for (const auto &rectangle : *std::get<RectangleBatchPacket>(packets.front().content).rectangles)
        {
            const auto &bounds = rectangle.bounds;
            Check(bounds.x >= 0 && bounds.x + bounds.width <= 512.01F, "Every line stays between the area's sides.");
            Check(bounds.y >= 0 && bounds.y + bounds.height <= plotTop, "Every line stays between its top and bottom.");
        }
        Check(VisibleNamed(area, "Time") <= 6 && VisibleNamed(area, "Value") <= 6, "The axes keep to a few numbers.");
        // One hit, before the song's start: the axis still has a length.
        const DifficultyGraph single{{{RhythmTime{-500'000}, 0, 0, 0}}};
        view.Show(L"원핸드", &single, f.details.Rules(), DifficultyScale::Stars);
        Check(VisibleNamed(area, "Time") >= 1 && VisibleNamed(area, "Value") >= 2, "A chart of one note has axes too.");
        view.Show(L"원핸드", nullptr, f.details.Rules(), DifficultyScale::Stars);
        Check(VisibleNamed(area, "Time") == 0 && RectanglesIn(area) == 1, "Without a graph the numbers go.");
        std::cout << "Difficulty graph of 30000 notes: " << rectangles << " rectangles in "
                  << std::chrono::duration<double, std::milli>(took).count() << " ms.\n";
    }

    // The footer's button and what the open panel keeps from song select.
    void TestInSongSelect()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize window{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/difficulty-panel-unused.ini", assets);
        SkinSetSelection skin{assets};
        const UiFonts fonts{assets};
        const auto theme = std::make_unique<const UiTheme>(fonts);
        const ScopedTestFolder folder(std::filesystem::absolute("build/difficulty-panel-tests"), L"view");
        SongSelectionState state;
        EditCatalog(state, [&](auto &catalog) {
            for (const std::size_t notes : {std::size_t{48}, std::size_t{0}})
            {
                SongCatalogEntry song;
                song.metadataPath = std::format("{}.ymm", notes);
                song.music.names = {std::format("Song {}", catalog.songs.size())};
                song.patterns.push_back(WriteChart(folder.Path() / std::format("{}.ymp", notes), notes));
                catalog.songs.push_back(std::move(song));
            }
        });
        ChartDifficulties source(std::nullopt, DifficultyRules{});
        SongDifficulties difficulties(source, state);
        difficulties.Enter({});
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals, state, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts, options, skin, *theme,
            folder.Path() / "records.sqlite3");
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, window});
        auto &root = visuals.FindCanvas(1)->Root();
        InputState idle;
        const auto press = [&](const std::string_view name) {
            // The button in the middle of its place, pressed and let go like a pointer does.
            const auto bounds = Need(root, name).BoundsInCanvas();
            const Point middle{bounds.x + bounds.width / 2, bounds.y + bounds.height / 2};
            InputState input;
            for (const bool down : {true, false})
            {
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Mouse(input, middle, 0);
                InputStateTestAccess::Button(input, down);
                if (auto asked = view.Update(input, 0))
                    return asked;
            }
            return view.Update(InputState{}, 0);
        };
        const auto frame = [&](const InputState &input) {
            static_cast<void>(difficulties.Update({}, 1.0 / 60, true));
            view.FollowDifficulty(difficulties.Details());
            return view.Update(input, 1.0 / 60);
        };
        Check(Need(root, "Difficulty.Open").IsEnabled(), "A playable chart has the button.");
        Check(Asks<SongSelectCommand::ShowDifficulty>(press("Difficulty.Open")), "The footer's button asks for the difficulty.");
        view.OpenDifficulty(difficulties);
        Check(Need(root, "Difficulty.Overlay").IsVisible(), "The panel opens.");
        InputState down;
        InputStateTestAccess::Key(down, VK_RIGHT, true);
        Check(!frame(down) && state.FocusedPosition() == 0, "The open panel keeps the song list still.");
        const auto deadline = std::chrono::steady_clock::now() + Patience;
        while (difficulties.Details().Graph() == nullptr)
        {
            Check(std::chrono::steady_clock::now() < deadline, "The selected chart's graph comes.");
            static_cast<void>(frame(idle));
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        static_cast<void>(frame(idle));
        const auto open = visuals.LiveLeases();
        Check(Find(root, "Lines") != nullptr, "The graph is shown.");
        Check(ChosenIn(root).values[2] == display_text::Difficulty(state.SelectedPattern()->calculatedDifficulty),
              "The panel's easiest value is the list's.");
        InputState escape;
        InputStateTestAccess::Key(escape, VK_ESCAPE, true);
        Check(!frame(escape) && !Need(root, "Difficulty.Overlay").IsVisible(), "Escape closes the panel and stays in song select.");
        static_cast<void>(frame(idle));
        Check(difficulties.Details().Table() == nullptr, "Closing the panel lets its values go.");
        Check(visuals.LiveLeases() == open - 1, "And its graph's image.");

        // Leaving song select with the panel open.
        view.OpenDifficulty(difficulties);
        Check(visuals.LiveLeases() == open, "The panel opened again has its image.");
        view.SetVisible(false);
        Check(visuals.LiveLeases() == open - 1, "Leaving song select lets it go.");
        difficulties.Leave();
        Check(!Need(root, "Difficulty.Overlay").IsVisible() && difficulties.Details().Table() == nullptr, "Leaving closes it.");
        view.SetVisible(true);
        difficulties.Enter({});

        state.SelectVisibleSong(1 - state.FocusedPosition());
        view.RefreshCatalogPresentation();
        Check(!Need(root, "Difficulty.Open").IsEnabled(), "A chart without notes has nothing to show.");
        Check(!press("Difficulty.Open"), "The button then takes no press.");
        view.OpenDifficulty(difficulties);
        Check(!Need(root, "Difficulty.Overlay").IsVisible(), "Nor does the panel open.");
        difficulties.Leave();
        view.Shutdown();
    }
} // namespace

void TestDifficultyPanel()
{
    TestStyleNames();
    TestPanel();
    TestPanelRates();
    TestFastClicks();
    TestGraphImage();
    TestLongGraph();
    TestInSongSelect();
    std::cout << "Difficulty panel: empty, measured, choices, graph, parameters and song select passed.\n";
}
