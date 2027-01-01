#include <Windows.h>
#include "MusicSelectTestInput.h"
#include "OptionsTestPoints.h"
#include "Presentation/UiKit.h"
#include "Presentation/UiModal.h"
#include "App/AssetPaths.h"
#include "Utility/SharedFile.h"
#include "App/GameDataPaths.h"
#include "TestAssets.h"
#include "CanvasQueries.h"
#include "DrawPacketQueries.h"
#include "ScopedTestFolder.h"
#include "Catalog/ChartHash.h"
#include "SongSearchInputTests.h"
#include "GameScene/MusicSelectScene/Submodules/OsuImport.h"
#include "GameScene/MusicSelectScene/Submodules/JudgementWindowHint.h"
#include "GameScene/MusicSelectScene/Submodules/DifficultyHint.h"
#include "GameScene/MusicSelectScene/Submodules/OsuImportAlert.h"
#include "GameScene/MusicSelectScene/Submodules/MusicSelectView.h"
#include "GameScene/MusicSelectScene/Submodules/RecordPerfectLamp.h"
#include "GameScene/MusicSelectScene/Submodules/SongSelectLayout.h"
#include "GameScene/MusicSelectScene/Submodules/SongCatalogLoader.h"
#include "GameScene/MusicSelectScene/Submodules/PendingLaunch.h"
#include "GameScene/MusicSelectScene/Submodules/RecordLaunch.h"
#include "GameFlow/OsuListReader.h"
#include "GameFlow/PlayResultSlot.h"
#include "GameFlow/PlaySessionLoader.h"
#include "GameFlow/SongLibrary.h"
#include "Judgement/AccuracyRange.h"
#include "Mode/PlayGameModeFactory.h"
#include "Taiko/Results/TaikoPlayResult.h"
#include "Taiko/TaikoModeOptions.h"
#include "Presentation/AccuracyText.h"
#include "Presentation/BackgroundLayout.h"
#include "Presentation/RankName.h"
#include "Presentation/ScoreText.h"
#include "Presentation/NodeParts.h"
#include "Presentation/PerformanceBand.h"
#include "Presentation/ToastStack.h"
#include "Presentation/UiAlert.h"
#include "Presentation/UiColors.h"
#include "Presentation/VolumeOverlay.h"
#include "Presentation/UiFonts.h"
#include "../SongSelectionEdits.h"
#include "../CommandChecks.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <span>
#include <fstream>
#include <iostream>
#include <memory>
#include <thread>
#include <atomic>
#include <string>
#include <variant>
#include <winsqlite/winsqlite3.h>
#pragma comment(lib, "winsqlite3.lib")
#include "../TestFailureReporting.h"
#include "../RecordStoreResults.h"
#include "Records/LocalOffsetStore.h"
using namespace PhantomCore;

void TestDifficultyPanel();
void TestPlayOptionsPanel();
void TestStillPointer();

namespace
{

    void Check(bool value, const char *message)
    {
        if (!value)
            throw std::runtime_error(message);
    }
    class Renderer final : public Visual2DRenderSystem
    {
      public:
        std::vector<std::filesystem::path> loaded;
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &path, ImageFit) override
        {
            if (path.filename() == "preview-cpu-fail.jpg" || path.filename() == "preview-gpu-fail.jpg")
            {
                loaded.push_back(path);
                return std::string("Cannot load image");
            }
            const auto id = ++id_;
            if (path.filename().wstring().starts_with(L"preview-"))
            {
                loaded.push_back(path);
                imageSizes_[id] = path.filename() == "preview-portrait.jpg" ? Size{900, 1600} : Size{1600, 900};
            }
            return ImageHandle{id};
        }
        std::optional<Size> GetImageSize(ImageHandle image) const noexcept override
        {
            const auto found = imageSizes_.find(image.value);
            return found == imageSizes_.end() ? Size{96, 96} : found->second;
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
        std::uint64_t id_{};
        std::map<std::uint64_t, Size> imageSizes_;
    };
    std::size_t Cards(const Visual2DNode &node)
    {
        std::size_t count = node.Name().starts_with("Song.") ? 1 : 0;
        for (const auto &child : node.Children())
            count += Cards(*child);
        return count;
    }
    bool HasCard(const Visual2DNode &node, std::size_t index)
    {
        if (node.Name() == "Song." + std::to_string(index))
            return true;
        for (const auto &child : node.Children())
            if (HasCard(*child, index))
                return true;
        return false;
    }
    Visual2DNode *Find(Visual2DNode &node, std::string_view name)
    {
        if (node.Name() == name)
            return &node;
        for (const auto &child : node.Children())
            if (auto *found = Find(*child, name))
                return found;
        return nullptr;
    }
    void Click(Visual2DCanvas &canvas, Point position)
    {
        Visual2DInputRouter router;
        PointerInput pointer{};
        pointer.available = true;
        pointer.position = position;
        pointer.leftButtonDown = pointer.leftButtonPressed = true;
        router.Process(canvas, pointer);
        pointer.leftButtonDown = pointer.leftButtonPressed = false;
        pointer.leftButtonReleased = true;
        router.Process(canvas, pointer);
    }
    // Tab index of the tab group named group (a filter's choice row), or null when the group is missing.
    Visual2DNode *FindTab(Visual2DCanvas &canvas, std::string_view group, const std::size_t index)
    {
        auto *node = Find(canvas.Root(), group);
        return node ? ui_kit::TabsOf(*node).TabNode(index) : nullptr;
    }
    void Click(Visual2DCanvas &canvas, const Visual2DNode &node)
    {
        const auto bounds = node.BoundsInCanvas();
        Click(canvas, Point{bounds.x + bounds.width * .5F, bounds.y + bounds.height * .5F});
    }
    void TestBaseBpmSortView()
    {
        for (const auto purpose : {SongSelectPurpose::Gameplay, SongSelectPurpose::Editor})
        {
            Renderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280, 720});
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1280, 720}};
            TextCatalog texts("Client/Texts/Languages");
            const BuiltInAssets assets = InstallTestAssets();
            OptionSettings options("build/bpm-sort-unused.ini", assets);
            SongSelectionState state;
            for (const auto bpm : {200.0, 80.0, 80.0})
            {
                SongCatalogEntry song;
                song.music.names = {bpm == 200 ? "Fast" : "Slow"};
                song.patterns.resize(1);
                song.patterns[0].pattern.baseBpm = bpm;
                EditCatalog(state, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
            }
            state.RebuildVisibleSongs();
            if (purpose == SongSelectPurpose::Editor) state.SetSort(SongSelectionState::SortMode::BaseBpm);
            // The view is about 10 KB. Every test keeps it on the heap: with it on the stack a function
            // sits close to the 16 KB frame the analyser allows (C6262).
            SkinSetSelection skinSelection{assets};
            const UiFonts fonts{assets};
            const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            const UiTheme &theme = *themeOwner;
            const auto viewOwner = std::make_unique<MusicSelectView>(visuals, state, CreateSongSelectRole(purpose)->Features(), texts, options, skinSelection, theme,
                PlayRecordDatabasePath(assets.ExecutableDirectory()));
            auto &view = *viewOwner;
            view.Initialize({meshes, textRendering, renderer, audio, windowSize});
            auto *canvas = visuals.FindCanvas(1);
            if (!canvas) throw std::runtime_error("BPM sort Canvas missing.");
            auto *sort = Find(canvas->Root(), "SortSelector");
            if (!sort) throw std::runtime_error("BPM sort selector missing.");
            auto *behavior = sort->GetComponent<DropdownComponent>();
            if (!behavior) throw std::runtime_error("BPM sort behavior missing.");
            auto &combo = *behavior;
            Check(combo.Items().size() == 4 && combo.Items()[3] == L"Base BPM",
                  "The Korean sort menu exposes Base BPM alongside existing modes.");
            Check(combo.SelectedIndex() == static_cast<std::size_t>(state.Sort()),
                  "A newly initialized view reflects its retained sort mode.");
            Click(*canvas, *sort);
            Check(combo.IsOpen(), "The actual sort menu must open.");
            const auto bounds = sort->BoundsInCanvas();
            // The list hangs under the box: 4px of padding, then 34px rows.
            Click(*canvas, Point{bounds.x + bounds.width / 2, bounds.y - 4.0F - 34.0F * 3.5F});
            InputState input;
            Check(!view.Update(input, 0) &&
                  state.Sort() == SongSelectionState::SortMode::BaseBpm &&
                  state.VisibleSongs() == std::vector<std::size_t>{1, 2, 0},
                  "Clicking Base BPM must reorder real cards and retain the focused song.");
            Check(state.FocusedPosition() == 2 && HasCard(canvas->Root(), 2),
                  "Clicking Base BPM must reorder real cards and retain the focused song.");
            texts.SetLanguage(Language::English);
            static_cast<void>(view.Update(input, 0));
            Check(combo.Items()[3] == L"Base BPM" && combo.SelectedIndex() == 3,
                  "Language changes must retain the selected BPM mode.");
            state.SetSearchText(L"slow");
            view.RebuildVisibleSongs();
            Check(state.VisibleSongs() == std::vector<std::size_t>{1, 2} && combo.SelectedIndex() == 3,
                  "Search results must keep BPM ordering and stable ties.");
            view.Shutdown();
            Check(visuals.CanvasCount() == 0, "BPM sort test releases its Canvas.");
        }
    }
    TextVisualComponent &TextOf(Visual2DNode &label)
    {
        auto *text = label.GetComponent<TextVisualComponent>();
        if (text == nullptr)
            throw std::runtime_error("The label must have its text.");
        return *text;
    }
    // What the renderer does after drawing a label: publish the width it measured (TextMeasurement).
    void PublishTextWidth(Visual2DNode &label, const float width)
    {
        std::vector<DrawPacket> packets;
        TextOf(label).AppendDrawPackets(packets);
        for (const auto &packet : packets)
            if (const auto *text = std::get_if<TextPacket>(&packet.content); text != nullptr && text->measurement)
                text->measurement->size = Size{width, 20.0F};
    }
    Visual2DNode &Need(Visual2DNode *node, const char *message)
    {
        if (node == nullptr)
            throw std::runtime_error(message);
        return *node;
    }
    // The label of the hint that shows (the engine tooltip's plate exists only while it shows).
    const TextVisualComponent *ShownTooltip(Visual2DNode &node)
    {
        if (node.Name() == "Tooltip" && node.IsVisible())
            if (auto *label = Find(node, "Tooltip.Label"))
                return label->GetComponent<TextVisualComponent>();
        for (const auto &child : node.Children())
            if (const auto *shown = ShownTooltip(*child))
                return shown;
        return nullptr;
    }
    // The texts of the shown hint's colour bands, top down; empty while no hint with bands shows.
    std::vector<std::wstring> ShownBands(Visual2DNode &node)
    {
        std::vector<std::wstring> texts;
        if (node.Name() == "Tooltip" && node.IsVisible())
        {
            for (const auto &child : node.Children())
                if (const auto *text = child->Name() == "Tooltip.Band" ? Find(*child, "Text") : nullptr)
                    texts.emplace_back(text->GetComponent<TextVisualComponent>()->Text());
            return texts;
        }
        for (const auto &child : node.Children())
            if (auto shown = ShownBands(*child); !shown.empty())
                return shown;
        return texts;
    }
    // The JudgeLevel tooltip's band texts: the judgement's half windows at a level, MAX to BAD.
    std::vector<std::wstring> Windows(std::initializer_list<std::wstring_view> milliseconds)
    {
        std::vector<std::wstring> texts;
        for (const auto value : milliseconds)
            texts.push_back(L"\u00B1" + std::wstring(value) + L" ms");
        return texts;
    }
    // The bands' texts of a JudgeLevel hint, without the panel.
    std::vector<std::wstring> HintTexts(const JudgeLevel level)
    {
        std::vector<std::wstring> texts;
        for (const auto &band : song_select::JudgementWindowHint(level, L" ms").bands)
            texts.push_back(band.text);
        return texts;
    }
    // A rank's letters come from the text table; its identifier (the skin image Rank.<id>) does not.
    void TestRankText()
    {
        TextCatalog texts("Client/Texts/Languages");
        Check(RankId(AccuracyScore::FromUnits(AccuracyScore::MaximumUnits)) == "Y" &&
                  RankText(AccuracyScore::FromUnits(AccuracyScore::MaximumUnits), texts) == L"Y",
              "100% is rank Y.");
        Check(RankId(AccuracyScore::FromUnits(98'000'000)) == "SS" &&
              RankText(AccuracyScore::FromUnits(97'999'999), texts) == L"S",
              "98% is SS, just under it S.");
        Check(RankId(AccuracyScore{}) == "F" && RankText(AccuracyScore{}, texts) == L"F", "Under 70% is F.");
    }
    // The JudgeLevel tooltip: half windows at the level boundaries and a two-decimal level, in grade order and
    // colour, with white text only on the dark BAD fill.
    void TestJudgementWindowHint()
    {
        Check(HintTexts(JudgeLevel{50}) == Windows({L"4.5", L"9.5", L"23.5", L"54.5", L"90"}),
              "JudgeLevel 50 shows the Rules.md table.");
        Check(HintTexts(JudgeLevel{100}) == Windows({L"2.25", L"4.75", L"11.75", L"27.25", L"45"}),
              "JudgeLevel 100 halves every window.");
        Check(HintTexts(JudgeLevel{99.99}) == Windows({L"2.25", L"4.75", L"11.75", L"27.25", L"45.01"}),
              "JudgeLevel 99.99 rounds each window to the microsecond, then to two decimals.");
        Check(HintTexts(JudgeLevel{1}) == Windows({L"225", L"475", L"1175", L"2725", L"4500"}),
              "JudgeLevel 1 widens every window fiftyfold.");
        Check(HintTexts(JudgeLevel{1.01}) == Windows({L"222.77", L"470.3", L"1163.37", L"2698.02", L"4455.45"}),
              "JudgeLevel 1.01 keeps two decimals and drops trailing zeros.");
        Check(HintTexts(JudgeLevel{33.33}) == Windows({L"6.75", L"14.25", L"35.25", L"81.76", L"135.01"}),
              "A two-decimal JudgeLevel scales by 50 / JudgeLevel.");
        // 140625 µs is an exact half of a hundredth: it rounds up, not to even.
        Check(HintTexts(JudgeLevel{32}) == Windows({L"7.03", L"14.84", L"36.72", L"85.16", L"140.63"}),
              "Hundredths round half up (140.625 ms is 140.63).");
        // The same windows as the judgement itself at that level.
        const AccuracyRange range("Check", JudgeLevel{33.33});
        Check(song_select::HalfWindowText(range.HalfWindow(JudgementGrade::Bad), L" ms") == L"\u00B1135.01 ms",
              "The hint's BAD window is the judgement's.");
        const auto hint = song_select::JudgementWindowHint(JudgeLevel{50}, L" ms");
        bool coloured = hint.bands.size() == AccuracyRange::BandCount && hint.label.empty();
        for (std::size_t index = 0; coloured && index < hint.bands.size(); ++index)
        {
            const auto grade = static_cast<JudgementGrade>(index);
            const auto fill = hint.bands[index].fill, expected = LaneKeyBeam::GradeColor(grade);
            const bool sameRedGreen = fill.red == expected.red && fill.green == expected.green;
            const bool sameFill = sameRedGreen && fill.blue == expected.blue;
            const auto text = hint.bands[index].textColor.value_or(PhantomCore::Color{0, 0, 0, 0});
            const auto ink = grade == JudgementGrade::Bad ? ui_colors::White : ui_colors::theme::Ink;
            const bool named = hint.bands[index].textColor.has_value() && text.red == ink.red;
            const bool sameInk = named && text.green == ink.green && text.blue == ink.blue;
            coloured = sameFill && sameInk;
        }
        Check(coloured, "Bands go MAX to BAD in the grade colours, each naming dark ink or, on BAD, white text.");
    }
    // The shown row of an open popup list whose text is text.
    Visual2DNode *FindRow(Visual2DNode &node, std::wstring_view text)
    {
        if (node.Name() == "PopupList.Row" && node.IsVisible())
            if (auto *label = Find(node, "Label"); label && label->GetComponent<TextVisualComponent>()->Text() == text)
                return &node;
        for (const auto &child : node.Children())
            if (auto *row = FindRow(*child, text))
                return row;
        return nullptr;
    }
    Point Centre(const Visual2DNode &node)
    {
        const auto bounds = node.BoundsInCanvas();
        return {bounds.x + bounds.width * .5F, bounds.y + bounds.height * .5F};
    }
    void Drag(MusicSelectView &view, InputState &input, Point from, Point to)
    {
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Mouse(input, from, 0);
        InputStateTestAccess::Button(input, true);
        static_cast<void>(view.Update(input, 0));
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Mouse(input, to, 0);
        static_cast<void>(view.Update(input, 0));
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Mouse(input, to, 0);
        InputStateTestAccess::Button(input, false);
        static_cast<void>(view.Update(input, 0));
    }
    // Each frame reports the pointer again: BeginUpdate forgets that it is inside the window.
    void Rest(MusicSelectView &view, InputState &input, Point at)
    {
        for (int frame = 0; frame < 2; ++frame)
        {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Mouse(input, at, 0);
            static_cast<void>(view.Update(input, .3));
        }
    }
    void Wheel(MusicSelectView &view, InputState &input, Point at, float turn)
    {
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Mouse(input, at, turn);
        static_cast<void>(view.Update(input, 0));
    }
    void ToggleOptions(MusicSelectView &view)
    {
        InputState keys;
        InputStateTestAccess::Key(keys, VK_LCONTROL, true);
        InputStateTestAccess::Key(keys, 'O', true);
        static_cast<void>(view.Update(keys, .2));
        InputStateTestAccess::Begin(keys);
        InputStateTestAccess::Key(keys, 'O', false);
        static_cast<void>(view.Update(keys, .2));
    }
    // A volume slider in song select's options drawer saves what the player let go at: a drag whose last move and
    // release come in one Update (one mouse report carries both; the drawer hears both actions, the release saves), a
    // click, and many such drags in a row. The saved volume goes back to 100% at the end.
    void TestOptionsSliderSaves(MusicSelectView &view, Visual2DCanvas &canvas, OptionSettings &options)
    {
        ToggleOptions(view);
        InputState input;
        static_cast<void>(view.Update(input, .5));
        auto &track = Need(Find(canvas.Root(), "Options.Volume.Music"), "The music volume slider must exist.");
        options_test::Reveal(canvas, Need(Find(canvas.Root(), "Options.Viewport"), "The options body must exist."),
                             track);
        const auto frame = [&](const Point at, const std::optional<bool> button) {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Mouse(input, at, 0);
            if (button)
                InputStateTestAccess::Button(input, *button);
            static_cast<void>(view.Update(input, 0));
        };
        const auto music = [&] { return options.Values().volumes.music; };
        // The release saved what the track shows, within a value of the aimed share of the track's own maximum (a
        // point on the track lands within one Canvas unit, under 1.5% of a 0..300 track).
        const float maximum = ui_kit::SliderOf(track).Range().maximum;
        const auto saved = [&](const float ratio) {
            const int shown = static_cast<int>(std::lround(ui_kit::SliderOf(track).Value()));
            return music() == shown && std::abs(static_cast<float>(shown) - ratio * maximum) <= 2.5F;
        };
        Check(music() == 100, "The music volume starts at 100%.");
        frame(options_test::SliderPoint(track, .25F), std::nullopt);
        frame(options_test::SliderPoint(track, .25F), true);
        Check(ui_kit::SliderOf(track).IsDragging(), "The press on the music track starts a drag.");
        frame(options_test::SliderPoint(track, .5F), false);
        Check(saved(.5F), "A drag released in the Update of its last move saves where it was let go.");
        frame(options_test::SliderPoint(track, .25F), true);
        frame(options_test::SliderPoint(track, .25F), false);
        Check(saved(.25F), "A click on the track saves its value.");
        // Short stress: drags that end with a move and a release in one Update, each one saved.
        for (int drag = 0; drag < 200; ++drag)
        {
            const float ratio = drag % 2 == 0 ? .75F : .1F;
            frame(options_test::SliderPoint(track, .5F), true);
            frame(options_test::SliderPoint(track, ratio), false);
            Check(saved(ratio), "Every drag of a quick series saves its value.");
        }
        auto restored = options.Values();
        restored.volumes.music = 100;
        Check(!options.Save(restored), "The test puts the music volume back.");
        ToggleOptions(view);
    }
    // The list scrolls through the engine scroll view (the one owner of its position) from a list at its top:
    // the wheel over a card, a drawer that owns the wheel, a bar drag that leaves the list, a list that shrinks
    // until it fits and grows again, and many quick turns. It ends at the top again.
    void TestSongListScrolling(MusicSelectView &view, Visual2DCanvas &canvas, InputState &input, Visual2DNode &thumb)
    {
        auto &content = Need(Find(canvas.Root(), "SongContent"), "The song list must have its content.");
        auto &bar = Need(thumb.Parent(), "The thumb must sit in its bar.");
        const auto barShown = [&] { return bar.GetComponent<ScrollbarComponent>()->IsShown(); };
        const float top = content.Bounds().y;
        const Point onCard = Centre(Need(Find(canvas.Root(), "Song.1"), "The second card must exist."));
        auto &focusedCard = Need(Find(canvas.Root(), "Song.0"), "The focused card must exist.");
        const std::wstring focusedTitle(
            Need(Find(focusedCard, "Title"), "The focused card must have a title.").GetComponent<TextVisualComponent>()->Text());
        Wheel(view, input, onCard, -1);
        Check(content.Bounds().y - top == 64.0F, "A wheel turn over a card scrolls the list one song pitch.");
        Wheel(view, input, onCard, 1);
        Check(content.Bounds().y == top, "A turn back returns the list to its top.");

        ToggleOptions(view);
        Check(Need(Find(canvas.Root(), "Options.Panel"), "Options panel missing.").IsVisible(), "Ctrl+O opens the options.");
        // osu!lazer: the wheel beside the open drawer scrolls the list; over the drawer it is the drawer's.
        Wheel(view, input, onCard, -1);
        Check(content.Bounds().y - top == 64.0F, "The wheel beside the open options drawer scrolls the list.");
        Wheel(view, input, onCard, 1);
        auto &drawerView = Need(Find(canvas.Root(), "Options.Viewport"), "The drawer must have its body.");
        const auto drawerOffset = [&] { return drawerView.GetComponent<ScrollViewComponent>()->Offset(); };
        const float body = drawerOffset();
        Wheel(view, input, Centre(drawerView), -1);
        static_cast<void>(view.Update(InputState{}, .2));
        Check(content.Bounds().y == top && drawerOffset() - body == drawerView.GetComponent<ScrollViewComponent>()->WheelStep(),
              "The wheel over the drawer scrolls the drawer one step and not the list.");
        Wheel(view, input, Centre(drawerView), 1);
        Check(Need(Find(canvas.Root(), "Options.ScreenDim"), "The dim must exist.").IsEnabled(), "The wheel closes nothing.");
        ToggleOptions(view);

        // A press on the bar, a move far left of the list and down, a release there: the list follows the whole drag
        // and the bar lets go at the release.
        const Point start = Centre(thumb), away{start.x - 500.0F, start.y - 300.0F};
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Mouse(input, start, 0);
        InputStateTestAccess::Button(input, true);
        static_cast<void>(view.Update(input, 0));
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Mouse(input, away, 0);
        static_cast<void>(view.Update(input, 0));
        Check(!HasCard(canvas.Root(), 0) && bar.GetComponent<ScrollbarComponent>()->IsDragging(),
              "A bar drag that leaves the list keeps scrolling it.");
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Mouse(input, away, 0);
        InputStateTestAccess::Button(input, false);
        static_cast<void>(view.Update(input, 0));
        const float released = content.Bounds().y;
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Mouse(input, start, 0);
        static_cast<void>(view.Update(input, 0));
        Check(content.Bounds().y == released && !bar.GetComponent<ScrollbarComponent>()->IsDragging(),
              "After the release outside the list the bar no longer follows the pointer.");

        // A search for the focused song's title leaves it alone: the list fits, returns to its top and hides the bar;
        // clearing the search brings the songs and the bar back with the focus kept.
        auto &search = Need(Find(canvas.Root(), "SearchInput"), "The search field must exist.");
        search.GetComponent<TextFieldComponent>()->SetText(focusedTitle);
        static_cast<void>(view.Update(input, 0));
        canvas.Update(0.0);
        Check(!barShown() && content.Bounds().y == top, "A list that fits shows no bar and stands at its top.");
        search.GetComponent<TextFieldComponent>()->SetText(L"");
        static_cast<void>(view.Update(input, 0));
        canvas.Update(0.0);
        Check(HasCard(canvas.Root(), 0), "Clearing the search shows the first card again.");
        Check(barShown(), "A list that overflows again shows its bar.");

        // Short stress: many quick turns over the cards stay in range and keep only the cards near the view.
        const auto began = std::chrono::steady_clock::now();
        for (int turn = 0; turn < 2000; ++turn)
            Wheel(view, input, onCard, turn % 2 == 0 ? -3.0F : 1.0F);
        const auto milliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        std::cout << "Song list stress: 2,000 wheel turns " << milliseconds << " ms" << std::endl;
        Check(content.Children().size() <= 16, "Quick scrolling keeps only the cards near the view.");
        // Above the rail's top, inside the window.
        Drag(view, input, Centre(thumb), {Centre(thumb).x, 350.0F});
        Check(content.Bounds().y == top && HasCard(canvas.Root(), 0), "Dragging the bar up returns to the first card.");
    }
    // The sort drop-down through the screen: a click opens it, its keys and wheel stay with it, Escape closes it
    // without leaving the screen, a hidden screen closes it.
    void TestSortListThroughScreen()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/sort-list-unused.ini", assets);
        SongSelectionState state;
        for (int i = 0; i < 20; ++i)
        {
            SongCatalogEntry song;
            song.music.names = {"Song " + std::to_string(i)};
            song.patterns.resize(1);
            EditCatalog(state, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        }
        state.RebuildVisibleSongs();
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const auto viewOwner = std::make_unique<MusicSelectView>(
            visuals, state, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts, options, skinSelection,
            *themeOwner, PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (canvas == nullptr)
            throw std::runtime_error("Sort list Canvas missing.");
        InputState idle;
        static_cast<void>(view.Update(idle, 0));
        auto &sort = Need(Find(canvas->Root(), "SortSelector"), "The sort selector must exist.");
        auto &combo = ui_kit::DropdownOf(sort);
        const auto open = [&] {
            InputState input;
            InputStateTestAccess::Mouse(input, Centre(sort), 0);
            InputStateTestAccess::Button(input, true);
            static_cast<void>(view.Update(input, 0));
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Mouse(input, Centre(sort), 0);
            InputStateTestAccess::Button(input, false);
            static_cast<void>(view.Update(input, 0));
        };
        const auto key = [](InputState &input, const std::uint16_t virtualKey) {
            InputStateTestAccess::Text(input, TextInputEvent{TextInputEvent::EditKey{virtualKey, false, false, false}});
        };
        open();
        Check(combo.IsOpen(), "A click on the sort box opens its list through the screen.");
        const auto before = static_cast<std::size_t>(state.Sort());
        InputState keys;
        key(keys, VK_DOWN);
        key(keys, VK_RETURN);
        static_cast<void>(view.Update(keys, 0));
        Check(!combo.IsOpen() && combo.SelectedIndex() == before + 1 &&
                  static_cast<std::size_t>(state.Sort()) == before + 1,
              "Down and Enter in the open list choose the next sort mode in the same frame.");

        // The screen keeps updating behind an open list: a language change applies the texts at once, which gives the
        // sort box its items again (and so closes its list).
        open();
        Check(combo.IsOpen(), "The sort list is open again.");
        texts.SetLanguage(texts.CurrentLanguage() == Language::English ? Language::Korean : Language::English);
        static_cast<void>(view.Update(idle, 0));
        Check(!combo.IsOpen(), "A language change reaches the screen while a list is open.");

        open();
        InputState escape;
        key(escape, VK_ESCAPE);
        InputStateTestAccess::Key(escape, VK_ESCAPE, true);
        const auto command = view.Update(escape, 0);
        InputStateTestAccess::Key(escape, VK_ESCAPE, false);
        Check(!combo.IsOpen() && !command.has_value() && static_cast<std::size_t>(state.Sort()) == before + 1,
              "Escape closes the list, keeps the value and never reaches the screen behind.");

        open();
        const float songs = Need(Find(canvas->Root(), "SongContent"), "Song content missing.").Bounds().y;
        auto *list = combo.List();
        if (list == nullptr)
            throw std::runtime_error("The sort list must be open.");
        InputState wheel;
        InputStateTestAccess::Mouse(wheel, Centre(*list), -1);
        static_cast<void>(view.Update(wheel, 0));
        Check(combo.IsOpen() && Find(canvas->Root(), "SongContent")->Bounds().y == songs,
              "The wheel over an open list stays with the list.");
        view.SetVisible(false);
        Check(!combo.IsOpen(), "A hidden screen closes an open list.");
        view.SetVisible(true);
        view.Shutdown();
    }
    using options_test::CountNodes;

    // The Songs folder drop-down: names in the player's order, one folder's songs at a time or all, the choice saved for
    // this song select only, and a folder that is away named as such.
    void TestSongFolderList(const SongSelectPurpose purpose)
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        texts.SetLanguage(Language::English);
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/song-folders-unused.ini", assets);
        const auto features = CreateSongSelectRole(purpose)->Features();
        const auto otherScreen = purpose == SongSelectPurpose::Gameplay ? SongFolders::Screen::Editor : SongFolders::Screen::Gameplay;
        auto values = options.Values();
        Check(!values.songFolders.Add({L"연습", "E:/Practice"}, options.SongPlaces()) &&
                  !values.songFolders.Add({L"Backup", "F:/Backup"}, options.SongPlaces()) && !options.Save(values),
              "Three folders are saved.");
        SongSelectionState state;
        EditCatalog(state, [&](auto &catalog) {
            for (int i = 0; i < 6; ++i)
            {
                SongCatalogEntry song;
                song.music.names = {"Song " + std::to_string(i)};
                song.songsRoot = i % 2 == 0 ? options.SongsRoot() : std::filesystem::path("E:/Practice");
                song.patterns.resize(1);
                catalog.songs.push_back(std::move(song));
            }
            catalog.missingRoots = {std::filesystem::path("F:/Backup")};
        });
        state.RebuildVisibleSongs();
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const auto view = std::make_unique<MusicSelectView>(visuals, state, features, texts, options, skinSelection,
                                                            *themeOwner, PlayRecordDatabasePath(assets.ExecutableDirectory()));
        view->Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *const canvas = visuals.FindCanvas(1);
        if (canvas == nullptr)
            throw std::runtime_error("Song folder Canvas missing.");
        InputState idle;
        static_cast<void>(view->Update(idle, 0));
        auto &selector = Need(Find(canvas->Root(), "SongFolderSelector"), "The folder drop-down must exist.");
        auto &combo = ui_kit::DropdownOf(selector);
        Check(combo.Items() == std::vector<std::wstring>{L"All", L"Songs", L"연습", L"Backup (not found)"} && combo.SelectedIndex() == 0,
              "It lists every folder by name, and says which one is away.");
        const auto field = Need(Find(canvas->Root(), "SearchField"), "The search field must exist.").BoundsInCanvas();
        const auto box = selector.BoundsInCanvas();
        Check(box.x + box.width < field.x && box.y == field.y && box.height == field.height, "It stands before the search field, in its row.");
        const auto choose = [&](const int steps) {
            InputState input;
            InputStateTestAccess::Mouse(input, Centre(selector), 0);
            InputStateTestAccess::Button(input, true);
            static_cast<void>(view->Update(input, 0));
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Mouse(input, Centre(selector), 0);
            InputStateTestAccess::Button(input, false);
            static_cast<void>(view->Update(input, 0));
            Check(combo.IsOpen(), "A click opens the folders.");
            InputState keys;
            for (int step = 0; step < std::abs(steps); ++step)
                InputStateTestAccess::Text(keys, TextInputEvent{TextInputEvent::EditKey{
                    static_cast<std::uint16_t>(steps > 0 ? VK_DOWN : VK_UP), false, false, false}});
            InputStateTestAccess::Text(keys, TextInputEvent{TextInputEvent::EditKey{VK_RETURN, false, false, false}});
            static_cast<void>(view->Update(keys, 0));
        };
        // Item 0 is All, so a folder's place in the options is one less than its item's.
        constexpr std::size_t PracticeFolder = 1, BackupFolder = 2;
        choose(2);
        Check(state.SongFolder() == std::filesystem::path("E:/Practice").lexically_normal() && state.VisibleSongs().size() == 3 &&
                  combo.SelectedIndex() == 2,
              "The chosen folder's songs are listed in the same Update.");
        Check(options.Values().songFolders.Shown(features.folders) == PracticeFolder && !options.Values().songFolders.Shown(otherScreen),
              "The choice is saved for this song select, not for the other one.");
        choose(1);
        Check(state.VisibleSongs().empty() && state.FocusedSong() == nullptr, "A folder that is away lists nothing.");
        static_cast<void>(view->Update(idle, 0));

        // Renamed and removed in the options: the drop-down follows, and shows every folder when its own is gone.
        values = options.Values();
        Check(!values.songFolders.Replace(BackupFolder, {L"Old", "F:/Backup"}, options.SongPlaces()) && !options.Save(values), "The folder is renamed.");
        static_cast<void>(view->Update(idle, 0));
        Check(combo.Items().back() == L"Old (not found)" && combo.SelectedIndex() == 3, "The new name shows at once.");
        view->ShowImportFolder();
        Check(state.SongFolder() == options.SongsRoot() && combo.SelectedIndex() == 1, "An import shows the folder its songs go to.");
        choose(-1);
        Check(!state.SongFolder() && state.VisibleSongs().size() == 6, "All lists every folder's songs again.");
        view->ShowImportFolder();
        Check(!state.SongFolder(), "While all are shown an import changes nothing.");
        values = options.Values();
        values.songFolders.Remove(BackupFolder);
        Check(!options.Save(values), "The folder is removed.");
        static_cast<void>(view->Update(idle, 0));
        Check(combo.Items().size() == 3 && combo.SelectedIndex() == 0, "A removed folder leaves the drop-down.");

        // Back and forth many times: the box, its texts and the list stay the same number of nodes.
        const auto nodes = CountNodes(canvas->Root());
        for (int round = 0; round < 60; ++round)
        {
            choose(round % 3 == 2 ? -2 : 1);
            Check(state.VisibleSongs().size() == (combo.SelectedIndex() == 0 ? 6U : 3U), "Every choice lists its folder's songs.");
        }
        Check(CountNodes(canvas->Root()) == nodes, "Choosing folders leaves no node behind.");
        view->Shutdown();
    }

    // What a card shows: its place, every text below it and how many difficulties it lists.
    struct CardLook
    {
        Rect bounds;
        std::vector<std::wstring> texts;

        void Read(const Visual2DNode &node)
        {
            if (const auto *text = node.GetComponent<TextVisualComponent>())
                texts.emplace_back(text->Text());
            for (const auto &child : node.Children())
                Read(*child);
        }
        bool operator==(const CardLook &other) const
        {
            const auto values = [](const Rect &rect) { return std::array{rect.x, rect.y, rect.width, rect.height}; };
            return values(bounds) == values(other.bounds) && texts == other.texts;
        }
    };
    std::map<std::string, CardLook> CardLooks(const Visual2DNode &content)
    {
        std::map<std::string, CardLook> looks;
        for (const auto &card : content.Children())
        {
            CardLook look{card->Bounds(), {}};
            look.Read(*card);
            Check(looks.emplace(std::string{card->Name()}, std::move(look)).second, "A row has one card only.");
        }
        return looks;
    }
    std::map<std::string, NodeId> CardIds(const Visual2DNode &content)
    {
        std::map<std::string, NodeId> ids;
        for (const auto &card : content.Children())
            ids.emplace(card->Name(), card->Id());
        return ids;
    }
    // The list while it scrolls: cards still in view keep their nodes, and whatever the jumps were, the cards are the
    // ones a list made afresh at that place shows.
    void TestSongListKeepsCards(MusicSelectView &view, Visual2DCanvas &canvas, const std::size_t songs)
    {
        auto &content = Need(Find(canvas.Root(), "SongContent"), "The song list must have its content.");
        auto &viewport = Need(Find(canvas.Root(), "SongViewport"), "The song viewport must exist.");
        auto *const scroll = viewport.GetComponent<ScrollViewComponent>();
        if (scroll == nullptr)
            throw std::runtime_error("The song viewport must be a scroll view.");
        const Point onList = Centre(viewport);
        InputState input;
        const auto kept = [&](const std::map<std::string, NodeId> &before) {
            const auto after = CardIds(content);
            return std::ranges::count_if(after, [&](const auto &card) {
                const auto found = before.find(card.first);
                return found != before.end() && found->second == card.second;
            });
        };
        const auto jump = [&](const float offset) {
            static_cast<void>(scroll->SetOffset(offset));
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Mouse(input, onList, 0);
            static_cast<void>(view.Update(input, 0));
        };
        const auto matchesFresh = [&] {
            const float offset = scroll->Offset();
            const auto scrolled = CardLooks(content);
            view.RebuildVisibleSongs(); // Makes all cards, and scrolls to the focused one.
            jump(offset);
            const auto fresh = CardLooks(content);
            return !scrolled.empty() && scrolled == fresh;
        };
        jump(0);
        auto before = CardIds(content);
        Wheel(view, input, onList, -1);
        Check(kept(before) + 2 >= static_cast<std::ptrdiff_t>(before.size()),
              "A turn of the wheel keeps the cards that stay in view.");
        Check(matchesFresh(), "Cards kept through a scroll equal newly made ones.");
        // Fast turns down the list and back, in steps below and above the view's height.
        const float end = scroll->MaximumOffset();
        // The view's height in closed cards, one more at each side, and a partly shown one at each end.
        constexpr float songPitch = 64.0F;
        const auto most = static_cast<std::size_t>(std::ceil(viewport.NodeSize().height / songPitch)) + 4;
        for (const float step : {37.0F, 64.0F, 301.0F, 2'111.0F, 40'009.0F})
        {
            const float length = std::min(end, step * 200);
            for (float offset = 0; offset < length; offset += step)
            {
                jump(offset);
                Check(Cards(content) <= most, "A fast scroll never holds more cards than the view shows.");
            }
            Check(matchesFresh(), "After a fast scroll down the cards equal newly made ones.");
            for (float offset = length; offset > 0; offset -= step)
                jump(offset);
            jump(0);
            Check(HasCard(content, 0) && matchesFresh(), "After a fast scroll up the cards equal newly made ones.");
        }
        jump(end);
        Check(HasCard(content, songs - 1) && Cards(content) <= most, "The end of the list shows the last song.");
        jump(0);
    }
    // The drop-down of Songs folders goes from one folder to the next over 5,000 songs in as many folders as there can be
    // (timed, printed). Every folder lists its own songs, in a bounded number of cards. All folders are shown at the end.
    void TestSongFoldersAtScale(MusicSelectView &view, Visual2DCanvas &canvas, const SongSelectionState &selection)
    {
        auto &selector = Need(Find(canvas.Root(), "SongFolderSelector"), "The folder drop-down must exist.");
        const auto &combo = ui_kit::DropdownOf(selector);
        Check(combo.Items().size() == SongFolders::MaximumFolders + 1 && combo.SelectedIndex() == 0, "It lists every folder.");
        const auto songs = selection.Catalog().songs.size();
        double longest = 0, total = 0;
        const auto choose = [&](const std::uint16_t key) {
            InputState input;
            InputStateTestAccess::Mouse(input, Centre(selector), 0);
            InputStateTestAccess::Button(input, true);
            static_cast<void>(view.Update(input, 0));
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Mouse(input, Centre(selector), 0);
            InputStateTestAccess::Button(input, false);
            static_cast<void>(view.Update(input, 0));
            InputState keys;
            InputStateTestAccess::Text(keys, TextInputEvent{TextInputEvent::EditKey{key, false, false, false}});
            InputStateTestAccess::Text(keys, TextInputEvent{TextInputEvent::EditKey{VK_RETURN, false, false, false}});
            const auto start = std::chrono::steady_clock::now();
            static_cast<void>(view.Update(keys, 0));
            const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - start;
            longest = std::max(longest, spent.count());
            total += spent.count();
        };
        std::size_t listed = 0;
        for (std::size_t item = 1; item <= SongFolders::MaximumFolders; ++item)
        {
            choose(VK_DOWN);
            Check(combo.SelectedIndex() == item && Cards(canvas.Root()) < 20, "One step down is the next folder.");
            listed += selection.VisibleSongs().size();
        }
        Check(listed == songs, "The folders list every song once.");
        for (std::size_t item = SongFolders::MaximumFolders; item > 0; --item)
            choose(VK_UP);
        Check(combo.SelectedIndex() == 0 && selection.VisibleSongs().size() == songs, "All is back at the top.");
        std::cout << "perf: choosing among " << SongFolders::MaximumFolders << " Songs folders over " << songs << " songs: "
                  << total / (2.0 * SongFolders::MaximumFolders) << " ms each, longest " << longest << " ms\n";
    }
    // A large list under the keys and the options drawer: arrow keys move the focus down and back (timed, printed) and
    // leave the cards a list made afresh at that place shows; a music volume drag in the drawer (timed, printed) makes no
    // card again, as a volume changes nothing the list shows. The volume is put back at the end.
    void TestSongListAtScale(MusicSelectView &view, Visual2DCanvas &canvas, const SongSelectionState &selection,
                             OptionSettings &options)
    {
        auto &content = Need(Find(canvas.Root(), "SongContent"), "The song list must have its content.");
        auto *const scroll = Need(Find(canvas.Root(), "SongViewport"), "The song viewport must exist.")
                                 .GetComponent<ScrollViewComponent>();
        if (scroll == nullptr)
            throw std::runtime_error("The song viewport must be a scroll view.");
        InputState input;
        const auto press = [&](const std::uint16_t key) {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Key(input, key, true);
            static_cast<void>(view.Update(input, 0));
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Key(input, key, false);
            static_cast<void>(view.Update(input, 0));
        };
        const auto matchesFresh = [&] {
            const float offset = scroll->Offset();
            const auto shown = CardLooks(content);
            view.RebuildVisibleSongs();
            static_cast<void>(scroll->SetOffset(offset));
            InputStateTestAccess::Begin(input);
            static_cast<void>(view.Update(input, 0));
            return !shown.empty() && shown == CardLooks(content);
        };
        const auto start = selection.FocusedPosition();
        constexpr int Moves = 100;
        auto begin = std::chrono::steady_clock::now();
        for (int move = 0; move < Moves; ++move)
            press(VK_DOWN);
        const std::chrono::duration<double, std::milli> down = std::chrono::steady_clock::now() - begin;
        Check(selection.FocusedPosition() > start && matchesFresh(), "Moving down leaves the cards a new list shows.");
        for (int move = 0; move < Moves; ++move)
            press(VK_UP);
        Check(selection.FocusedPosition() == start && matchesFresh(), "Moving back leaves the cards a new list shows.");
        std::cout << "perf: " << Moves << " focus moves over " << selection.VisibleSongs().size()
                  << " songs: " << down.count() / Moves << " ms each\n";

        ToggleOptions(view);
        static_cast<void>(view.Update(input, .5));
        auto &track = Need(Find(canvas.Root(), "Options.Volume.Music"), "The music volume slider must exist.");
        options_test::Reveal(canvas, Need(Find(canvas.Root(), "Options.Viewport"), "The options body must exist."),
                             track);
        const auto frame = [&](const Point at, const std::optional<bool> button) {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Mouse(input, at, 0);
            if (button)
                InputStateTestAccess::Button(input, *button);
            static_cast<void>(view.Update(input, 0));
        };
        const auto cards = CardIds(content);
        frame(options_test::SliderPoint(track, .5F), std::nullopt);
        frame(options_test::SliderPoint(track, .5F), true);
        constexpr int Drags = 100;
        begin = std::chrono::steady_clock::now();
        for (int drag = 0; drag < Drags; ++drag)
            frame(options_test::SliderPoint(track, drag % 2 == 0 ? .3F : .7F), std::nullopt);
        const std::chrono::duration<double, std::milli> dragged = std::chrono::steady_clock::now() - begin;
        frame(options_test::SliderPoint(track, .5F), false);
        Check(!cards.empty() && CardIds(content) == cards, "A volume drag makes no card again.");
        std::cout << "perf: volume drag over " << selection.VisibleSongs().size()
                  << " songs: " << dragged.count() / Drags << " ms per frame\n";
        auto restored = options.Values();
        restored.volumes.music = 100;
        Check(!options.Save(restored), "The test puts the music volume back.");
        ToggleOptions(view);
    }
    // Common parts in the song list: the shared scrollbar, the now-playing mark and card name hints.
    void TestSongListCommonParts(SongSelectPurpose purpose)
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/common-parts-unused.ini", assets);
        SongSelectionState state;
        for (int i = 0; i < 20; ++i)
        {
            SongCatalogEntry song;
            song.music.names = {"Song " + std::to_string(i)};
            song.music.artists = {"Artist"};
            song.patterns.resize(1);
            EditCatalog(state, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        }
        EditCatalog(state, [&](auto &catalog) { catalog.songs[0].music.names = {"Alpha", "Alpha Alias"}; });
        EditCatalog(state, [&](auto &catalog) { catalog.songs[0].patterns[0].pattern.name = "Konpaku Sariel Extremely Long Inner Oni Remix Edition"; });
        EditCatalog(state, [&](auto &catalog) { catalog.songs[1].patterns[0].pattern.name = "EXTREME"; });
        EditCatalog(state, [&](auto &catalog) { catalog.songs[1].patterns[0].pattern.makers = {PatternMaker{"MAKER"}}; });
        EditCatalog(state, [&](auto &catalog) { catalog.songs[2].patterns[0].pattern.name = "Oni"; });
        state.RebuildVisibleSongs();
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals, state, CreateSongSelectRole(purpose)->Features(), texts, options, skinSelection, theme,
            PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (canvas == nullptr)
            throw std::runtime_error("Common parts Canvas missing.");
        InputState input;
        static_cast<void>(view.Update(input, 0));
        // The engine updates the Canvas after the Scene in every frame; the scrollbar lays itself out there.
        canvas->Update(0.0);

        // BACK keeps one look: the skin supplies no hover or pressed picture (they were solid white and hid the caption).
        {
            Need(Find(canvas->Root(), "Back"), "The footer must have its BACK button.");
            const std::filesystem::path skin = "YOUMU.Assets/Assets/Skins/Default Skin";
            std::ifstream ini(skin / "skin.ini");
            const std::string text{std::istreambuf_iterator<char>{ini}, {}};
            const bool keysGone = text.find("Back.Hovered") == std::string::npos &&
                                  text.find("Back.Pressed") == std::string::npos;
            const bool imagesGone = !std::filesystem::exists(skin / "MusicSelect/Back.Hovered.png") &&
                                    !std::filesystem::exists(skin / "MusicSelect/Back.Pressed.png");
            Check(!text.empty() && keysGone && imagesGone, "The default skin must not recolour BACK on hover or press.");
        }
        // A chart name that is too long is clipped; the difficulty block stops at its largest width.
        {
            auto &block = Need(Find(canvas->Root(), "DifficultyInformation"), "The detail column must have its difficulty block.");
            Check(block.BoundsInCanvas().width <= 400.01F && block.BoundsInCanvas().width >= 130.0F,
                  "A long chart name must not stretch the difficulty block past its largest width.");
        }
        // A name in capitals is wider than the common estimate (0.58 em a letter). Before its measurement the panel
        // estimates capitals wide enough not to cut them; once the renderer has measured the name the block fits it.
        // A short name measured next narrows it again, and a long one stops at the largest width.
        {
            auto &block = Need(Find(canvas->Root(), "DifficultyInformation"), "The detail column must have its difficulty block.");
            auto &name = Need(Find(block, "SelectedDifficulty"), "The difficulty block must name its chart.");
            const auto select = [&](const std::size_t song) {
                state.SelectVisibleSong(song);
                view.RebuildVisibleSongs();
            };
            const auto measure = [&](Visual2DNode &label, const float width) {
                PublishTextWidth(label, width);
                static_cast<void>(view.Update(input, 0));
            };
            constexpr float capitals = 74.0F; // EXTREME in Nunito Black at 15 px; the common estimate is 61 + 4.
            select(1);
            Check(TextOf(name).Text() == L"EXTREME" && name.ClipRect().has_value() && name.ClipRect()->width >= capitals,
                  "Before its measurement a chart name in capitals is not cut.");
            measure(name, capitals);
            Check(name.ClipRect()->width >= capitals, "A measured chart name in capitals is shown whole.");

            // Each name line's icon sits just before the measured name, and resting anywhere on the name hints it.
            for (const auto &[labelName, iconName] : {std::pair{"SelectedArtist", "ArtistIcon"}, std::pair{"SelectedCreator", "CreatorIcon"}})
            {
                auto &label = Need(Find(canvas->Root(), labelName), "The detail column must show the name.");
                const auto &icon = Need(Find(canvas->Root(), iconName), "The name must have its icon.");
                const auto *collider = label.GetComponent<RectangleCollider2DComponent>();
                if (collider == nullptr)
                    throw std::runtime_error("The name line must take the pointer.");
                const auto line = label.BoundsInCanvas();
                const float center = line.x + line.width * 0.5F;
                const auto iconRight = [&] { return icon.BoundsInCanvas().x + icon.BoundsInCanvas().width; };
                const Point nearLeftEnd{line.width * 0.5F - 140.0F, line.height * 0.5F};
                measure(label, 300.0F);
                const float wideRight = iconRight();
                Check(wideRight <= center - 150.0F - song_select::layout::NameIconGap + 0.01F && collider->HitTest(nearLeftEnd),
                      "A wide measured name moves its icon left of it and widens its hover area.");
                measure(label, 40.0F);
                Check(iconRight() > wideRight && iconRight() <= center - 20.0F - song_select::layout::NameIconGap + 0.01F &&
                          !collider->HitTest(nearLeftEnd),
                      "A narrow measured name brings its icon back and narrows its hover area.");
            }

            const float wide = block.Bounds().width;
            // The block's picture keeps its slanted ends: each end is the same share of the drawn height at any block
            // width, so only the middle stretches and the slant's angle stays.
            const auto slantKept = [&] {
                const auto &sprite = *block.GetComponent<SpriteVisualComponent>();
                const ImageSlices slices = sprite.Slices();
                const auto picture = visuals.GetImageSize(sprite.Style().normalImage);
                constexpr float share = song_select::layout::DifficultyBlockEndShare;
                if (!picture || !slices.Sliced())
                    return false;
                const bool ends = std::abs(slices.left - picture->height * share) < .001F && slices.right == slices.left;
                const bool source = slices.source.width == picture->width && slices.source.height == picture->height;
                return ends && source && block.Bounds().height == song_select::layout::DifficultyBlock.height;
            };
            Check(slantKept(), "A wide block keeps the picture's slanted ends.");
            select(2);
            measure(name, 25.0F);
            Check(block.Bounds().width < wide && block.Bounds().width < 131.0F && name.ClipRect()->width >= 25.0F,
                  "A short chart name measured next narrows the block to its smallest width.");
            Check(slantKept(), "The narrowest block keeps the same slanted ends: it is not squeezed.");
            select(0);
            measure(name, 1000.0F);
            Check(block.Bounds().width <= 400.01F && name.ClipRect()->width < 1000.0F,
                  "A measured long chart name still stops at the largest block width.");
        }
        // The + of a focused card is white on the card's blue; the other cards keep their own colour.
        if (purpose == SongSelectPurpose::Editor)
        {
            const auto plusColour = [&](std::string_view name) {
                auto &add = Need(Find(canvas->Root(), name), "Every editor card must offer the plus button.");
                const auto *icon = Need(Find(add, "Icon"), "The plus button must have its icon").GetComponent<SpriteVisualComponent>();
                if (icon == nullptr)
                    throw std::runtime_error("The plus icon must be a sprite.");
                return icon->Style().normal;
            };
            const auto focusedPlus = plusColour("AddDifficulty.0"), otherPlus = plusColour("AddDifficulty.1");
            Check(focusedPlus.red == 1.0F && focusedPlus.green == 1.0F && focusedPlus.blue == 1.0F,
                  "The focused card's plus must be white.");
            Check(otherPlus.red < 1.0F || otherPlus.green < 1.0F, "Other cards keep the coloured plus.");
        }

        auto &viewport = Need(Find(canvas->Root(), "SongViewport"), "The song viewport must exist.");
        auto &scrollbar = Need(Find(viewport, "Scrollbar"), "The song list must own the shared scrollbar.");
        Check(scrollbar.GetComponent<ScrollbarComponent>()->IsShown(), "Twenty songs overflow the list and show its scrollbar.");
        auto &thumb = Need(Find(scrollbar, "Scrollbar.Thumb"), "The scrollbar must have its bar.");
        Check(scrollbar.BoundsInCanvas().width == 12 && thumb.BoundsInCanvas().width == 6,
              "The song list uses the shared 12px strip with a 6px bar.");
        Check(std::abs(scrollbar.BoundsInCanvas().x + scrollbar.BoundsInCanvas().width - viewport.BoundsInCanvas().x -
                       viewport.BoundsInCanvas().width) < .01F,
              "The song list's scrollbar strip touches the right screen edge.");
        // The selected card's difficulty row ends where the card ends, with the level clear of the strip.
        auto &focusedCard = Need(Find(canvas->Root(), "Song.0"), "The focused card must exist.");
        auto &difficultyRow = Need(Find(focusedCard, "Difficulty.0"), "The focused card must list its difficulty.");
        auto &level = Need(Find(difficultyRow, "Level"), "A difficulty row must show its level.");
        const auto cardRect = focusedCard.BoundsInCanvas(), rowRect = difficultyRow.BoundsInCanvas();
        Check(std::abs(rowRect.x + rowRect.width - cardRect.x - cardRect.width) < .01F &&
                  level.BoundsInCanvas().x + level.BoundsInCanvas().width <= scrollbar.BoundsInCanvas().x,
              "The difficulty row reaches the card's right edge and its level stays left of the scrollbar.");
        // Drag the bar down: the list scrolls and the first card leaves the virtualized range.
        const auto grab = Centre(thumb);
        Drag(view, input, grab, {grab.x, grab.y - 300});
        Check(!HasCard(canvas->Root(), 0) && thumb.BoundsInCanvas().y < grab.y - 200,
              "Dragging the song list's bar scrolls the cards.");
        // Above the rail's top but still inside the window, where the pointer stays known.
        Drag(view, input, Centre(thumb), {grab.x, grab.y + 100});
        Check(HasCard(canvas->Root(), 0), "Dragging back to the top shows the first card again.");
        TestSongListScrolling(view, *canvas, input, thumb);
        TestOptionsSliderSaves(view, *canvas, options);

        // The focused card's title gives way to the now-playing mark only while its song plays.
        auto &card = Need(Find(canvas->Root(), "Song.0"), "The focused card must exist.");
        auto &mark = Need(Find(card, "NowPlaying"), "The focused card must hold the now-playing mark.");
        auto &title = Need(Find(card, "Title"), "The focused card must have a title.");
        Check(!mark.IsVisible(), "A silent song shows no now-playing mark.");
        const float titleX = title.BoundsInCanvas().x;
        view.SetNowPlaying(true);
        Check(mark.IsVisible() && std::abs(title.BoundsInCanvas().x - titleX - 21) < .01F,
              "While the song plays, the mark stands 21px before its title.");
        Check(mark.Children().size() == 3 && mark.BoundsInCanvas().width == 13, "The mark is three bars in a 13px box.");
        view.SetNowPlaying(false);
        Check(!mark.IsVisible() && title.BoundsInCanvas().x == titleX, "Pausing removes the mark.");

        // A card title with several names hints them all; a single uncut name has no hint.
        Rest(view, input, Centre(title));
        const auto *tipText = ShownTooltip(canvas->Root());
        Check(tipText != nullptr && tipText->Text() == L"Alpha · Alpha Alias",
              "Resting on a card title lists every name of the song.");
        Rest(view, input, Centre(Need(Find(card, "Artist"), "The card must have an artist line.")));
        Check(ShownTooltip(canvas->Root()) == nullptr, "A single artist that fits its line has no hint.");
        view.Shutdown();
    }

    // The F7 band: FPS and UPS in a navy band on the bottom-right corner; draw calls in Debug only.
    void TestPerformanceBand()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        PerformanceBand band{fonts, texts};
        band.Initialize(visuals);
        const auto &segments = band.Segments();
        Check(!band.IsVisible() && segments.size() == (PerformanceBand::ShowsDrawCalls ? 4U : 2U),
              "The hidden band holds FPS and UPS, and draw calls only in Debug builds.");
        Check(segments[0].name == L"FPS" && segments[0].value == L"—" && !segments[0].separated,
              "Values read a dash until the first measurement.");
        Check(segments[1].name == L"UPS" && segments[1].separated, "A rule separates UPS from FPS.");
        PerformanceStatistics measured;
        measured.framesPerSecond = 144;
        measured.updatesPerSecond = 1000;
        measured.drawCallsPerFrame = 87;
        measured.peakDrawCallsPerFrame = 120;
        band.Refresh(measured);
        band.SetVisible(true);
        band.Update();
        Check(segments[0].value == L"144" && segments[1].value == L"1000", "The band reads FPS 144 | UPS 1000.");
        // Hidden, it takes measurements without writing them; shown again, it reads the newest one.
        band.SetVisible(false);
        for (const std::uint64_t frames : {60U, 72U})
        {
            measured.framesPerSecond = frames;
            band.Refresh(measured);
            band.Update();
            Check(segments[0].value == L"144", "A hidden band does not rebuild its text.");
        }
        band.SetVisible(true);
        band.Update();
        Check(segments[0].value == L"72" && segments[1].value == L"1000", "A band shown again reads the newest values.");
        if constexpr (PerformanceBand::ShowsDrawCalls)
            Check(segments[2].name == L"Draws" && segments[2].value == L"87" && segments[3].value == L"120",
                  "Debug builds add the draw calls and the busiest frame.");
        const auto bounds = band.Band()->BoundsInCanvas();
        Check(std::abs(bounds.x + bounds.width - 640) < .01F && std::abs(bounds.y + 360) < .01F &&
                  bounds.height == PerformanceBand::Height,
              "The band is fixed to the bottom-right corner.");
        Check(Find(*band.Band(), "Slant") != nullptr && Find(*band.Band(), "Body") != nullptr,
              "The band's left edge is slanted.");
        band.Shutdown();
        Check(visuals.CanvasCount() == 0, "The band releases its Canvas.");
    }

    struct FolderRecorder final : IFolderOpener
    {
        std::vector<std::filesystem::path> opened;
        void Open(const std::filesystem::path &folder) override { opened.push_back(folder); }
    };

    // An Update's input with the pointer at a Canvas point (centre origin, Y up), the button pressed or released
    // there when asked; outside the window when point is empty.
    InputState PointerAt(const std::optional<Point> point, const std::optional<bool> button = std::nullopt)
    {
        InputState input;
        InputStateTestAccess::Begin(input);
        if (point)
            InputStateTestAccess::Pixel(input, {point->x + 640, 360 - point->y});
        if (button)
            InputStateTestAccess::Button(input, *button);
        return input;
    }

    // Alt+wheel over any screen changes the volume at once and writes no file: 1,000 notches (timed, printed), then the
    // game's one write at exit keeps the last volume (user decision: every option reaches Option.ini at exit).
    void TestVolumeWheelWritesNothing()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        TextCatalog texts{assets};
        const std::filesystem::path file = "build/volume-wheel-options.ini";
        std::filesystem::remove(file);
        OptionSettings options(file, assets);
        Check(!options.Load() && !options.WriteFile() && options.FileWrites() == 1, "The test's Option.ini is written once.");
        const auto writtenBefore = std::filesystem::last_write_time(file);
        {
            VolumeOverlay overlay(fonts, texts, options);
            overlay.Initialize(visuals, nullptr);
            auto *canvas = visuals.FindCanvas(1);
            if (canvas == nullptr)
                throw std::runtime_error("The volume overlay must have its Canvas.");
            auto &shownMaster = Need(Find(Need(Find(canvas->Root(), "Volume.Master"), "The master meter must exist."),
                                          "Value"),
                                     "The master meter must show its value.");
            InputState input;
            constexpr int Notches = 1000;
            bool followed = true;
            const auto begin = std::chrono::steady_clock::now();
            for (int notch = 0; notch < Notches; ++notch)
            {
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Key(input, VK_LMENU, true);
                InputStateTestAccess::AddWheel(input, notch % 3 == 0 ? 1.0F : -1.0F);
                overlay.Update(input, 0.0);
                const auto expected = std::to_wstring(options.Values().volumes.master) + L"%";
                followed = followed && shownMaster.GetComponent<TextVisualComponent>()->Text() == expected;
            }
            const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - begin;
            Check(followed, "The master meter shows the volume after every notch.");
            std::cout << "perf: " << Notches << " Alt+wheel notches: " << spent.count() << " ms, "
                      << options.FileWrites() - 1 << " file writes" << std::endl;
            Check(options.FileWrites() == 1 && std::filesystem::last_write_time(file) == writtenBefore,
                  "1,000 Alt+wheel notches write no file.");
            Check(options.Values().volumes.master < 100 && options.HasUnwrittenChanges(),
                  "The notches change the master volume in memory.");
            // A touchpad's slow turn: a quarter of a notch a frame.
            const auto turn = [&](const float notches, const bool alt) {
                InputStateTestAccess::Begin(input);
                InputStateTestAccess::Key(input, VK_LMENU, alt);
                InputStateTestAccess::AddWheel(input, notches);
                overlay.Update(input, 0.0);
            };
            auto level = options.Values();
            level.volumes.master = 50;
            Check(!options.Save(level), "The volume starts at half.");
            for (int frame = 0; frame < 8; ++frame)
                turn(.25F, true);
            Check(options.Values().volumes.master == 60, "Eight quarters of a notch are two notches.");
            turn(.75F, true);
            turn(0, false);
            turn(.25F, true);
            Check(options.Values().volumes.master == 60, "Letting go of Alt starts the notch again.");
            overlay.Shutdown();
        }
        const auto volumes = options.Values().volumes;
        Check(!options.WriteFile() && options.FileWrites() == 2, "The exit writes the volume once.");
        OptionSettings reread(file, assets);
        Check(!reread.Load() && reread.Values().volumes == volumes, "The next run reads the last volume.");
        std::filesystem::remove(file);
    }

    // The corner toasts (F12 screenshots): slide in from the right, stack newest at the bottom, rise over the
    // volume meters, pause under the pointer and take it from the screen behind, open the folder on a click, keep
    // at most MaxShown, hide for the captured frame, leave after their time and release Canvas and icons.
    void TestCornerToasts()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        SkinSetSelection skin{assets};
        FolderRecorder folders;
        FixedWindowSize window{{1280, 720}};
        ToastStack toasts{fonts, skin, folders};
        toasts.Initialize(visuals, window);
        Check(toasts.Count() == 0 && !toasts.IsShown() && visuals.CanvasCount() == 1,
              "An empty stack has its Canvas hidden.");
        const InputState away = PointerAt(std::nullopt);
        const std::filesystem::path folder = "Data/Screenshots";
        const auto show = [&](const ToastTone tone) {
            toasts.Show({tone, L"Screenshot saved", L"YOUMU_2026-12-07_12-00-00.png · Click to open the folder.", folder});
            Check(toasts.Count() <= ToastStack::MaxSlots, "The stack never holds more than MaxSlots toasts.");
        };
        // Canvas edges: right 640, bottom -360. The stack sits at 16 from the right, 40 from the bottom.
        constexpr float Right = 640 - VolumeOverlay::CornerMargin, Bottom = -360 + VolumeOverlay::CornerBottom;
        constexpr float Step = 64 + 8, VolumeLift = VolumeOverlay::CornerTop - VolumeOverlay::CornerBottom + 8;
        const auto bounds = [&](const std::size_t index) {
            const auto *node = toasts.ToastNode(index);
            if (node == nullptr)
                throw std::runtime_error("The toast must exist.");
            return node->BoundsInCanvas();
        };
        const auto closeTo = [](const float a, const float b) { return std::abs(a - b) < .05F; };

        show(ToastTone::Success);
        toasts.Update(away, 0.0, false);
        Check(toasts.IsShown() && bounds(0).x > Right, "A new toast starts right of its place.");
        toasts.Update(away, ToastTiming::Enter / 2, false);
        const float halfway = bounds(0).x + bounds(0).width;
        Check(halfway > Right && halfway < Right + 320, "Halfway in, the toast is still sliding.");
        toasts.Update(away, ToastTiming::Enter, false);
        Check(closeTo(bounds(0).x + bounds(0).width, Right) && closeTo(bounds(0).y, Bottom),
              "An entered toast sits in the bottom-right corner above the F7 band.");

        show(ToastTone::Error);
        toasts.Update(away, 1.0, false);
        Check(toasts.Count() == 2 && closeTo(bounds(1).y, Bottom) && closeTo(bounds(0).y, Bottom + Step),
              "The newest toast is at the bottom and pushes the older one up.");
        toasts.Update(away, 1.0, true);
        Check(closeTo(bounds(1).y, Bottom + VolumeLift), "The stack rises above the shown volume meters.");
        toasts.Update(away, 1.0, false);
        Check(closeTo(bounds(1).y, Bottom), "It comes back down when the meters hide.");

        // The pointer on the newest pauses it and is claimed; the older one runs out meanwhile.
        const Rect newest = bounds(1);
        const Point on{newest.x + newest.width / 2, newest.y + newest.height / 2};
        const InputState hover = PointerAt(on);
        Check(toasts.ClaimsPointer(hover) && !toasts.ClaimsPointer(away), "The pointer on a toast is the stack's.");
        for (int second = 0; second < 6; ++second)
            toasts.Update(hover, 1.0, false);
        Check(toasts.Count() == 1, "A toast not under the pointer leaves after its time; the hovered one stays.");
        Check(closeTo(bounds(0).y, Bottom), "The remaining toast moves down to the bottom slot.");

        // A click opens the folder once and dismisses the toast; the held press stays the stack's off the toast.
        const Rect only = bounds(0);
        const Point centre{only.x + only.width / 2, only.y + only.height / 2};
        const InputState press = PointerAt(centre, true);
        Check(toasts.ClaimsPointer(press), "A press on a toast is not given to the screen behind.");
        toasts.Update(press, 0.0, false);
        Check(folders.opened.size() == 1 && folders.opened[0] == folder, "A click opens the screenshot folder once.");
        InputState heldAway = PointerAt(Point{0, 0});
        InputStateTestAccess::Button(heldAway, true);
        Check(toasts.ClaimsPointer(heldAway), "A press that began on a toast stays the stack's while held.");
        toasts.Update(PointerAt(Point{0, 0}, false), ToastTiming::Exit, false);
        Check(toasts.Count() == 0 && !toasts.IsShown() && folders.opened.size() == 1,
              "The clicked toast fades out and the empty stack hides.");

        // A drag that began on the screen keeps going over a toast.
        show(ToastTone::Warning);
        toasts.Update(away, 1.0, false);
        const Rect warning = bounds(0);
        const Point onWarning{warning.x + 10, warning.y + 10};
        toasts.Update(PointerAt(Point{0, 0}, true), 0.0, false);
        InputState dragged = PointerAt(onWarning);
        InputStateTestAccess::Button(dragged, true);
        Check(!toasts.ClaimsPointer(dragged), "A drag that began behind the stack stays the screen's.");
        toasts.Update(PointerAt(onWarning, false), 0.0, false);
        Check(folders.opened.size() == 1, "Releasing a drag over a toast does not open its folder.");

        // More than MaxShown: the oldest leave first, and leaving ones never push the stack past MaxSlots.
        for (std::size_t index = 0; index < ToastStack::MaxShown + 2; ++index)
        {
            show(ToastTone::Success);
            Check(toasts.Count() <= ToastStack::MaxSlots, "Leaving toasts never take more than one extra slot.");
        }
        toasts.Update(away, ToastTiming::Exit + 0.01, false);
        Check(toasts.Count() == ToastStack::MaxShown, "At most MaxShown toasts stay.");
        toasts.Update(away, 1.0, true);
        const Rect top = bounds(0);
        Check(top.y + top.height <= 360, "The full stack over the volume meters stays on a 720 high screen.");

        // Hidden for the captured frame, the stack still holds the pointer: a click there opens the folder and never
        // reaches the screen behind.
        toasts.SetHiddenForCapture(true);
        Check(!toasts.IsShown(), "The stack hides in the frame a screenshot is taken of.");
        const Rect hiddenNewest = bounds(toasts.Count() - 1);
        const Point onHidden{hiddenNewest.x + 10, hiddenNewest.y + 10};
        Check(toasts.ClaimsPointer(PointerAt(onHidden)), "A hidden toast still holds the pointer.");
        const InputState hiddenPress = PointerAt(onHidden, true);
        Check(toasts.ClaimsPointer(hiddenPress), "A click on a hidden toast is not given to the screen behind.");
        const auto openedBefore = folders.opened.size();
        toasts.Update(hiddenPress, 0.0, false);
        toasts.Update(PointerAt(onHidden, false), 0.0, false);
        Check(folders.opened.size() == openedBefore + 1, "A click on a hidden toast opens the folder.");
        toasts.SetHiddenForCapture(false);
        Check(toasts.IsShown(), "It shows again in the next frame.");

        // Short stress: a toast every Update for 2,000 Updates keeps the stack bounded.
        for (int frame = 0; frame < 2000; ++frame)
        {
            show(frame % 3 == 0 ? ToastTone::Error : ToastTone::Success);
            toasts.Update(frame % 2 == 0 ? away : hover, 1.0 / 240, frame % 500 < 250);
        }
        Check(toasts.Count() <= ToastStack::MaxSlots, "Toasts shown every frame never take more than MaxSlots.");
        toasts.Update(away, ToastTiming::Hold + ToastTiming::Exit + 1, false);
        toasts.Update(away, ToastTiming::Exit + 0.01, false);
        Check(toasts.Count() == 0, "Every toast leaves after its time.");
        toasts.Shutdown();
        Check(visuals.CanvasCount() == 0 && visuals.LiveLeases() == 0, "The stack releases its Canvas and its icons.");

        // The game closes right after a screenshot: Shutdown with toasts on screen (entering or held), many times.
        for (int round = 0; round < 100; ++round)
        {
            toasts.Initialize(visuals, window);
            for (std::size_t index = 0; index < ToastStack::MaxShown; ++index)
                show(round % 2 == 0 ? ToastTone::Success : ToastTone::Warning);
            toasts.Update(away, round % 2 == 0 ? 0.0 : ToastTiming::Enter, false);
            Check(toasts.Count() == ToastStack::MaxShown && toasts.IsShown(), "The toasts are on screen at Shutdown.");
            toasts.Shutdown();
            Check(toasts.Count() == 0 && visuals.CanvasCount() == 0 && visuals.LiveLeases() == 0,
                  "Shutdown with toasts on screen releases them, the Canvas and the icons.");
        }
        // A stack that goes without Shutdown while it shows a toast does the same.
        {
            ToastStack early{fonts, skin, folders};
            early.Initialize(visuals, window);
            early.Show({ToastTone::Error, L"Import failed", L"Song.osz", folder});
            early.Update(away, 0.0, false);
        }
        Check(visuals.CanvasCount() == 0 && visuals.LiveLeases() == 0,
              "A stack destroyed while it shows a toast releases its Canvas and its icons.");
    }

    // A toast's icon stays the skin's picture through the toast's whole life: every Update recolours the plate, the band
    // and the icon together (the fade in and out) and leaves the icon's image as it was made.
    void TestCornerToastIcons()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        SkinSetSelection skin{assets};
        FolderRecorder folders;
        FixedWindowSize window{{1280, 720}};
        const InputState away = PointerAt(std::nullopt);
        const auto styleOf = [](const ToastStack &toasts, const std::string_view name) -> const VisualStyle & {
            const auto *const toast = toasts.ToastNode(0);
            const auto *const node = toast != nullptr ? FindNamedNode(*toast, name) : nullptr;
            const auto *const sprite = node != nullptr ? node->GetComponent<SpriteVisualComponent>() : nullptr;
            if (sprite == nullptr)
                throw std::runtime_error("The toast must have its " + std::string(name) + " sprite.");
            return sprite->Style();
        };
        const auto sameColour = [](const VisualStyle &style) {
            const auto same = [&style](const Color &other) {
                const auto &normal = style.normal;
                const bool hue = normal.red == other.red && normal.green == other.green;
                return hue && normal.blue == other.blue && normal.alpha == other.alpha;
            };
            return same(style.hovered) && same(style.pressed) && same(style.disabled);
        };

        struct Case
        {
            ToastTone tone;
            const char *key;
        };
        for (const Case &item : {Case{ToastTone::Success, "Icons.check"}, Case{ToastTone::Warning, "Icons.alert"},
                                 Case{ToastTone::Error, "Icons.alert"}})
        {
            // The same file leased again is the same image.
            const ImageLease expected = LeaseSkinImage(visuals, skin, skin.Image("Common", item.key));
            Check(static_cast<bool>(expected), "The skin has the toast's icon.");
            ToastStack toasts{fonts, skin, folders};
            toasts.Initialize(visuals, window);
            toasts.Show({item.tone, L"Screenshot saved", L"file.png", std::nullopt});
            const auto checkFrame = [&] {
                const VisualStyle &icon = styleOf(toasts, "Icon"), &band = styleOf(toasts, "Band");
                const VisualStyle &plate = styleOf(toasts, "Plate");
                const auto image = expected.Get().value;
                Check(icon.normalImage.value == image && icon.hoveredImage.value == image,
                      "The toast's icon keeps the skin's image.");
                Check(icon.pressedImage.value == image && icon.disabledImage.value == image,
                      "The toast's icon keeps the skin's image in every state.");
                Check(!band.normalImage && !plate.normalImage, "The plate and the band are plain colours.");
                Check(sameColour(icon) && sameColour(band) && sameColour(plate), "A toast part has one colour.");
                Check(icon.normal.alpha == band.normal.alpha, "The icon fades with the band.");
                return icon.normal.alpha;
            };
            // Drawn frame by frame: in, held, out.
            constexpr double Frame = 1.0 / 60;
            const auto play = [&](const double seconds, const bool rising) {
                float alpha = checkFrame();
                for (double time = 0; time < seconds; time += Frame)
                {
                    toasts.Update(away, Frame, false);
                    if (toasts.Count() == 0)
                        return 0.0F;
                    const float next = checkFrame();
                    Check(rising ? next >= alpha : next <= alpha, "The toast fades one way at a time.");
                    alpha = next;
                }
                return alpha;
            };
            Check(checkFrame() < 0.01F, "A new toast starts clear.");
            const float half = play(ToastTiming::Enter / 4, true);
            Check(half > 0 && half < 1, "The icon fades in.");
            Check(play(ToastTiming::Enter, true) == 1.0F, "An entered toast is opaque.");
            Check(play(ToastTiming::Hold / 2, true) == 1.0F, "A held toast stays opaque.");
            Check(play(ToastTiming::Hold / 2 + ToastTiming::Exit + 0.1, false) == 0.0F && toasts.Count() == 0,
                  "The icon fades out with the toast.");
        }
        Check(visuals.LiveLeases() == 0, "The toasts release their icons.");
    }

    // The alert, the volume meters and the F7 band recolour their parts with one function: it changes the colour of
    // every state and leaves the image, so an alert shown again with another severity keeps the skin's icon.
    void TestAlertIcons()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        SkinSetSelection skin{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        struct Case
        {
            AlertKind kind;
            const char *key;
            Color colour;
        };
        {
            Visual2DCanvas canvas;
            const auto alertOwner = std::make_unique<UiAlert>(canvas, skin, *themeOwner, &visuals);
            const auto checkIcon = [&canvas](const ImageHandle image, const Color colour) {
                const auto *const node = FindNamedNode(canvas.Root(), "Alert.Icon");
                const auto *const sprite = node != nullptr ? node->GetComponent<SpriteVisualComponent>() : nullptr;
                if (sprite == nullptr)
                    throw std::runtime_error("The alert must have its icon sprite.");
                const VisualStyle &style = sprite->Style();
                for (const ImageHandle shown : {style.normalImage, style.hoveredImage, style.pressedImage,
                                                style.disabledImage})
                    Check(shown.value == image.value, "The alert's icon is the skin's in every state.");
                for (const Color shown : {style.normal, style.hovered, style.pressed, style.disabled})
                    Check(shown.red == colour.red && shown.green == colour.green && shown.blue == colour.blue,
                          "The alert's icon has its severity's colour in every state.");
            };
            for (const Case &item : {Case{AlertKind::Warning, "Icons.alert", ui_colors::theme::SunOnPlate},
                                     Case{AlertKind::Info, "Icons.info", ui_colors::theme::Brand},
                                     Case{AlertKind::Error, "Icons.alert", ui_colors::theme::Danger}})
            {
                alertOwner->Show({item.kind, L"Title", L"Message", L"", {{L"OK", true}}});
                const ImageLease expected = LeaseSkinImage(visuals, skin, skin.Image("Common", item.key));
                Check(static_cast<bool>(expected), "The skin has the alert's icon.");
                checkIcon(expected.Get(), item.colour);
                // Recoloured while it shows, as a toast's icon is in every frame of its fade.
                auto &icon = CreateSprite(canvas.Root(), {}, {}, "Recoloured");
                ui_node::Require<SpriteVisualComponent>(icon).SetImage(expected.Get());
                ui_node::PaintSprite(icon, item.colour);
                const VisualStyle &style = ui_node::Require<SpriteVisualComponent>(icon).Style();
                Check(style.normalImage.value == expected.Get().value && style.normal.red == item.colour.red,
                      "Recolouring a sprite keeps its image.");
                static_cast<void>(canvas.Root().RemoveChild(icon.Id()));
            }
        }
        Check(visuals.LiveLeases() == 0, "The alert releases its icon.");
    }

    void TestSongPanelTransparency(SongSelectPurpose purpose)
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280,720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        OptionSettings options("build/panel-opacity-unused.ini", assets);
        SongSelectionState selection;
        for (const auto *image : {"preview-wide.jpg", "preview-unselected.jpg"})
        {
            SongCatalogEntry song;
            song.music.names = {"Panel regression"};
            song.patterns.resize(1);
            song.patterns[0].pattern.backgroundFile = image;
            song.patterns[0].backgroundPath = options.SongsRoot() / L"Panel regression/BG" / image;
            song.patterns[0].patternPath = options.SongsRoot() / L"Panel regression/Chart/Set/panel.ymp";
            EditCatalog(selection, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        }
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals,selection,CreateSongSelectRole(purpose)->Features(),texts,options,skinSelection, theme,
            PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes,textRendering,renderer,audio, windowSize});
        view.SetVisible(true);
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas) throw std::runtime_error("Panel regression Canvas missing.");
        Check(renderer.loaded.size()==1, "Collapsed song cards must not request chart images.");
        for (const auto width : {405U,1280U,1920U})
        {
            visuals.OnResize(width,720);
            windowSize.SetClientSize({width,720});
            view.OnResize(width,720);
            static_cast<void>(canvas->BuildDrawList());
            for (const auto *name : {"RecordPanel","SongInformation","SongBrowser"})
            {
                auto *panel = Find(canvas->Root(),name);
                if (!panel) { Check(purpose==SongSelectPurpose::Editor && std::string_view(name)=="RecordPanel", "Gameplay keeps its assigned record area."); continue; }
                Check(!panel->GetComponent<SpriteVisualComponent>(),
                      "Columns are not framed panels; one sheet lies under the details and the list.");
            }
            Check(!Find(canvas->Root(),"RecordVeil") && !Find(canvas->Root(),"ListVeil") && !Find(canvas->Root(),"Categories"),
                  "The side veils and the ALL bar no longer exist.");
            {
                // Game and editor share the sheet: it starts right of the record column and
                // reaches the right screen edge, with its shadow band 10 to the left.
                const auto *sheet=Find(canvas->Root(),"Sheet"), *edge=Find(canvas->Root(),"SheetEdge");
                const auto *extension=Find(canvas->Root(),"SheetExtension"), *rule=Find(canvas->Root(),"ColumnRule");
                if (!sheet || !edge) throw std::runtime_error("Song-select sheet parts missing.");
                if (!extension || !rule) throw std::runtime_error("Song-select sheet extension or column rule missing.");
                const auto logical=canvas->LogicalSize();
                const float scale=std::min(1.0F,logical.width/1280.0F), boardLeft=-logical.width/2;
                const auto area=sheet->BoundsInCanvas(), band=edge->BoundsInCanvas(), line=rule->BoundsInCanvas();
                Check(std::abs(area.x-(boardLeft+362*scale))<.01F && std::abs(area.width-918*scale)<.01F &&
                          std::abs(area.height-720*scale)<.01F,
                      "The sheet image starts at x 362 and spans the height of the 16:9 arrangement.");
                Check(std::abs(band.x-(boardLeft+352*scale))<.01F && std::abs(band.width-36*scale)<.01F,
                      "The shadow band follows the sheet's slanted edge from x 352.");
                const bool wide=logical.width>1280.01F;
                const float right=wide?extension->BoundsInCanvas().x+extension->BoundsInCanvas().width:area.x+area.width;
                Check(extension->IsVisible()==wide && std::abs(right-logical.width/2)<.01F,
                      "The sheet reaches the right screen edge; only a wider screen needs the extension.");
                const auto list=Find(canvas->Root(),"SongBrowser")->BoundsInCanvas();
                Check(std::abs(line.x+line.width-list.x)<.01F && std::abs(line.width-scale)<.01F && line.height<list.height,
                      "A thin rule separates the song details from the song list.");
            }
            {
                const auto *board=Find(canvas->Root(),purpose==SongSelectPurpose::Editor?"YOUMU.EditorSongSelect.Board":"YOUMU.SongSelect.Board");
                if (!board) throw std::runtime_error("Song-select board missing.");
                const auto bounds=board->BoundsInCanvas();
                const auto logical=canvas->LogicalSize();
                Check(std::abs(bounds.width-logical.width)<.01F &&
                          std::abs(bounds.width/bounds.height-std::max(logical.width,1280.0F)/720.0F)<.01F,
                      "A screen narrower than 16:9 scales the whole 16:9 arrangement instead of squeezing columns.");
                const auto *browser=Find(canvas->Root(),"SongBrowser");
                const auto list=browser->BoundsInCanvas();
                Check(std::abs(list.x+list.width-logical.width/2)<.01F,
                      "The song list stays attached to the right screen edge.");
            }
            for (const auto &card : Find(canvas->Root(),"SongContent")->Children())
            {
                if (!card->Name().starts_with("Song.")) continue;
                auto *title=Find(*card,"Title"), *artist=Find(*card,"Artist");
                if (!title || !artist) throw std::runtime_error("Card metadata fields missing.");
                Check(!Find(*card,"Thumbnail") && title->GetComponent<TextVisualComponent>() &&
                      title->NodeSize().height==20,
                      "Every card shows one title line and one artist line without a BG thumbnail.");
                Check(artist->Bounds().x==title->Bounds().x,
                      "Every card shows one title line and one artist line without a BG thumbnail.");
                const auto cardBounds=card->BoundsInCanvas();
                Check(std::abs(cardBounds.x+cardBounds.width-canvas->LogicalSize().width/2)<.01F,
                      "Every card, selected or not, reaches the right screen edge at any width.");
            }
            auto *button=Find(canvas->Root(),"FilterButton");
            Check(button && button->GetComponent<TextVisualComponent>()->TextColor().alpha==1,
                  "Translucent control surfaces keep opaque captions.");
            {
                // The Songs folder drop-down shares the sort selector's left edge, the search field the filter button's right edge.
                const auto *folder=Find(canvas->Root(),"SongFolderSelector"), *search=Find(canvas->Root(),"SearchField");
                const auto *sort=Find(canvas->Root(),"SortSelector");
                if (!folder || !search) throw std::runtime_error("Song-select folder or search parts missing.");
                if (!sort || !button) throw std::runtime_error("Song-select sort or filter parts missing.");
                const auto folders=folder->BoundsInCanvas(), field=search->BoundsInCanvas();
                const auto sorted=sort->BoundsInCanvas(), filter=button->BoundsInCanvas();
                Check(std::abs(folders.x-sorted.x)<.01F && std::abs(field.x+field.width-(filter.x+filter.width))<.01F,
                      "The folder drop-down lines up with the sort selector on the left, the search field with the filter button on the right.");
            }
            {
                // The jacket frame picture is the jacket's square (196) with a shadow band of 10 along its right and
                // bottom; the cover sits one border (3) inside the square on all four sides.
                const auto *frame=Find(canvas->Root(),"BackgroundPreview"), *cover=Find(canvas->Root(),"PreviewImage");
                if (!frame || !cover) throw std::runtime_error("Song-select jacket parts missing.");
                const float scale=std::min(1.0F,canvas->LogicalSize().width/1280.0F);
                const auto outer=frame->BoundsInCanvas(), inner=cover->BoundsInCanvas();
                const float shadow=song_select::layout::JacketShadow*scale, border=song_select::layout::JacketBorder*scale;
                const float left=outer.x, right=outer.x+outer.width-shadow, bottom=outer.y+shadow, top=outer.y+outer.height;
                Check(std::abs(right-left-song_select::layout::JacketSize*scale)<.01F &&
                          std::abs(top-bottom-song_select::layout::JacketSize*scale)<.01F,
                      "The jacket frame's square is the jacket size; the shadow band lies outside it.");
                Check(std::abs(inner.x-left-border)<.01F && std::abs(right-(inner.x+inner.width)-border)<.01F,
                      "The jacket cover sits the same border inside the frame's square on the left and the right.");
                Check(std::abs(top-(inner.y+inner.height)-border)<.01F && std::abs(inner.y-bottom-border)<.01F,
                      "The jacket cover sits the same border inside the frame's square on the top and the bottom.");
            }
        }
        Check(renderer.loaded.size()==1,"Resizing list cards must not request unselected chart BGs.");
        view.Shutdown();
    }
    SongCatalogLoadResult AwaitCatalog(SongCatalogLoader &loader)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        do
        {
            if (auto result = loader.Poll())
                return std::move(*result);
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        } while (std::chrono::steady_clock::now() < deadline);
        throw std::runtime_error("Catalog worker timed out.");
    }
    // A finished scan brings the play records up to the chart versions it read (DATA-01.15) before the list is
    // published: unchanged files keep their records shown, an edited YME hides them, the same bytes again show them,
    // and a YME that cannot be read changes nothing.
    void TestScanRecordVersions()
    {
        const ScopedTestFolder folder(std::filesystem::temp_directory_path() / L"youmu-scan-versions", L"songs");
        const auto root = folder.Path() / L"Songs";
        const auto set = root / L"Song" / L"Chart" / L"Set";
        const auto chart = set / L"chart.ymp", effect = set / L"chart.yme";
        const auto database = folder.Path() / L"plays.sqlite3";
        const auto write = [](const std::filesystem::path &file, const std::string &text)
        {
            std::filesystem::create_directories(file.parent_path());
            const bool existed = std::filesystem::exists(file);
            const auto before = existed ? std::filesystem::last_write_time(file) : std::filesystem::file_time_type{};
            std::ofstream(file, std::ios::binary) << text;
            // The scan reads a file again when its time or size changed.
            if (existed)
                std::filesystem::last_write_time(file, before + std::chrono::seconds{2});
        };
        write(root / L"Song" / L"Music" / L"song.ymm", "Version: 1\nMusic Name 1: Song\n");
        write(chart, "Version: 1\nEffect file: chart.yme\nPattern Name: P\nMode: Taiko\nBase BPM: 120\n"
                     "[Pattern]\n0/1,1,0\n");
        const std::string speeds = "Version: 1\n[Speed]\n1, 0/4, #OverallSpeed, Value=2\n";
        write(effect, speeds);
        ChartLoadWorkers workers;
        const auto offsetFile = folder.Path() / L"LocalOffsets.txt";
        SongCatalogLoader loader(workers, SongCatalogLoader::ChartFiles{database, offsetFile});
        // The chart as the list has it; one that is not listed stays as it was listed last.
        ChartSighting listed;
        const auto scan = [&]
        {
            Check(loader.Refresh({root}), "A scan starts.");
            auto result = AwaitCatalog(loader);
            for (const auto &song : result.songs)
                for (const auto &pattern : song.patterns)
                    listed = {pattern.patternPath, ChartVersionOf(pattern).value()};
            return result;
        };
        const auto shown = [&]
        {
            const PlayRecordStore store(database);
            const auto count = record_results::Records(store.Query(listed, "Taiko", "", 0, 10)).size();
            Check(count == 0 || !record_results::Detail(store.LoadDetail(1)).empty(), "A listed record's detail is read.");
            return count;
        };
        const auto first = scan();
        Check(first.PatternCount() == 1, "The fixture song is listed.");
        PlayRecord record;
        record.patternPath = chart;
        record.mode = "Taiko";
        record.totalNotes = record.processedNotes = 1;
        record.chartVersion = ChartVersionOf(first.songs.front().patterns.front()).value();
        record.detail = "detail";
        record_results::Saved(PlayRecordStore(database), record);
        const LocalOffsetStore offsets(offsetFile);
        Check(!offsets.Set(listed, 15), "The chart has a local offset.");
        static_cast<void>(scan());
        Check(shown() == 1, "A scan of unchanged files keeps the record shown.");
        write(effect, "Version: 1\n[Speed]\n1, 0/4, #OverallSpeed, Value=3\n");
        static_cast<void>(scan());
        Check(shown() == 0 && record_results::Detail(PlayRecordStore(database).LoadDetail(1)).empty(),
              "A scan that reads an edited YME hides the record of the files before, with its detail.");
        Check(offsets.Get(listed) == 15, "The edited chart keeps its local offset.");
        write(effect, speeds);
        static_cast<void>(scan());
        Check(shown() == 1, "The same bytes again show it again.");
        write(effect, "Version: 1\n[Speed]\n1, 0/4, #OverallSpeed, Value=4\n");
        {
            // Another program holds the edited YME open without sharing: the scan cannot read it.
            const HANDLE locked = CreateFileW(effect.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            Check(locked != INVALID_HANDLE_VALUE, "The test locks the YME.");
            static_cast<void>(scan());
            CloseHandle(locked);
        }
        Check(shown() == 1, "An edited YME that cannot be read leaves the records as they were.");
        // The list reads a file again once its time changes, as when the other program finishes writing it.
        write(effect, "Version: 1\n[Speed]\n1, 0/4, #OverallSpeed, Value=4\n");
        static_cast<void>(scan());
        Check(shown() == 0, "Once it is read, the edit hides them.");
        write(effect, speeds);
        static_cast<void>(scan());
        Check(shown() == 1, "Back to the played bytes, the record shows.");
        std::filesystem::remove(effect);
        static_cast<void>(scan());
        Check(shown() == 1, "A pattern that is no longer listed keeps its records.");
        // The song folder goes to another place: the same files are the same chart, with its records and offset.
        write(effect, speeds);
        std::filesystem::rename(root / L"Song", root / L"Renamed song");
        static_cast<void>(scan());
        Check(listed.pattern.native().find(L"Renamed song") != std::wstring::npos && shown() == 1 && offsets.Get(listed) == 15,
              "A moved song keeps its records and local offsets.");
        const auto moved = listed.pattern.parent_path() / L"chart.yme";
        write(moved, "Version: 1\n[Speed]\n1, 0/4, #OverallSpeed, Value=5\n");
        static_cast<void>(scan());
        Check(shown() == 0 && offsets.Get(listed) == 15, "Edited there, it hides the records and keeps the offset.");
    }
    // The loader scans several folders on one worker, the first ones first; a folder that goes away or comes back is told
    // by the listing, and folders in another order are the same folders.
    void TestScanSongFolders()
    {
        const ScopedTestFolder folder(std::filesystem::temp_directory_path() / L"youmu-scan-folders", L"songs");
        const auto first = folder.Path() / L"First", second = folder.Path() / L"Second";
        const auto write = [](const std::filesystem::path &root, const char *name)
        {
            std::filesystem::create_directories(root / name / "Music");
            std::filesystem::create_directories(root / name / "Chart/Set");
            std::ofstream(root / name / "Music/song.ymm") << "Version: 1\nMusic Name 1: " << name << "\n";
            std::ofstream(root / name / "Chart/Set/chart.ymp")
                << "Version: 1\nPattern Name: P\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n";
        };
        write(first, "b");
        write(second, "a");
        ChartLoadWorkers workers;
        SongCatalogLoader loader(workers, std::nullopt);
        const auto listing = [&](const std::vector<std::filesystem::path> &roots)
        {
            loader.StartCheck(roots);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            auto stamps = loader.PollCheck();
            while (!stamps && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
                stamps = loader.PollCheck();
            }
            Check(stamps.has_value(), "The folders are listed.");
            return *stamps;
        };
        Check(loader.Refresh({second, first}), "A scan of two folders starts.");
        Check(!loader.Refresh({first, second}), "The same folders in another order are being scanned already.");
        const auto both = AwaitCatalog(loader);
        const auto scanned = loader.TakeScanStamps();
        Check(both.songs.size() == 2 && both.PatternCount() == 2 && both.songs.front().songsRoot == second, "Both folders are listed.");
        Check(listing({first, second}) == scanned && listing({second, first}) == scanned, "Nothing changed since, in either order.");
        std::filesystem::rename(second, folder.Path() / L"Away");
        Check(listing({first, second}) != scanned, "A folder that goes away is a change.");
        Check(loader.Refresh({first, second}), "It is scanned again.");
        const auto one = AwaitCatalog(loader);
        Check(one.songs.size() == 1 && one.missingRoots == std::vector{second}, "The other folder stays listed.");
        std::filesystem::rename(folder.Path() / L"Away", second);
        Check(listing({first, second}) == scanned, "Back again, it is as it was.");
        // Other folders while a scan runs: the running one is dropped and the new ones are read whole.
        for (int round = 0; round < 40; ++round)
        {
            Check(loader.Refresh({first, second}), "A scan starts.");
            Check(loader.Refresh(round % 2 == 0 ? std::vector{second} : std::vector{first}), "Other folders replace it.");
            const auto last = AwaitCatalog(loader);
            Check(last.songs.size() == 1 && last.songs.front().songsRoot == (round % 2 == 0 ? second : first),
                  "Only the last asked folder is listed.");
        }
        // As many folders as there can be, one of them away.
        std::vector<std::filesystem::path> many;
        for (std::size_t index = 0; index < SongFolders::MaximumFolders; ++index)
        {
            many.push_back(folder.Path() / (L"Many" + std::to_wstring(index)));
            if (index != 0)
                write(many.back(), ("song" + std::to_string(index)).c_str());
        }
        for (int round = 0; round < 3; ++round)
        {
            const auto start = std::chrono::steady_clock::now();
            Check(loader.Refresh(many), "A scan of every folder starts.");
            const auto all = AwaitCatalog(loader);
            const std::chrono::duration<double, std::milli> spent = std::chrono::steady_clock::now() - start;
            std::cout << "perf: scan " << round + 1 << " of " << many.size() << " Songs folders: " << spent.count() << " ms\n";
            Check(all.songs.size() == many.size() - 1 && all.missingRoots == std::vector{many.front()}, "Every folder that is there is listed.");
        }
    }
    // What a screen asks its library every Update: the options' Songs folders and the shown one take effect in the next
    // Update, other options start nothing, and the asking costs the same however many folders there are.
    void TestSongLibraryFollowsOptions()
    {
        const ScopedTestFolder folder(std::filesystem::temp_directory_path() / L"youmu-library-folders", L"songs");
        const auto root = [&folder](const char *name) { return folder.Path() / name; };
        for (const char *name : {"A", "B", "C"})
        {
            std::filesystem::create_directories(root(name) / name / "Music");
            std::filesystem::create_directories(root(name) / name / "Chart/Set");
            std::ofstream(root(name) / name / "Music/song.ymm") << "Version: 1\nMusic Name 1: " << name << "\n";
            std::ofstream(root(name) / name / "Chart/Set/chart.ymp")
                << "Version: 1\nPattern Name: P\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n";
        }
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options(folder.Path() / "Option.ini", assets);
        auto values = options.Values();
        const auto places = options.SongPlaces();
        values.songFolders = SongFolders::Of(root("A"));
        Check(!values.songFolders.Add({L"B", root("B")}, places) && !options.Save(values), "Two folders are saved.");
        AudioSystem audio;
        AudioPlaybackManager playback;
        ChartLoadWorkers workers;
        ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
        SongLibrary library(playback, options, assets, workers, difficulties, SongFolders::Screen::Gameplay);
        library.Initialize(audio);
        // One Update of a screen: whether it started a scan.
        const auto update = [&library] {
            const bool scans = library.SongsRootsChanged() && library.RefreshCatalog();
            static_cast<void>(library.PollCatalog());
            return scans;
        };
        const auto names = [&library] {
            std::string listed;
            for (const auto index : library.Selection().VisibleSongs())
                listed += library.Selection().Catalog().songs[index].music.names.front();
            return listed;
        };
        const auto settle = [&] {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
            while (library.Selection().CatalogLoading() && std::chrono::steady_clock::now() < deadline)
            {
                Check(!update(), "A scan of the same folders is not started again.");
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            return names();
        };
        Check(settle() == "AB" && !update(), "Both folders are listed.");
        const auto save = [&] { Check(!options.Save(values), "The options are saved."); };

        // The shown folder: in the next Update, without a scan, for this library only.
        values.songFolders.Show(SongFolders::Screen::Gameplay, 1);
        save();
        Check(!update() && names() == "B" && !library.Selection().CatalogLoading(), "The shown folder's songs are listed in the next Update.");
        values.songFolders.Show(SongFolders::Screen::Editor, 0);
        save();
        Check(!update() && names() == "B", "The editor's choice is not this one's.");
        // Order, names and options that are not about folders start nothing.
        values.songFolders.Move(0, 1);
        save();
        Check(!update() && names() == "B" && !library.Selection().CatalogLoading(), "Another order scans nothing.");
        Check(!values.songFolders.Replace(0, {L"Renamed", root("B")}, places), "The folder is renamed.");
        values.keyBeamOpacity = 40;
        values.globalOffsetMs = 7;
        save();
        Check(!update() && names() == "B" && !library.Selection().CatalogLoading(), "Neither do a name and options about other things.");
        // A folder more, a folder less, and one in the place of another.
        values.songFolders.Show(SongFolders::Screen::Gameplay, std::nullopt);
        Check(!values.songFolders.Add({L"C", root("C")}, places), "A third folder is taken.");
        save();
        Check(update() && names() == "AB", "The next Update scans the folder more, and lists every folder.");
        Check(settle() == "ABC", "Its song comes with the scan.");
        values.songFolders.Remove(0);
        save();
        Check(update() && names() == "AC", "A folder less leaves the list in the next Update.");
        Check(settle() == "AC", "And stays away.");
        Check(!values.songFolders.Replace(1, {L"C", root("B")}, places), "A folder moves.");
        save();
        Check(update() && settle() == "AB", "Its new place is scanned.");

        // The cost of asking: one folder and as many as there can be.
        const auto cost = [&](const std::size_t count) {
            values.songFolders = SongFolders::Of(root("A"));
            for (std::size_t index = 1; index < count; ++index)
                Check(!values.songFolders.Add({L"f" + std::to_wstring(index), root("none") / std::to_string(index)}, places),
                      "Up to the limit folders are taken.");
            values.songFolders.Show(SongFolders::Screen::Gameplay, 0);
            save();
            Check(update() && settle() == "A", "The folders are scanned.");
            constexpr int Updates = 100000;
            const auto start = std::chrono::steady_clock::now();
            for (int turn = 0; turn < Updates; ++turn)
                static_cast<void>(update());
            return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / Updates;
        };
        const double one = cost(1), many = cost(SongFolders::MaximumFolders);
        std::cout << "perf: an Update of the song library: " << one << " ns with one folder, " << many << " ns with "
                  << SongFolders::MaximumFolders << "\n";
        // Looked up every Update, 32 folders cost some twenty times what one does.
        Check(many < one * 4 + 200, "An Update costs the same however many folders there are.");
        library.Shutdown();
    }
    // What a small taiko .osu file says; its audio file is a.mp3 and its background bg.png.
    struct OsuFileText
    {
        std::string title, version{"Oni"}, artist{"Test"};
        int mode{1}, notes{2}, beatMilliseconds{500};
        std::string judgement{"6"};
        std::string more; // Written after the notes.
    };
    void WriteOsuFile(const std::filesystem::path &file, const OsuFileText &chart)
    {
        std::filesystem::create_directories(file.parent_path());
        std::ofstream out(file, std::ios::binary);
        out << "osu file format v14\n\n[General]\nAudioFilename: a.mp3\nMode: " << chart.mode
            << "\n\n[Metadata]\nTitle:" << chart.title << "\nArtist:" << chart.artist
            << "\nCreator:Test\nVersion:" << chart.version
            << "\n\n[Difficulty]\nHPDrainRate:5\nCircleSize:5\nOverallDifficulty:" << chart.judgement
            << "\nApproachRate:5\nSliderMultiplier:1.4\nSliderTickRate:1\n\n[Events]\n0,0,\"bg.png\",0,0\n\n"
               "[TimingPoints]\n100,"
            << chart.beatMilliseconds << ",4,1,0,100,1,0\n\n[HitObjects]\n";
        for (int note = 0; note < chart.notes; ++note)
            out << "256,192," << 100 + note * chart.beatMilliseconds << ",1,0,0:0:0:0:\n";
        out << chart.more;
    }
    // Every file and folder below `root` with its write time, and a file's size.
    std::map<std::filesystem::path, std::pair<std::filesystem::file_time_type, std::uintmax_t>> FilesBelow(
        const std::filesystem::path &root)
    {
        std::map<std::filesystem::path, std::pair<std::filesystem::file_time_type, std::uintmax_t>> files;
        for (const auto &entry : std::filesystem::recursive_directory_iterator(root))
            files[entry.path()] = {std::filesystem::last_write_time(entry.path()),
                                   entry.is_regular_file() ? std::filesystem::file_size(entry.path()) : 0};
        return files;
    }
    // The visible songs once the library's scan is over: the first name, * for a song of .osu charts, and the number of
    // its charts.
    std::string ScannedSongs(SongLibrary &library)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
        while (library.Selection().CatalogLoading() && std::chrono::steady_clock::now() < deadline)
        {
            static_cast<void>(library.PollCatalog());
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        std::string songs;
        for (const auto index : library.Selection().VisibleSongs())
        {
            const auto &song = library.Selection().Catalog().songs[index];
            songs += song.music.names.front() + (song.osu ? "* " : " ") + std::to_string(song.patterns.size()) + ' ';
        }
        return songs;
    }

    // A folder of .osu charts among the player's: game song select lists the taiko ones as songs, the editor does not.
    // The folder itself is only read.
    void TestSongLibraryListsOsu()
    {
        const ScopedTestFolder folder(std::filesystem::temp_directory_path() / L"youmu-library-osu", L"songs");
        const auto own = folder.Path() / "Own", osu = folder.Path() / "osu";
        const auto writeOwn = [](const std::filesystem::path &song)
        {
            std::filesystem::create_directories(song / "Music");
            std::filesystem::create_directories(song / "Chart/Set");
            std::ofstream(song / "Music/song.ymm") << "Version: 1\nMusic Name 1: Own\n";
            std::ofstream(song / "Chart/Set/chart.ymp")
                << "Version: 1\nPattern Name: P\nMode: Taiko\nBase BPM: 120\n[Pattern]\n0/1,1,0\n";
        };
        writeOwn(own / "Song");
        WriteOsuFile(osu / "Drums/1.osu", {.title = "Drums"});
        WriteOsuFile(osu / "Drums/2.osu", {.title = "Drums", .version = "Muzukashii"});
        WriteOsuFile(osu / "Circles/3.osu", {.title = "Circles", .version = "Hard", .mode = 0});
        std::ofstream(osu / "Drums/a.mp3") << "audio";
        const auto before = FilesBelow(osu);

        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options(folder.Path() / "Option.ini", assets);
        auto values = options.Values();
        values.songFolders = SongFolders::Of(osu);
        Check(!values.songFolders.Add({L"Mine", own}, options.SongPlaces()) && !options.Save(values),
              "Two folders are saved.");
        AudioSystem audio;
        AudioPlaybackManager playback;
        ChartLoadWorkers workers;
        ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
        const auto ownerOf = [&](const SongFolders::Screen screen) // On the heap: two are large for one stack frame.
        { return std::make_unique<SongLibrary>(playback, options, assets, workers, difficulties, screen); };
        const auto libraryOwner = ownerOf(SongFolders::Screen::Gameplay),
                   editorOwner = ownerOf(SongFolders::Screen::Editor);
        auto &library = *libraryOwner, &editor = *editorOwner;
        library.Initialize(audio);
        Check(ScannedSongs(library) == "Drums* 2 Own 1 ",
              "The taiko .osu charts are listed with the game's own songs.");
        const auto &drums = library.Selection().Catalog().songs.front();
        const auto &chart = drums.patterns.back();
        const auto request = LaunchRequestOf(drums, chart);
        Check(request.patternPath == osu / "Drums/1.osu" && request.musicPath == osu / "Drums/a.mp3" &&
                  chart.backgroundPath == osu / "Drums/bg.png",
              "A play gets the chart, its audio and its background from where the .osu file is.");
        editor.Initialize(audio);
        Check(ScannedSongs(editor) == "Own 1 ", "The editor lists the game's own songs.");

        // A song of the game's own turns up beside the .osu charts.
        writeOwn(osu / "Mixed");
        Check(library.RefreshCatalog() && ScannedSongs(library) == "Drums* 2 Own 1 Own 1 ",
              "A folder may hold both kinds.");
        Check(editor.RefreshCatalog() && ScannedSongs(editor) == "Own 1 Own 1 ", "The editor has its songs too.");
        std::filesystem::remove_all(osu / "Mixed");
        Check(library.RefreshCatalog() && ScannedSongs(library) == "Drums* 2 Own 1 ", "It goes with its files.");
        // The folder may be on a drive that is away.
        std::filesystem::rename(osu, folder.Path() / "away");
        Check(library.RefreshCatalog() && ScannedSongs(library) == "Own 1 ", "A folder that is away lists nothing.");
        std::filesystem::rename(folder.Path() / "away", osu);
        const auto after = FilesBelow(osu);
        Check(after.size() == before.size() &&
                  std::ranges::all_of(
                      before, [&after, &osu](const auto &file)
                      { return std::filesystem::is_directory(file.first) || after.at(file.first) == file.second; }),
              "The folder is only read.");
        library.Shutdown();
        editor.Shutdown();
    }
    // A player with no song of the game's own adds one folder of .osu charts: its songs come while it is read, are
    // sorted, searched, filtered and collected as any other, and keep their records.
    void TestSongLibraryOfOsuOnly()
    {
        const ScopedTestFolder folder(std::filesystem::temp_directory_path() / L"youmu-library-only-osu", L"songs");
        const auto own = folder.Path() / "Songs", osu = folder.Path() / "osu";
        std::filesystem::create_directories(own);
        WriteOsuFile(osu / "1/a.osu", {.title = "Zebra", .artist = "Ada", .notes = 3, .beatMilliseconds = 400});
        WriteOsuFile(osu / "2/b.osu", {.title = "Apple", .artist = "Mia", .notes = 40, .judgement = "3"});
        WriteOsuFile(osu / "2/c.osu", {.title = "Apple", .version = "Ura", .artist = "Mia", .notes = 60});
        WriteOsuFile(osu / "3/d.osu", {.title = "Mango", .artist = "Zoe", .notes = 10, .beatMilliseconds = 300});
        WriteOsuFile(osu / "3/bad.osu", {.title = "Mango", .version = "Bad", .artist = "Zoe", .more = "1,2\n"});
        WriteOsuFile(osu / "4/circles.osu", {.title = "Circles", .mode = 0});
        std::filesystem::create_directories(osu / "5/sb"); // A folder that is no beatmap's.

        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options(folder.Path() / "Option.ini", assets);
        auto values = options.Values();
        values.songFolders = SongFolders::Of(own);
        Check(!values.songFolders.Add({L"osu", osu}, options.SongPlaces()) && !options.Save(values),
              "The folder is added.");
        AudioSystem audio;
        AudioPlaybackManager playback;
        ChartLoadWorkers workers;
        ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
        const auto ownerOf = [&](const SongFolders::Screen screen) // On the heap: two are large for one stack frame.
        { return std::make_unique<SongLibrary>(playback, options, assets, workers, difficulties, screen); };
        const auto libraryOwner = ownerOf(SongFolders::Screen::Gameplay),
                   editorOwner = ownerOf(SongFolders::Screen::Editor);
        auto &library = *libraryOwner, &editor = *editorOwner;
        auto &state = library.Selection();
        library.Initialize(audio);
        Check(state.CatalogLoading() && state.VisibleSongs().empty() && !state.Error(),
              "Until the first song is read the list is empty and says nothing.");
        Check(ScannedSongs(library) == "Apple* 2 Mango* 1 Zebra* 1 " && !state.Error(),
              "Every playable chart is listed, and one that is refused does not get in the way.");

        // Sorting, searching, filtering and choosing the folder.
        using Sort = SongSelectionState::SortMode;
        state.SetSort(Sort::Artist);
        Check(ScannedSongs(library) == "Zebra* 1 Apple* 2 Mango* 1 ", "By artist.");
        state.SetSort(Sort::BaseBpm);
        Check(ScannedSongs(library) == "Apple* 2 Zebra* 1 Mango* 1 ", "By tempo: 120, 150 and 200.");
        state.SetSort(Sort::Title);
        state.SetSearchText(L"mia app");
        Check(ScannedSongs(library) == "Apple* 2 ", "Artist and title are searched.");
        state.SetSearchText({});
        const auto filtered = [&](const auto &edit)
        {
            SongFilter filter;
            edit(filter);
            state.SetFilter(filter);
            std::string charts;
            for (const auto index : state.VisibleSongs())
                for (const auto pattern : state.VisiblePatternIndices(index))
                    charts += state.Catalog().songs[index].patterns[pattern].pattern.name + ' ';
            state.SetFilter({});
            return charts;
        };
        Check(filtered([](auto &filter) { filter.notes = {20, 50}; }) == "Oni ", "By notes.");
        Check(filtered([](auto &filter) { filter.bpm.minimum = 150; }) == "Oni Oni ", "By tempo.");
        Check(filtered([](auto &filter) { filter.length.minimum = 25; }) == "Ura ", "By length: 59 beats of 0.5 s.");
        const auto &apple = state.Catalog().songs[state.VisibleSongs().front()];
        const double wide = apple.patterns.front().pattern.judgementLevel.Value();
        Check(filtered([wide](auto &filter) { filter.judgeLevel = {wide, wide}; }) == "Oni ", "By JudgeLevel.");
        Check(filtered([](auto &filter) { filter.mode = "Taiko"; }) == "Oni Ura Oni Oni ", "By mode.");
        auto shown = options.Values();
        shown.songFolders.Show(SongFolders::Screen::Gameplay, 0);
        Check(!options.Save(shown) && library.PollCatalog() && state.VisibleSongs().empty(),
              "The own folder is empty.");
        shown.songFolders.Show(SongFolders::Screen::Gameplay, 1);
        Check(!options.Save(shown) && library.PollCatalog() && state.VisibleSongs().size() == 3,
              "The other has them all.");

        // The editor has no song, and that is no error: what is there is not the game's own to name.
        editor.Initialize(audio);
        Check(ScannedSongs(editor).empty() && !editor.Selection().Error(), "The editor's list is just empty.");
        library.Shutdown();
        editor.Shutdown();

        // The records follow the .osu file as they do a YMP.
        const auto database = folder.Path() / "plays.sqlite3";
        SongCatalogLoader loader(workers, SongCatalogLoader::ChartFiles{database, folder.Path() / "LocalOffsets.txt"},
                                 SongCatalogLoader::Songs::YoumuAndOsu);
        ChartSighting listed;
        const auto scan = [&]
        {
            Check(loader.Refresh({osu}), "A scan starts.");
            const auto result = AwaitCatalog(loader);
            const auto &chart = result.songs.back().patterns.front();
            listed = {chart.patternPath, ChartVersionOf(chart).value()};
        };
        const auto records = [&]
        { return record_results::Records(PlayRecordStore(database).Query(listed, "Taiko", "", 0, 10)).size(); };
        scan();
        Check(listed.pattern == osu / "1/a.osu", "The last song is Zebra.");
        PlayRecord record;
        record.patternPath = listed.pattern;
        record.mode = "Taiko";
        record.totalNotes = record.processedNotes = 3;
        record.chartVersion = listed.version;
        record.detail = "detail";
        record_results::Saved(PlayRecordStore(database), record);
        scan();
        Check(records() == 1, "A scan of unchanged files keeps the record shown.");
        WriteOsuFile(listed.pattern, {.title = "Zebra", .artist = "Ada", .notes = 4, .beatMilliseconds = 400});
        scan();
        Check(records() == 0, "An edited .osu file hides the record of the one before.");
        WriteOsuFile(listed.pattern, {.title = "Zebra", .artist = "Ada", .notes = 3, .beatMilliseconds = 400});
        std::filesystem::last_write_time(listed.pattern,
                                         std::filesystem::file_time_type::clock::now() + std::chrono::seconds{2});
        scan();
        Check(records() == 1, "The same bytes again show it again.");
    }
    // Where every .osu chart is refused the list is empty, and the scan that read them says why.
    void TestSongLibraryOfRefusedOsu()
    {
        const ScopedTestFolder folder(std::filesystem::temp_directory_path() / L"youmu-library-bad-osu", L"songs");
        WriteOsuFile(folder.Path() / "osu/1/bad.osu", {.title = "Bad", .more = "1,2\n"});
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options(folder.Path() / "Option.ini", assets);
        auto values = options.Values();
        values.songFolders = SongFolders::Of(folder.Path() / "osu/1"); // A beatmap's own folder.
        Check(!options.Save(values), "The folder is chosen.");
        AudioSystem audio;
        AudioPlaybackManager playback;
        ChartLoadWorkers workers;
        ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
        const auto library = std::make_unique<SongLibrary>(playback, options, assets, workers, difficulties,
                                                           SongFolders::Screen::Gameplay);
        library->Initialize(audio);
        Check(ScannedSongs(*library).empty() && library->Selection().Error(), "The player is told.");
        WriteOsuFile(folder.Path() / "osu/1/good.osu", {.title = "Good"});
        Check(library->RefreshCatalog() && ScannedSongs(*library) == "Good* 1 " && !library->Selection().Error(),
              "A chart that can be played is listed, and nothing more is said.");
        library->Shutdown();
    }
    // The real converter process: an osu! song folder is scanned into a temporary folder, the
    // user's choice is placed into Songs, and the osu! folder itself is never written to.
    // A map with a tempo below 15 BPM imports, and the user is told that it may differ from the map (12-03).
    template <typename Await>
    void CheckSlowTempoImport(OsuImport &importer, const Await &await, const std::filesystem::path &directory,
                              const TextCatalog &texts)
    {
        namespace fs = std::filesystem;
        const auto folder = directory / "slow", root = directory / "SlowSongs";
        fs::create_directory(folder);
        std::ofstream(folder / "audio.mp3", std::ios::binary) << "slow audio";
        const auto map = [&](const std::string &version, const char *timing) {
            std::ofstream(folder / (version + ".osu"))
                << "osu file format v14\n[General]\nAudioFilename: audio.mp3\nMode: 1\n[Metadata]\nTitle:Slow\nArtist:A\n"
                   "Creator:B\nVersion:" << version << "\n[Difficulty]\nSliderMultiplier:1.4\nSliderTickRate:1\n"
                   "OverallDifficulty:5\n[TimingPoints]\n" << timing << "\n[HitObjects]\n0,0,0,1,0\n0,0,4000,1,0\n";
        };
        map("Normal", "0,400,4,1,0,100,1,0");
        map("Slow", "0,400,4,1,0,100,1,0\n4000,600000000000,4,1,0,100,1,0");
        importer.StartScan(folder, root);
        const auto scan = await([&] { return importer.PollScan(); });
        const auto &found = std::get<std::vector<OsuImportDifficulty>>(scan);
        Check(found.size() == 2 && std::ranges::all_of(found, &OsuImportDifficulty::IsReady),
              "A map with a tempo below 15 BPM is converted and playable.");
        importer.StartPlacement({0, 1});
        const auto placed = await([&] { return importer.PollPlacement(); });
        Check(placed.failures.empty() && placed.differences == "Slow: BPM < 15 x 1\n", "Only the difficulty that may differ is named.");
        // Song select focuses the first chosen difficulty that reached Songs.
        const auto firstName = placed.firstPlaced ? placed.firstPlaced->pattern.filename().wstring() : std::wstring{};
        Check(firstName.find(L"[Normal]") != std::wstring::npos && placed.firstPlaced->music.extension() == L".ymm",
              "The placement names the first placed chart and its song's YMM.");
        const auto alert = OsuImportAlert(placed, texts);
        Check(alert && alert->kind == AlertKind::Warning && alert->title == texts.Get("MusicSelect.importDiffersTitle"),
              "A chart that may differ shows a warning.");
        Check(alert->message == texts.Get("MusicSelect.importDiffersMessage") && alert->detail.find(L"Slow:") == 0,
              "The warning says why and names the difficulty.");
        // With a failure in the same import one alert carries both; a cancel alone shows nothing.
        OsuImportResult both{
            .firstPlaced = placed.firstPlaced, .failures = "Hard: broken\n", .differences = placed.differences};
        const auto mixed = OsuImportAlert(both, texts);
        Check(mixed && mixed->kind == AlertKind::Error && mixed->detail.find(L"Hard: broken") == 0, "A failure comes first.");
        Check(mixed->detail.find(L"Slow:") != std::wstring::npos &&
                  mixed->message.find(texts.Get("MusicSelect.importDiffersMessage")) != std::wstring::npos,
              "The failure alert also names the difficulty that may differ.");
        Check(!OsuImportAlert(OsuImportResult{}, texts), "A cancel alone shows no alert.");
        importer.Discard();
    }
    // .osu charts of the song list come in under the names of their files, which the list shows, and only the asked ones.
    // Charts of one audio file are one song, called what the first of them says.
    template <typename Await>
    void CheckListedImport(OsuImport &importer, const Await &await, const std::filesystem::path &source,
                           const std::filesystem::path &root)
    {
        const auto import = [&](std::vector<std::filesystem::path> files)
        {
            importer.StartScan(std::move(files), root);
            const auto scan = await([&] { return importer.PollScan(); });
            Check(std::holds_alternative<std::vector<OsuImportDifficulty>>(scan), "The charts are converted.");
            return std::get<std::vector<OsuImportDifficulty>>(scan);
        };
        const auto map = [&source](const char *file, const char *title, const char *version)
        {
            std::ofstream(source / file) << "osu file format v14\n[General]\nAudioFilename: audio.mp3\nMode: 1\n"
                                            "[Metadata]\nTitle:" << title << "\nTitleUnicode:友\nArtist:Various Artists\n"
                                            "Creator:Author\nVersion:" << version
                                         << "\n[Difficulty]\nSliderMultiplier:1.4\nSliderTickRate:1\nOverallDifficulty:5\n"
                                            "[TimingPoints]\n0,500,4,1,0,100,1,0\n[HitObjects]\n0,0,0,1,0\n";
            return source / file;
        };
        const auto pack = map("a.osu", "Pack 1", "Singer // Song"), other = map("b.osu", "Pack 2", "Hard");
        const auto one = import({pack});
        Check(one.size() == 1 && one.front().IsReady() && one.front().chart->name == "Singer // Song",
              "One chart is one row, by its difficulty name.");
        importer.StartPlacement({0});
        const auto placed = await([&] { return importer.PollPlacement(); });
        Check(placed.Changed() && placed.failures.empty(), placed.failures.c_str());
        const auto listed = SongCatalog{}.Load(root);
        Check(listed.Succeeded() && listed.songs.size() == 1 && listed.PatternCount() == 1, "Only that chart comes.");
        // The song list reads the same names from the file.
        const auto text = ReadWholeFile(pack);
        const auto shown = OsuListReader{}.Read(text.value(), pack);
        const auto &names = std::get<OsuListedChart>(shown.chart.value());
        const auto &song = listed.songs.front();
        Check(song.music.names == names.music.names && song.music.romanizedName == names.music.romanizedName,
              "The song has the title the list shows.");
        Check(song.music.artists == names.music.artists && song.music.artists.front() == "Various Artists",
              "And the artist.");
        Check(song.patterns.front().pattern.name == names.chart.pattern.name, "The chart has its name too.");
        // The whole song: what is there already is said, the rest joins it, whatever title its file gives.
        const auto all = import({pack, other});
        Check(all.size() == 2 && all[0].IsAlreadyImported() && all[1].IsReady(), "The song's card is all its charts.");
        importer.StartPlacement({1});
        const auto rest = await([&] { return importer.PollPlacement(); });
        const auto joined = SongCatalog{}.Load(root);
        Check(rest.failures.empty() && joined.songs.size() == 1 && joined.PatternCount() == 2,
              "The other chart joins the song of its audio.");
        Check(joined.songs.front().music == song.music, "The song keeps the names of the chart that came first.");
        const auto gone = import({source / "gone.osu"});
        Check(gone.size() == 1 && gone.front().Problem() != nullptr, "A file that is gone says so on its row.");
        importer.Discard();
    }
    // The songs of an osu! pack are named by the converter's guess when they are imported, from the list or as a folder,
    // while the list shows what their files say. The folders beside the pack tell how names are written.
    template <typename Await>
    void CheckPackImport(OsuImport &importer, const Await &await, const std::filesystem::path &library,
                         const std::filesystem::path &songs)
    {
        namespace fs = std::filesystem;
        struct Map
        {
            const char *file, *title, *artist, *version, *audio;
            const char *notes = "0,0,0,1,0\n";
            const char *unicode = ""; // More [Metadata] lines.
        };
        const auto write = [](const fs::path &folder, const Map &map)
        {
            std::ofstream(folder / map.file)
                << "osu file format v14\n[General]\nAudioFilename: " << map.audio << "\nMode: 1\n[Metadata]\nTitle:" << map.title
                << "\nArtist:" << map.artist << "\n" << map.unicode << "Creator:Author\nVersion:" << map.version
                << "\n[Difficulty]\nSliderMultiplier:1.4\nSliderTickRate:1\nOverallDifficulty:5\n"
                   "[TimingPoints]\n0,500,4,1,0,100,1,0\n[HitObjects]\n" << map.notes;
            std::ofstream(folder / map.audio, std::ios::binary) << map.audio;
        };
        constexpr const char *blank = "0,0,360000,1,0\n"; // One note after six minutes.
        const auto other = library / "1 Singer - Song", pack = library / "2 Various Artists - Pack";
        const auto set = library / "3 Band - Set";
        for (const auto &folder : {other, pack, set})
            fs::create_directories(folder);
        write(other, {"other.osu", "Song", "Singer", "Oni", "other.mp3", "0,0,0,1,0\n",
                      "TitleUnicode:うた\nArtistUnicode:歌手\n"});
        write(pack, {"a.osu", "Pack", "Various Artists", "Singer // Song", "1.mp3"});
        write(pack, {"b.osu", "Pack", "Various Artists", "Nobody knows", "2.mp3"});
        write(pack, {"c.osu", "Pack", "Various Artists", "Blank", "3.mp3", blank});
        write(pack, {"d.osu", "Pack", "Various Artists", "Singer // Other // Hard", "1.mp3"});
        write(set, {"a.osu", "First", "Band", "Singer // Song", "4.mp3"});
        write(set, {"b.osu", "Second", "Band", "Oni", "5.mp3"});
        write(set, {"c.osu", "Second", "Band", "Blank", "6.mp3", blank});
        const auto files = [&library]
        { return std::distance(fs::recursive_directory_iterator(library), fs::recursive_directory_iterator{}); };
        const auto before = files();

        using Difficulties = std::vector<OsuImportDifficulty>;
        const auto scanned = [&](OsuImportSource source, const fs::path &root)
        {
            importer.StartScan(std::move(source), root);
            const auto scan = await([&] { return importer.PollScan(); });
            Check(std::holds_alternative<Difficulties>(scan), "The charts are converted.");
            return std::get<Difficulties>(scan);
        };
        const auto labels = [](const Difficulties &rows)
        {
            std::string text;
            for (const auto &row : rows)
                text += (row.IsReady() ? row.chart->Label() : *row.Problem()) + "|";
            return text;
        };
        const auto placed = [&](std::vector<std::size_t> chosen, const fs::path &root)
        {
            importer.StartPlacement(std::move(chosen));
            const auto result = await([&] { return importer.PollPlacement(); });
            Check(result.Changed() && result.failures.empty(), result.failures.c_str());
            return std::pair{result, SongCatalog{}.Load(root)};
        };

        // The list shows the file's names.
        const auto text = ReadWholeFile(pack / "a.osu");
        const auto shown = OsuListReader{}.Read(text.value(), pack / "a.osu");
        Check(std::get<OsuListedChart>(shown.chart.value()).music.names.front() == "Pack", "The list does not guess.");

        // One chart: its own names, also when the song's first chart is called otherwise.
        const auto one = scanned(std::vector{pack / "d.osu"}, songs / "one");
        Check(labels(one) == "Hard|", "One chart needs no song beside its name.");
        const auto [oneResult, oneSong] = placed({0}, songs / "one");
        Check(oneSong.songs.size() == 1 && oneSong.songs.front().music.names.front() == "Other",
              "A chart imported alone names the song after itself.");
        Check(oneResult.firstPlaced && oneResult.firstPlaced->pattern == oneSong.songs.front().patterns.front().patternPath,
              "The list can move to it.");

        // The whole card: charts of one audio are one song, called what the first of them says.
        const auto card = scanned(std::vector{pack / "a.osu", pack / "d.osu"}, songs / "card");
        Check(labels(card) == "うた [Pack]|Other [Hard]|", "Charts of differently named songs show their song.");
        const auto cardSongs = placed({0, 1}, songs / "card").second;
        Check(cardSongs.songs.size() == 1 && cardSongs.PatternCount() == 2, "They are one song.");
        const auto &cardMusic = cardSongs.songs.front().music;
        Check(cardMusic.names.front() == "うた" && cardMusic.romanizedName == "Song", "The first chart names the song.");
        Check(cardMusic.artists.front() == "歌手" && cardMusic.romanizedArtist == "Singer", "And its artist.");

        // The pack's folder: a chart whose song nothing tells keeps the file's names, and the blank one stays out.
        const auto whole = scanned(pack, songs / "folder");
        Check(labels(whole) == "うた [Pack]|Pack [Nobody knows]|Other [Hard]|", "The blank chart is no row.");
        const auto [wholeResult, wholeSongs] = placed({0, 1, 2}, songs / "folder");
        Check(wholeSongs.songs.size() == 2 && wholeSongs.PatternCount() == 3, "Two audio files are two songs.");
        Check(wholeResult.firstPlaced && wholeResult.firstPlaced->music.filename() == L"Song.ymm",
              "The first chart that was placed is told, by its new name in Latin letters.");
        const auto unknown = std::ranges::find_if(wholeSongs.songs, [](const auto &song) { return song.music.names.front() == "Pack"; });
        Check(unknown != wholeSongs.songs.end() && unknown->music.artists.front() == "Various Artists",
              "What nothing tells keeps the pack's names.");

        // A folder of several songs that is no pack keeps every name, and its blank chart stays out as well.
        const auto songsOfSet = scanned(set, songs / "set");
        Check(labels(songsOfSet) == "First [Singer // Song]|Second [Oni]|", "A folder that is no pack is not guessed.");
        importer.Discard();

        // Without either of the converter's programs every difficulty says that it cannot be imported, and none is offered.
        const auto programs = InstallTestAssets().UserAssetRoot() / "Submodules";
        for (const char *const missing : {"OsuPackNames.exe", "OsuTaikoConverter.exe"})
        {
            const auto folder = songs / missing;
            fs::create_directories(folder);
            for (const char *const program : {"OsuPackNames.exe", "OsuTaikoConverter.exe"})
                if (std::string_view(program) != missing)
                    fs::copy_file(programs / program, folder / program);
            OsuImport without{folder};
            without.StartScan(pack, songs / "without");
            const auto scan = await([&] { return without.PollScan(); });
            const auto &rows = std::get<Difficulties>(scan);
            Check(rows.size() == 4 && std::ranges::all_of(rows, [](const auto &row) { return row.Problem() && !row.Problem()->empty(); }),
                  "A missing program is told on every row.");
            Check(!fs::exists(songs / "without"), "And nothing reaches Songs.");
        }

        // Cancel while the folders beside the pack are read. A file whose head does not end is read whole, so these keep
        // the converter busy for as long as the test needs; they are one file under many names.
        constexpr int libraryFolders = 100;
        constexpr std::size_t longFile = 32 * 1024 * 1024;
        const auto longName = library / "long.osu";
        std::ofstream(longName, std::ios::binary) << "osu file format v14\n[Editor]\nBookmarks: " << std::string(longFile, '1');
        for (int folder = 0; folder < libraryFolders; ++folder)
        {
            const auto path = library / ("more " + std::to_string(folder));
            fs::create_directory(path);
            fs::create_hard_link(longName, path / "long.osu");
        }
        importer.StartScan(pack, songs / "cancelled");
        std::vector<std::size_t> foldersRead;
        await([&]() -> std::optional<bool>
              {
                  const auto progress = importer.Progress();
                  const bool reading = progress && progress->current == library.filename().native();
                  if (!reading)
                      return std::nullopt;
                  Check(progress->total == libraryFolders + 3 && progress->done <= progress->total, "It counts the folders.");
                  if (foldersRead.empty() || foldersRead.back() != progress->done)
                      foldersRead.push_back(progress->done);
                  return foldersRead.size() == 3 ? std::optional{true} : std::nullopt;
              });
        Check(std::ranges::is_sorted(foldersRead), "The progress moves on while the folders are read.");
        const auto asked = std::chrono::steady_clock::now();
        importer.Cancel();
        const auto cancelled = await([&] { return importer.PollScan(); });
        Check(std::holds_alternative<OsuScanCancelled>(cancelled), "A cancel while names are read lists nothing.");
        Check(std::chrono::steady_clock::now() - asked < std::chrono::seconds{2}, "And it does not wait for the reading.");
        importer.Discard();
        Check(!fs::exists(songs / "cancelled") && files() == before + libraryFolders * 2 + 1,
              "Nothing reached Songs, and no import wrote into the osu! folders.");
    }
    void TestConverterProcess()
    {
        namespace fs = std::filesystem;
        const auto directory =
            fs::temp_directory_path() /
            (L"YOUMU-import-test-한글 " + std::to_wstring(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directory(directory);
        const auto cleanup = [](fs::path *path)
        {
            std::error_code ignored;
            fs::remove_all(*path, ignored);
            delete path;
        };
        const auto guard = std::unique_ptr<fs::path, decltype(cleanup)>(new fs::path(directory), cleanup);
        const auto source = directory / L"123 Artist - Song", root = directory / L"Songs";
        fs::create_directory(source);
        const auto map = [&](const char *file, const char *version, const int mode, const char *objects)
        {
            std::ofstream(source / file) << "osu file format v14\n[General]\nAudioFilename: audio.mp3\nMode: " << mode
                                         << "\n[Metadata]\nTitle:Song\nArtist:Artist\nCreator:Author\nVersion:" << version
                                         << "\n[Difficulty]\nSliderMultiplier:1.4\nSliderTickRate:1\nOverallDifficulty:5\n"
                                            "[Events]\n0,0,\"bg.png\",0,0\n"
                                            "[TimingPoints]\n0,500,4,1,0,100,1,0\n[HitObjects]\n"
                                         << objects;
        };
        constexpr const char *oneNote = "0,0,0,1,0\n";
        // GAME-06: the converter skips the note inside the first spinner and the spinner that starts at its end
        // (end = start), so the Client's overlap rule leaves nothing to warn about: 5 objects, 2 skipped, 3 created.
        constexpr const char *occupiedStarts = "0,0,0,1,0\n0,0,500,8,0,1500\n0,0,1000,1,0\n0,0,1500,8,0,2500\n"
                                               "0,0,3000,1,0\n";
        constexpr std::size_t occupiedStartsRows = 4; // two notes and one spinner's head and tail
        map("a [Oni].osu", "Oni", 1, oneNote);
        map("b [Hard].osu", "Hard", 1, occupiedStarts);
        map("c [Standard].osu", "Standard", 0, oneNote);
        std::ofstream(source / "audio.mp3", std::ios::binary) << "audio fixture";
        std::ofstream(source / "bg.png", std::ios::binary) << "image fixture";
        const auto sourceFiles = [&]
        {
            return static_cast<std::size_t>(std::distance(fs::recursive_directory_iterator(source), {}));
        };
        Check(sourceFiles() == 5, "Fixture folder holds three maps, the audio and the image.");
        const BuiltInAssets assets = InstallTestAssets();
        OsuImport importer{assets};
        const auto await = [&](const auto &poll)
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{30};
            while (std::chrono::steady_clock::now() < deadline)
            {
                if (auto result = poll())
                    return *result;
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            throw std::runtime_error("Converter process did not finish.");
        };
        using Difficulties = std::vector<OsuImportDifficulty>;
        importer.StartScan(source, root);
        const auto scan = await([&] { return importer.PollScan(); });
        Check(std::holds_alternative<Difficulties>(scan), "The folder is scanned.");
        const auto &listed = std::get<Difficulties>(scan);
        Check(listed.size() == 3, "Every .osu of the folder is listed.");
        const auto &oni = listed[0].chart;
        Check(listed[0].IsReady() && oni,
              "Taiko difficulties are converted, checked and offered with their own names.");
        Check(oni && oni->name == "Oni" && oni->maker == "Author",
              "Taiko difficulties are converted, checked and offered with their own names.");
        Check(listed[1].IsReady(),
              "Taiko difficulties are converted, checked and offered with their own names.");
        const auto *rejected = listed[2].Problem();
        Check(rejected && !rejected->empty() && !listed[2].chart,
              "A difficulty the converter rejects is listed with the converter's reason.");
        Check(!fs::exists(root) && sourceFiles() == 5,
              "A scan writes neither into Songs nor into the osu! song folder.");
        importer.StartPlacement({0});
        const auto first = await([&] { return importer.PollPlacement(); });
        Check(first.failures.empty() && first.Changed(), first.failures.c_str());
        Check(first.firstPlaced && first.firstPlaced->pattern.filename() == L"Song [Oni].ymp" &&
                  first.firstPlaced->music.filename() == L"Song.ymm",
              "The placement names the chart it placed and its song's YMM.");
        TextCatalog alertTexts("Client/Texts/Languages");
        Check(first.differences.empty() && !OsuImportAlert(first, alertTexts),
              "A difficulty that converts as it is says nothing.");
        // The song folder is named by four characters of the Title and the audio's SHA-256; the files after the Title.
        const auto song = root / ("Song" + ChartBytesHash("audio fixture").value());
        Check(fs::exists(song / "Music/Song.ymm") && fs::exists(song / "Music/Song.mp3") &&
                  fs::exists(song / "Chart/Author - Oni/Song [Oni].ymp"),
              "The Client names and places the music, the chart pair and the background.");
        Check(fs::exists(song / "Chart/Author - Oni/Song [Oni].yme") && fs::exists(song / "BG/bg.png"),
              "The Client names and places the music, the chart pair and the background.");
        Check(!fs::exists(song / "Chart/Author - Hard") && sourceFiles() == 5,
              "Only the chosen difficulty is placed, and the osu! song folder stays as it was.");
        const auto catalog = SongCatalog{}.Load(root);
        Check(catalog.Succeeded() && catalog.songs.size() == 1 && catalog.PatternCount() == 1,
              "The bundled converter process and the Client placement must produce a complete catalog entry.");
        const auto &convertedPattern = catalog.songs.front().patterns.front().pattern;
        Check(convertedPattern.judgementLevel == JudgeLevel{34.28},
              "An OD 5 import must retain hundredth precision and select the nearest GOOD window.");
        const AccuracyRange convertedRange("Imported.OD5", convertedPattern.judgementLevel);
        Check(convertedRange.HalfWindow(JudgementGrade::Good) == RhythmDuration{79'492},
              "The Client must read the imported level as a 79.492 ms GOOD half-window.");
        Check(convertedRange.Evaluate({}, RhythmTime{79'492}).grade == JudgementGrade::Good &&
                  convertedRange.Evaluate({}, RhythmTime{79'493}).grade == JudgementGrade::Bad,
              "The saved level must control the Client's actual GOOD boundary.");
        // A second scan sees the placed difficulty; the other one joins the same song folder.
        importer.StartScan(source, root);
        const auto again = await([&] { return importer.PollScan(); });
        const auto &offered = std::get<Difficulties>(again);
        Check(offered[0].IsAlreadyImported() && offered[1].IsReady(),
              "A difficulty whose chart set exists is reported instead of offered.");
        importer.StartPlacement({0, 1});
        const auto second = await([&] { return importer.PollPlacement(); });
        Check(second.Changed() && !second.failures.empty(),
              "Placing an existing chart set fails for that difficulty only and says so.");
        const auto merged = SongCatalog{}.Load(root);
        Check(merged.Succeeded() && merged.songs.size() == 1 && merged.PatternCount() == 2,
              "Another difficulty with the same audio joins the existing song.");
        const auto &mergedPatterns = merged.songs.front().patterns;
        const auto hard = std::ranges::find_if(mergedPatterns, [](const auto &entry) { return entry.pattern.name == "Hard"; });
        Check(hard != mergedPatterns.end() && hard->pattern.notes.size() == occupiedStartsRows,
              "A map whose objects start where earlier ones are imports with those objects skipped.");
        CheckSlowTempoImport(importer, await, directory, alertTexts);
        const auto listedSource = directory / "Listed";
        fs::create_directory(listedSource);
        fs::copy_file(source / "audio.mp3", listedSource / "audio.mp3");
        CheckListedImport(importer, await, listedSource, directory / "ListedSongs");
        Check(std::distance(fs::recursive_directory_iterator(listedSource), {}) == 3,
              "An import from the list writes nothing beside the .osu files either.");
        CheckPackImport(importer, await, directory / "Library", directory / "PackSongs");
        importer.StartScan(directory / "missing", root);
        const auto missing = await([&] { return importer.PollScan(); });
        Check(std::holds_alternative<std::string>(missing) && !std::get<std::string>(missing).empty(), "An unreadable folder fails the scan with a reason.");
        importer.Discard();
        Check(!importer.Busy(), "A finished import holds no job.");
        // Risk report item 9: Cancel ends the running converter, lists nothing and leaves Songs as it was.
        {
            const auto before = SongCatalog{}.Load(root).PatternCount();
            importer.StartScan(source, root);
            Check(importer.Progress().has_value(), "A running scan reports its progress.");
            importer.Cancel();
            const auto cancelled = await([&] { return importer.PollScan(); });
            Check(std::holds_alternative<OsuScanCancelled>(cancelled), "A cancelled scan lists nothing.");
            importer.Discard();
            Check(!importer.Busy() && !importer.Progress() && SongCatalog{}.Load(root).PatternCount() == before,
                  "A cancelled scan holds no job and changes nothing in Songs.");
            // Cancel in the very frame the scan ended: its list has not been taken yet, and does not open.
            importer.StartScan(source, root);
            const auto finished = [&importer] {
                const auto progress = importer.Progress();
                return progress && progress->total != 0 && progress->done == progress->total;
            };
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{60};
            while (!finished() && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            Check(finished(), "The scan converts every map.");
            importer.Cancel();
            const auto late = await([&] { return importer.PollScan(); });
            Check(std::holds_alternative<OsuScanCancelled>(late), "A scan cancelled as it ends lists nothing.");
            importer.Discard();
        }
    }
    // What a node shows: the colour its sprite draws at this moment and where it is.
    std::array<float, 8> Look(Visual2DNode &node)
    {
        const auto *sprite = node.GetComponent<SpriteVisualComponent>();
        if (!sprite) throw std::runtime_error("Node without a sprite: " + node.Name());
        std::vector<DrawPacket> packets;
        sprite->AppendDrawPackets(packets);
        const auto colour = packets.empty() ? Color{0, 0, 0, 0} : packets.front().color;
        const auto bounds = node.BoundsInCanvas();
        return {colour.red, colour.green, colour.blue, colour.alpha, bounds.x, bounds.y, bounds.width, bounds.height};
    }
    // Presses `at` through the view's own pointer routing, as a real mouse does: the button goes down in
    // one frame and comes up in the next. The list's shade and sheet look the same while it is held and
    // after it is let go.
    void PressOverList(MusicSelectView &view, Visual2DNode &shade, Visual2DNode &sheet, const Point at,
                       const char *held, const char *released)
    {
        const auto shadeLook = Look(shade);
        const auto sheetLook = Look(sheet);
        const auto unchanged = [&] { return Look(shade) == shadeLook && Look(sheet) == sheetLook; };
        InputState input;
        InputStateTestAccess::Mouse(input, at, 0);
        InputStateTestAccess::Button(input, true);
        static_cast<void>(view.Update(input, 0));
        Check(unchanged(), held);
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Mouse(input, at, 0);
        InputStateTestAccess::Button(input, false);
        static_cast<void>(view.Update(input, 0));
        Check(unchanged(), released);
    }
    // User report 2026-11-25: pressing the osu! import list anywhere but a check box turned the whole
    // background blue, and the favourites editor had the same shade. A press that misses every control
    // of such a list lands on the full-screen shade behind it, and it does nothing: the shade and the
    // list's sheet keep their colour and size, and the list stays open. `list` is the node name prefix
    // ("OsuImport", "Favorites"); `gaps` adds places inside the list that are not controls.
    void PressOutsideListControls(MusicSelectView &view, Visual2DCanvas &canvas, const std::string &list,
                                  const std::vector<Point> &gaps = {})
    {
        const auto need = [&](const char *part) -> Visual2DNode &
        { return Need(Find(canvas.Root(), list + part), "A part of the list is missing."); };
        auto &shade = need(".Overlay");
        auto &sheet = need(".Panel");
        const auto screen = shade.BoundsInCanvas();
        const auto panel = sheet.BoundsInCanvas();
        std::vector<Point> misses{
            Point{screen.x + 10, screen.y + 10},            // The dim screen around the list.
            Point{panel.x + 8, panel.y + panel.height / 2}, // The sheet's margin.
            Centre(need(".Title"))};                        // The title.
        misses.insert(misses.end(), gaps.begin(), gaps.end());
        for (const auto at : misses)
        {
            PressOverList(view, shade, sheet, at,
                          "A held press outside a list's controls leaves its shade and sheet as they were.",
                          "A press outside a list's controls leaves its shade and sheet as they were.");
            Check(shade.IsVisible(), "A press outside a list's controls does not close it.");
        }
    }
    void PressOutsideOsuImportControls(MusicSelectView &view, Visual2DCanvas &canvas)
    {
        const auto need = [&](const char *name) -> Visual2DNode & { return Need(Find(canvas.Root(), name), name); };
        const auto row = need("OsuImport.Difficulty.0").BoundsInCanvas();
        PressOutsideListControls(view, canvas, "OsuImport", {Point{row.x + row.width / 2, row.y - 2.5F}}); // Under the first row.
        Check(need("OsuImport.Check.0").GetComponent<TextVisualComponent>()->Text() == L"✓",
              "A press outside the import list's controls changes no check.");
        // The whole name cell is the check box's hit area too: a click selects its row and turns its check.
        const auto checkText = [&] { return std::wstring(need("OsuImport.Check.0").GetComponent<TextVisualComponent>()->Text()); };
        PressOverList(view, need("OsuImport.Overlay"), need("OsuImport.Panel"), Centre(need("OsuImport.Difficulty.0")),
                      "Holding a name cell leaves the shade as it was.", "Clicking a name cell leaves the shade as it was.");
        Check(checkText().empty(), "Clicking a ready difficulty's name cell unchecks it.");
        const auto name = need("OsuImport.Difficulty.0").BoundsInCanvas();
        PressOverList(view, need("OsuImport.Overlay"), need("OsuImport.Panel"), {name.x + name.width - 4, name.y + 4},
                      "Holding a name cell's far corner leaves the shade as it was.",
                      "Clicking a name cell's far corner leaves the shade as it was.");
        Check(checkText() == L"✓", "Anywhere on the name cell, up to its far corner, checks it again.");
    }
    // The difficulty list: only convertible difficulties can be checked, a selected failure
    // explains itself, and the answer is delivered exactly once.
    void TestOsuImportPanel()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/osu-import-panel-unused.ini", assets);
        SongSelectionState state;
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals, state, CreateSongSelectRole(SongSelectPurpose::Editor)->Features(), texts, options, skinSelection, theme,
            PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas) throw std::runtime_error("Import list Canvas missing.");
        using Difficulty = OsuImportDifficulty;
        const auto difficulties = [] {
            std::vector<OsuImportDifficulty> rows(3);
            rows[0] = {"a.osu", Difficulty::Chart{"Oni", "Author"}, Difficulty::Ready{}};
            rows[1] = {"b.osu", Difficulty::Chart{"Hard", "Author"}, Difficulty::AlreadyImported{}};
            rows[2] = {L"c [표준].osu", std::nullopt, Difficulty::Failed{"Unsupported mode"}};
            return rows;
        };
        InputState none;
        const auto node = [&](const std::string &name) -> Visual2DNode &
        {
            auto *found = Find(canvas->Root(), name);
            if (!found) throw std::runtime_error("Import list control missing: " + name);
            return *found;
        };
        const auto click = [&](const std::string &name)
        {
            Click(*canvas, node(name));
            Check(!view.Update(none, 0), "The import list consumes its own actions.");
        };
        const auto label = [&](const std::string &name) { return node(name).GetComponent<TextVisualComponent>()->Text(); };
        view.OpenOsuImportPanel(L"123 Artist - Song", difficulties());
        Check(node("OsuImport.Overlay").IsVisible() && label("OsuImport.Folder") == L"123 Artist - Song",
              "The list opens over song select and names the osu! song folder.");
        Check(label("OsuImport.Check.0") == L"✓" && node("OsuImport.Check.0").IsEnabled() &&
              !node("OsuImport.Check.1").IsEnabled(),
              "Difficulties that can be imported start checked; the others cannot be checked.");
        Check(!node("OsuImport.Check.2").IsEnabled(),
              "Difficulties that can be imported start checked; the others cannot be checked.");
        Check(label("OsuImport.Difficulty.0").starts_with(L"Oni") &&
                  label("OsuImport.Difficulty.1").find(texts.Get("OsuImport.exists")) != std::wstring::npos &&
                  label("OsuImport.Difficulty.2").starts_with(L"c [표준].osu"),
              "Rows show the chart's own name, or the file name when nothing was converted.");
        PressOutsideOsuImportControls(view, *canvas);
        click("OsuImport.Difficulty.2");
        Check(label("OsuImport.Status") == L"Unsupported mode", "A selected failure shows the converter's reason.");
        Check(label("OsuImport.Check.2").empty() && label("OsuImport.Check.0") == L"✓",
              "A failed difficulty's name cell selects it but cannot check it.");
        click("OsuImport.Check.0");
        Check(label("OsuImport.Check.0").empty() && !node("OsuImport.Import").IsEnabled(),
              "Import needs at least one checked difficulty.");
        click("OsuImport.Check.0");
        Check(!view.TakeOsuImportChoice(), "Editing the checks is not an answer.");
        click("OsuImport.Import");
        const auto imported = view.TakeOsuImportChoice();
        const auto *chosen = imported ? std::get_if<OsuImportChosen>(&*imported) : nullptr;
        Check(chosen && chosen->indices == std::vector<std::size_t>{0},
              "Import answers with the checked difficulties and closes the list.");
        Check(!node("OsuImport.Overlay").IsVisible(),
              "Import answers with the checked difficulties and closes the list.");
        Check(!view.TakeOsuImportChoice(), "The answer is delivered once.");
        // Esc cancels, but only after the keys that were down when the list opened are released.
        view.OpenOsuImportPanel(L"folder", difficulties());
        InputState escape;
        InputStateTestAccess::Key(escape, VK_ESCAPE, true);
        Check(!view.Update(escape, 0) && node("OsuImport.Overlay").IsVisible(),
              "A key held while the list opens does not answer it.");
        static_cast<void>(view.Update(none, 0));
        Check(!view.Update(escape, 0) && !node("OsuImport.Overlay").IsVisible(),
              "Esc cancels the list without reaching song select.");
        const auto cancelled = view.TakeOsuImportChoice();
        Check(cancelled && std::holds_alternative<OsuImportCancelled>(*cancelled), "Cancel imports nothing.");
        // Charts of several songs show their song, since a pack's charts may all have the pack's name.
        view.OpenOsuImportPanel(L"pack", {{"a.osu", Difficulty::Chart{"Pack", "Author", "Song"}, Difficulty::Ready{}}});
        Check(label("OsuImport.Difficulty.0") == L"Song [Pack]  ·  Author", "A row of a pack names the song too.");
        // Hiding song select with the list open also ends the import.
        view.OpenOsuImportPanel(L"folder", difficulties());
        view.SetVisible(false);
        const auto hidden = view.TakeOsuImportChoice();
        Check(hidden && std::holds_alternative<OsuImportCancelled>(*hidden), "A list closed with its screen counts as Cancel.");
        view.Shutdown();
        Check(visuals.CanvasCount() == 0, "The import list releases the view Canvas.");
    }
    // Counts what the view's keyboard router asks of the window's text input host.
    class CountingHost final : public ITextInputHost
    {
      public:
        int activations{}, deactivations{};
        bool active{};
        void Activate() noexcept override { ++activations; active = true; }
        void Deactivate() noexcept override { ++deactivations; active = false; }
        void CancelComposition() noexcept override {}
        void SetCompositionArea(TextInputArea) noexcept override {}
        std::optional<std::wstring> ReadClipboardText() override { return std::nullopt; }
        bool WriteClipboardText(std::wstring_view) noexcept override { return true; }
        std::optional<double> CaretBlinkSeconds() const noexcept override { return std::nullopt; }
        DoubleClickSettings DoubleClick() const noexcept override { return {}; }
    };
    // Leaving song selection (EndScene hides the view) with a focused field detaches the IME once, so play
    // records no text events.
    void TestFocusLeavesWithScene(ScreenVisual2DManager &visuals, SongSelectionState &selection, TextCatalog &texts,
                                  OptionSettings &options, EngineServices services)
    {
        CountingHost host;
        services.textInput = &host;
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        // On the heap: tests keep their stack small (Debug borrow checks make views larger).
        const auto viewOwner = std::make_unique<MusicSelectView>(
            visuals, selection, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts, options,
            skinSelection, theme, PlayRecordDatabasePath(assets.ExecutableDirectory()));
        MusicSelectView &view = *viewOwner;
        view.Initialize(services);
        static_cast<void>(view.Update({}, 0));
        Check(host.activations == 1 && host.active, "Song select opens with its search focused and the IME attached.");
        view.SetVisible(false);
        Check(host.deactivations == 1 && !host.active, "Hiding the scene with a focused field detaches the IME once.");
        static_cast<void>(view.Update({}, 0));
        Check(host.activations == 1 && !host.active, "A hidden scene does not take the keyboard back.");
        view.SetVisible(true);
        static_cast<void>(view.Update({}, 0));
        Check(host.activations == 2 && host.active, "Returning to the scene focuses the search again.");
        view.SetVisible(false);
        view.Shutdown();
        Check(host.deactivations == 2, "Shutdown after the blur detaches nothing again.");
    }
    void TestDifficultyClick(ScreenVisual2DManager &visuals, SongSelectionState &selection,
                             TextCatalog &texts, OptionSettings &options,
                             const EngineServices &services)
    {
        for (const auto purpose : {SongSelectPurpose::Gameplay, SongSelectPurpose::Editor})
        {
            selection.SelectVisibleSong(0);
            selection.SelectPattern(0);
            const BuiltInAssets assets = InstallTestAssets();
            SkinSetSelection skinSelection{assets};
            const UiFonts fonts{assets};
            const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            const UiTheme &theme = *themeOwner;
            const auto clickableOwner = std::make_unique<MusicSelectView>(visuals, selection, CreateSongSelectRole(purpose)->Features(), texts, options, skinSelection, theme,
                PlayRecordDatabasePath(assets.ExecutableDirectory()));
            auto &clickable = *clickableOwner;
            clickable.Initialize(services);
            auto *canvas = visuals.FindCanvas(purpose == SongSelectPurpose::Gameplay ? 2 : 3);
            if (!canvas)
                throw std::runtime_error("Clickable selection Canvas missing.");
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                const auto *difficulty = Find(canvas->Root(), "Difficulty.1");
                if (!difficulty)
                    throw std::runtime_error("Clickable difficulty missing.");
                Click(*canvas, *difficulty);
                InputState noKeys;
                if (attempt == 0)
                {
                    Check(!clickable.Update(noKeys, 0) && selection.PatternIndex() == 1,
                          "The first click on a difficulty only selects it.");
                    difficulty = Find(canvas->Root(), "Difficulty.1");
                    if (!difficulty)
                        throw std::runtime_error("Selected difficulty missing.");
                    Click(*canvas, *difficulty);
                }
                Check(Asks<SongSelectCommand::Launch>(clickable.Update(noKeys, 0)) && selection.PatternIndex() == 1,
                      "Clicking the selected difficulty starts it.");
                Check(!clickable.Update(noKeys, 0),
                      "A difficulty click must emit the launch command only once.");
            }
            if(purpose==SongSelectPurpose::Editor)
            {
                Check(!Find(canvas->Root(),"GameModeSelect"),"Editor selection retains its existing footer scope.");
                const auto *optionsButton=Find(canvas->Root(),"OptionSelect");
                if(!optionsButton)throw std::runtime_error("Editor global options button is missing.");
                Click(*canvas,*optionsButton);InputState input;static_cast<void>(clickable.Update(input,.2));
                static_cast<void>(clickable.Update(input,.2));
                Check(Find(canvas->Root(),"Options.Panel")->IsVisible(),"Editor footer still opens its global settings.");
            }
            clickable.Shutdown();
        }
    }
    void TestMetadataLines()
    {
        for (const auto purpose : {SongSelectPurpose::Gameplay, SongSelectPurpose::Editor})
        {
            Renderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280, 720});
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1280, 720}};
            TextCatalog texts("Client/Texts/Languages");
            const BuiltInAssets assets = InstallTestAssets();
            OptionSettings options("build/metadata-lines-unused.ini", assets);
            SongSelectionState state;
            SongCatalogEntry song;
            song.music.names = {"Angel Dream", "", "天使の夢", "천사의 꿈", "Alias four", "Alias five"};
            song.music.artists = {"Artist A", "Artist B", "Artist C", "Artist D", "Artist E"};
            song.patterns.resize(2);
            song.patterns[0].pattern.makers = {PatternMaker{"Maker A"}, PatternMaker{"Maker B"}, PatternMaker{"Maker C"}, PatternMaker{"Maker D"}};
            song.patterns[1].pattern.makers = {PatternMaker{"Other maker"}};
            EditCatalog(state, [&](auto &catalog) { catalog.songs.push_back(song); });
            for (int i = 0; i < 20; ++i)
            {
                SongCatalogEntry other;
                other.music.names = {"Other " + std::to_string(i)};
                other.patterns.resize(1);
                EditCatalog(state, [&](auto &catalog) { catalog.songs.push_back(std::move(other)); });
            }
            SkinSetSelection skinSelection{assets};
            const UiFonts fonts{assets};
            const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            const UiTheme &theme = *themeOwner;
            const auto viewOwner = std::make_unique<MusicSelectView>(visuals, state, CreateSongSelectRole(purpose)->Features(), texts, options, skinSelection, theme,
                PlayRecordDatabasePath(assets.ExecutableDirectory()));
            auto &view = *viewOwner;
            view.Initialize({meshes, textRendering, renderer, audio, windowSize});
            auto *canvas = visuals.FindCanvas(1);
            if (!canvas) throw std::runtime_error("Metadata-lines Canvas missing.");
            const auto field = [&](Visual2DNode &parent, const char *name) -> std::wstring_view
            {
                auto *node = Find(parent, name);
                if (!node) throw std::runtime_error("Metadata field missing.");
                auto *component = node->GetComponent<TextVisualComponent>();
                if (!component) throw std::runtime_error("Metadata text component missing.");
                return component->Text();
            };
            Check(field(canvas->Root(), "SelectedSong") == L"Angel Dream" &&
                      field(canvas->Root(), "SelectedArtist") == L"Artist A" &&
                      field(canvas->Root(), "SelectedCreator") == L"Maker A",
                  "Song details show only the representative name, artist and maker, one line each.");
            auto *card = Find(canvas->Root(), "Song.0");
            auto *content = Find(canvas->Root(), "SongContent");
            if (!card || !content) throw std::runtime_error("Metadata song card missing.");
            Check(field(*card, "Title") == L"Angel Dream" && field(*card, "Artist") == L"Artist A",
                  "Song cards show the same representative names as the detail view.");
            const auto captionBounds = Find(*card, "Title")->BoundsInCanvas();
            const Point point{captionBounds.x + 5, captionBounds.y + captionBounds.height / 2};
            const float originalY = content->Bounds().y;
            InputState input;
            InputStateTestAccess::Key(input, VK_LCONTROL, true);
            InputStateTestAccess::Key(input, 'O', true);
            static_cast<void>(view.Update(input, .3));
            input = {};
            InputStateTestAccess::Mouse(input, point, -1);
            static_cast<void>(view.Update(input, .3));
            Check(content->Bounds().y != originalY, "The wheel beside the open options drawer scrolls the list.");
            input = {};
            InputStateTestAccess::Mouse(input, point, 1);
            static_cast<void>(view.Update(input, .3));
            Check(content->Bounds().y == originalY, "A turn back returns it.");
            input = {};
            InputStateTestAccess::Key(input, VK_LCONTROL, true);
            InputStateTestAccess::Key(input, 'O', true);
            static_cast<void>(view.Update(input, .3));
            input = {};
            static_cast<void>(view.Update(input, .3));
            input = {};
            InputStateTestAccess::Mouse(input, point, -1);
            static_cast<void>(view.Update(input, 0));
            Check(content->Bounds().y != originalY, "Wheeling over a card caption scrolls the song list.");
            state.SelectPattern(1);
            view.RefreshSelectionPresentation();
            Check(field(canvas->Root(), "SelectedCreator") == L"Other maker",
                  "Changing the pattern refreshes its maker.");
            EditCatalog(state, [&](auto &catalog) { catalog.songs.clear(); });
            view.RebuildVisibleSongs();
            Check(field(canvas->Root(), "SelectedSong").empty() && field(canvas->Root(), "SelectedArtist").empty() &&
                      field(canvas->Root(), "SelectedCreator").empty(),
                  "An empty catalog leaves the detail column empty.");
            Check(field(canvas->Root(), "NoSongs") == L"NO DIFFICULTIES", "A loaded empty catalog keeps its one line.");
            state.SetCatalogLoading(true);
            view.RebuildVisibleSongs();
            Check(Find(canvas->Root(), "NoSongs") == nullptr, "The first catalog load shows no line.");
            state.SetCatalogLoading(false);
            view.RebuildVisibleSongs();
            view.Shutdown();
        }
    }
    // The shared alert's overlay entry: visible while the alert is open (the engine layer hides it on close).
    Visual2DNode *AlertEntry(Visual2DCanvas &canvas)
    {
        auto *scrim = Find(canvas.Root(), "Alert.Overlay");
        return scrim != nullptr ? scrim->Parent() : nullptr;
    }
    // Whether the node and every ancestor are visible (a closed engine dialog hides its layer entry).
    bool ShownNode(const Visual2DNode *node)
    {
        for (; node != nullptr; node = node->Parent())
            if (!node->IsVisible()) return false;
        return true;
    }
    // One Update with what the window records while a field has the focus: the text replaced, then a key.
    void TypeIntoFocusedField(MusicSelectView &view, std::wstring_view value, std::optional<int> last,
                              std::vector<TextInputEvent> before = {})
    {
        InputState input;
        InputStateTestAccess::Begin(input);
        for (auto &event : before)
            InputStateTestAccess::Text(input, std::move(event));
        if (before.empty())
        {
            InputStateTestAccess::Text(input, TextInputEvent{TextInputEvent::EditKey{'A', true, false, false}});
            InputStateTestAccess::Text(input, TextInputEvent{TextInputEvent::EditKey{VK_DELETE, false, false, false}});
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                char32_t code = value[i];
                const bool pair = code >= 0xD800 && code <= 0xDBFF && i + 1 < value.size();
                if (pair)
                    code = 0x10000 + ((code - 0xD800) << 10) + (static_cast<char32_t>(value[++i]) - 0xDC00);
                InputStateTestAccess::Text(input, TextInputEvent{TextInputEvent::Character{code}});
            }
        }
        if (last)
            InputStateTestAccess::Text(input, TextInputEvent{TextInputEvent::EditKey{static_cast<std::uint16_t>(*last),
                                                                                    false, false, false}});
        Check(!view.Update(input, 0), "Favorite names never emit scene commands.");
    }
    // Create or rename asks in the engine name dialog: its field takes the focus, Enter takes the name, Escape cancels.
    void FavoriteNameDialog(MusicSelectView &view, Visual2DCanvas &canvas, const char *action, std::wstring value, bool cancel = false)
    {
        auto *button = Find(canvas.Root(), action);
        if (!button) throw std::runtime_error("Favorite name action missing.");
        Click(canvas, *button);
        InputState none;
        Check(!view.Update(none, 0), "Favorite names never emit scene commands.");
        const auto *dialog = Find(canvas.Root(), "Favorites.Name.Overlay");
        Check(ShownNode(dialog), "Create and rename ask in the engine name dialog.");
        TypeIntoFocusedField(view, value, cancel ? VK_ESCAPE : VK_RETURN);
        Check(!ShownNode(dialog) && ShownNode(Find(canvas.Root(), "Favorites.Overlay")),
              "Enter or Escape closes only the name dialog.");
    }
    // A name the folders refuse keeps the dialog open with the reason; an IME composition's Enter is the IME's.
    void FavoriteNameRefusals(MusicSelectView &view, Visual2DCanvas &canvas, const std::wstring &taken)
    {
        Click(canvas, *Find(canvas.Root(), "Favorites.Create"));
        InputState none;
        static_cast<void>(view.Update(none, 0));
        const auto *dialog = Find(canvas.Root(), "Favorites.Name.Overlay");
        const auto status = [&] {
            const auto *node = Find(canvas.Root(), "Favorites.Name.StatusText");
            return node ? std::wstring(node->GetComponent<TextVisualComponent>()->Text()) : std::wstring{};
        };
        TypeIntoFocusedField(view, L"", VK_RETURN);
        Check(ShownNode(dialog) && !status().empty(), "An empty name is refused with its reason; the dialog stays.");
        TypeIntoFocusedField(view, taken, VK_RETURN);
        Check(ShownNode(dialog) && !status().empty(), "A name another folder has is refused; the dialog stays.");
        TypeIntoFocusedField(view, L"", std::nullopt);
        TypeIntoFocusedField(view, L"", std::nullopt, {TextInputEvent{TextInputEvent::CompositionUpdate{L"가", 1, 0, 0}}});
        // The IME takes the Enter that ends a composition and sends its result; the dialog does not answer it.
        TypeIntoFocusedField(view, L"", std::nullopt, {TextInputEvent{TextInputEvent::CompositionCommit{L"가"}}});
        Check(ShownNode(dialog), "An Enter in a composition belongs to the IME, not the dialog.");
        TypeIntoFocusedField(view, L"", std::nullopt,
                             {TextInputEvent{TextInputEvent::EditKey{VK_RETURN, false, false, false}}});
        Check(!ShownNode(dialog), "The committed composition is taken as the name on the next Enter.");
    }
    // A real click through the view: the press moves the keyboard focus (off a field onto a button) like a mouse.
    void ViewClick(MusicSelectView &view, const Visual2DNode &node)
    {
        const auto bounds = node.BoundsInCanvas();
        const Point at{bounds.x + bounds.width * .5F, bounds.y + bounds.height * .5F};
        InputState press;
        InputStateTestAccess::Mouse(press, at, 0);
        InputStateTestAccess::Button(press, true);
        static_cast<void>(view.Update(press, 0));
        InputStateTestAccess::Begin(press);
        InputStateTestAccess::Mouse(press, at, 0);
        InputStateTestAccess::Button(press, false);
        static_cast<void>(view.Update(press, 0));
    }
    // One Update with a key pressed and nothing typed (no field has the focus).
    void PressKey(MusicSelectView &view, const std::uint16_t key)
    {
        InputState input;
        InputStateTestAccess::Key(input, key, true);
        static_cast<void>(view.Update(input, 0));
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Key(input, key, false);
        static_cast<void>(view.Update(input, 0));
    }
    // Enter and Escape answer the name dialog wherever the focus is: after OK refused an empty name (the click took
    // the focus off the field), Escape cancels, and on a second try Enter retries the same refused name.
    void FavoriteNameKeys(MusicSelectView &view, Visual2DCanvas &canvas)
    {
        const auto *dialog = Find(canvas.Root(), "Favorites.Name.Overlay");
        const auto status = [&] {
            const auto *node = Find(canvas.Root(), "Favorites.Name.StatusText");
            return node ? std::wstring(node->GetComponent<TextVisualComponent>()->Text()) : std::wstring{};
        };
        for (const bool cancel : {true, false})
        {
            Click(canvas, *Find(canvas.Root(), "Favorites.Create"));
            InputState none;
            static_cast<void>(view.Update(none, 0));
            TypeIntoFocusedField(view, L"", std::nullopt);
            ViewClick(view, *Find(canvas.Root(), "Favorites.Name.Apply"));
            Check(ShownNode(dialog) && !status().empty(), "OK refuses an empty name and the dialog stays.");
            const auto refused = status();
            PressKey(view, cancel ? VK_ESCAPE : VK_RETURN);
            if (cancel)
                Check(!ShownNode(dialog) && ShownNode(Find(canvas.Root(), "Favorites.Overlay")),
                      "Escape cancels the name dialog without a focused field.");
            else
                Check(ShownNode(dialog) && status() == refused, "Enter retries OK without a focused field.");
        }
        PressKey(view, VK_ESCAPE);
        Check(!ShownNode(dialog), "and Escape still closes it.");
    }
    void TestFavoriteFolders()
    {
        for (const auto purpose : {SongSelectPurpose::Gameplay, SongSelectPurpose::Editor})
        {
            Renderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280, 720});
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1280, 720}};
            TextCatalog texts("Client/Texts/Languages");
            const BuiltInAssets assets = InstallTestAssets();
            OptionSettings options("build/favorites-view-unused.ini", assets);
            SongSelectionState state;
            SongCatalogEntry song;
            song.music.names = {"Favorite song"};
            song.patterns.resize(3);
            for (std::size_t i = 0; i < 3; ++i)
            {
                song.patterns[i].patternPath = "build/favorite-view-" + std::to_string(i) + ".ymp";
                song.patterns[i].chartHash = ChartBytesHash("favorite-view-" + std::to_string(i)).value();
                song.patterns[i].noteCount = (i + 1) * 100;
            }
            const auto key = *song.patterns[2].chartHash;
            EditCatalog(state, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
            SongFavoritesValues values;
            for (std::size_t i = 0; i < 12; ++i) static_cast<void>(values.Create(L"Folder " + std::to_wstring(i + 1)));
            static_cast<void>(values.SetMembership(1, *state.Catalog().songs[0].patterns[0].chartHash, true));
            static_cast<void>(values.SetMembership(1, key, true));
            Check(!state.SaveFavorites(values), "Seed in-memory favorites.");
            SkinSetSelection skinSelection{assets};
            const UiFonts fonts{assets};
            const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            const UiTheme &theme = *themeOwner;
            const auto viewOwner = std::make_unique<MusicSelectView>(visuals, state, CreateSongSelectRole(purpose)->Features(), texts, options, skinSelection, theme,
                PlayRecordDatabasePath(assets.ExecutableDirectory()));
            auto &view = *viewOwner;
            view.Initialize({meshes, textRendering, renderer, audio, windowSize});
            auto *canvas = visuals.FindCanvas(1);
            if (!canvas) throw std::runtime_error("Favorites Canvas missing.");
            InputState none;
            const auto click = [&](const std::string &name)
            {
                auto *node = Find(canvas->Root(), name);
                if (!node) throw std::runtime_error("Favorite control missing: " + name);
                Click(*canvas, *node);
                Check(!view.Update(none, 0), "Favorite controls consume their own actions.");
            };
            auto *content = Find(canvas->Root(), "Favorites.TabContent");
            auto *tabs = Find(canvas->Root(), "Favorites.Tabs");
            auto *scroll = Find(canvas->Root(), "Favorites.TabScroll");
            if (!content || !tabs || !scroll) throw std::runtime_error("Favorite tab nodes missing.");
            canvas->Update(0.0);
            Check(scroll->GetComponent<ScrollbarComponent>()->IsShown() && scroll->BoundsInCanvas().height == 8,
                  "Overflowing folders expose an 8px horizontal tab scrollbar.");
            const auto bounds = tabs->BoundsInCanvas();
            const auto songY = Find(canvas->Root(), "SongContent")->Bounds().y;
            InputState wheel;
            InputStateTestAccess::Mouse(wheel, {bounds.x + 20, bounds.y + 20}, -1);
            static_cast<void>(view.Update(wheel, 0));
            Check(content->Bounds().x < 0 && Find(canvas->Root(), "SongContent")->Bounds().y == songY,
                  "Wheel over tabs scrolls horizontally without moving the song list.");
            // The wheel over the folder-management star beside the tabs scrolls them too.
            {
                const float scrolled = content->Bounds().x;
                auto *manage = Find(canvas->Root(), "Favorites.Manage");
                if (!manage) throw std::runtime_error("Favorite manage button missing.");
                InputState turn;
                const auto star = manage->BoundsInCanvas();
                InputStateTestAccess::Mouse(turn, {star.x + star.width * .5F, star.y + star.height * .5F}, 1);
                static_cast<void>(view.Update(turn, 0));
                Check(content->Bounds().x > scrolled, "Wheel over the star scrolls the tabs back.");
            }
            // The bar under the tabs (outside their view) takes a press on its rail and a drag of its thumb.
            {
                const auto rail = scroll->BoundsInCanvas();
                InputState press;
                InputStateTestAccess::Mouse(press, {rail.x + rail.width - 2, rail.y + rail.height * .5F}, 0);
                InputStateTestAccess::Button(press, true);
                static_cast<void>(view.Update(press, 0));
                const float atEnd = content->Bounds().x;
                InputStateTestAccess::Begin(press);
                InputStateTestAccess::Mouse(press, {rail.x + 2, rail.y + rail.height * .5F}, 0);
                InputStateTestAccess::Button(press, false);
                static_cast<void>(view.Update(press, 0));
                Check(atEnd < 0 && content->Bounds().x == 0, "A rail press and a drag left move the tabs back to the start.");
            }
            click("Favorites.Tab.1");
            Check(state.FavoriteFolder() == 1 && !Find(canvas->Root(), "Difficulty.1") && Find(canvas->Root(), "Difficulty.2"),
                  "Folder tab projects the matching real pattern rows.");
            InputState down;
            InputStateTestAccess::Key(down, VK_DOWN, true);
            static_cast<void>(view.Update(down, 0));
            Check(state.PatternIndex() == 2, "Favorite keyboard navigation skips nonmember patterns.");
            click("Favorites.Manage");
            auto *overlay = Find(canvas->Root(), "Favorites.Overlay");
            Check(overlay && overlay->IsVisible(), "Favorites opens one modal folder/membership editor.");
            PressOutsideListControls(view, *canvas, "Favorites");
            click("Favorites.Member.2");
            Check(!state.Favorites().Values().Find(2)->charts.contains(key), "Membership edits remain a draft.");
            {
                // The folder's whole name row is the check box's hit area too: it selects the folder and turns the
                // chart's membership, still in the draft.
                const auto member = [&] { return std::wstring(Find(canvas->Root(), "Favorites.Member.2")->GetComponent<TextVisualComponent>()->Text()); };
                Check(member() == L"✓", "The check box put the chart in the folder.");
                click("Favorites.Folder.2");
                Check(member().empty(), "Clicking the folder's name takes the chart out again.");
                click("Favorites.Folder.2");
                Check(member() == L"✓" && !state.Favorites().Values().Find(2)->charts.contains(key),
                      "Clicking the name again puts it back, still a draft.");
            }
            click("Favorites.Close");
            Check(!state.Favorites().Values().Find(2)->charts.contains(key), "Close cancels membership changes.");
            click("Favorites.Manage");
            InputState blocked;
            InputStateTestAccess::Key(blocked, VK_SPACE, true);
            InputStateTestAccess::Key(blocked, VK_DOWN, true);
            Check(!view.Update(blocked, 0) && state.PatternIndex() == 2,
                  "Favorites modal blocks navigation and launch keys.");
            click("Favorites.Member.2");
            click("Favorites.Apply");
            Check(state.Favorites().Values().Find(1)->charts.contains(key) && state.Favorites().Values().Find(2)->charts.contains(key),
                  "Apply preserves simultaneous membership in multiple folders.");
            Check(state.Favorites().Values().Find(2)->charts.at(key).title == L"Favorite song",
                  "A chart added to a collection keeps its song name for shared files.");
            {
                // Export writes the chosen collection; importing a file is a draft until Apply.
                const auto shared = std::filesystem::temp_directory_path() /
                                    ("youmu-collection-view-" + std::to_string(static_cast<int>(purpose)) + ".json");
                std::optional<std::filesystem::path> answer = shared;
                std::wstring suggested;
                view.SetCollectionFilePicker([&](bool, const std::wstring &name)
                {
                    suggested = name;
                    return answer;
                });
                click("Favorites.Manage");
                // Selecting folder 1 by its name turns the chart's membership; the second click turns it back.
                click("Favorites.Folder.1");
                click("Favorites.Folder.1");
                click("Favorites.Export");
                auto exported = SongFavorites::ReadCollectionFile(shared);
                auto *received = std::get_if<SongFavoriteFolder>(&exported);
                Check(suggested == L"Folder 1.json" && received != nullptr && received->charts.contains(key),
                      "Export saves the selected collection under its name.");
                received->name = L"Shared";
                Check(!SongFavorites::WriteCollectionFile(shared, *received), "The shared file is written.");
                // A damaged file is refused with its reason and adds nothing; the good file then imports.
                std::ofstream(shared, std::ios::binary) << "{\"format\":";
                click("Favorites.Import");
                const auto refused = std::wstring(Find(canvas->Root(), "Favorites.Status")->GetComponent<TextVisualComponent>()->Text());
                Check(refused.find(L"Invalid or unsupported collection file.") != std::wstring::npos &&
                          !Find(canvas->Root(), "Favorites.Folder.13"),
                      "A damaged collection file is refused with its reason.");
                Check(!SongFavorites::WriteCollectionFile(shared, *received), "The shared file is written again.");
                click("Favorites.Import");
                const auto status = std::wstring(Find(canvas->Root(), "Favorites.Status")->GetComponent<TextVisualComponent>()->Text());
                Check(status.starts_with(L"Imported: Shared") && Find(canvas->Root(), "Favorites.Folder.13"),
                      "Import adds the file's collection to the draft and says so.");
                Check(state.Favorites().Values().folders.size() == 12, "An import is saved only by Apply.");
                answer.reset();
                click("Favorites.Import");
                click("Favorites.Close");
                std::error_code ignored;
                std::filesystem::remove(shared, ignored);
            }
            click("Favorites.Manage");
            FavoriteNameDialog(view, *canvas, "Favorites.Create", L"練習 한글 🎵");
            FavoriteNameDialog(view, *canvas, "Favorites.Rename", L"Renamed 練習");
            FavoriteNameDialog(view, *canvas, "Favorites.Rename", L"Cancelled name", true);
            Check(state.Favorites().Values().folders.size() == 12, "Create and rename are also transactional drafts.");
            FavoriteNameRefusals(view, *canvas, L"Renamed 練習");
            click("Favorites.Delete"); // The name the IME test created goes again.
            FavoriteNameKeys(view, *canvas);
            // The 600 wide collection panel fits a 4:3 screen whole; only a narrower one scales it.
            for (const auto [width, expected] : {std::pair{960U, 600.0F}, std::pair{480U, 480.0F}})
            {
                visuals.OnResize(width, 720);
                windowSize.SetClientSize({width, 720});
                view.OnResize(width, 720);
                const auto panel = Find(canvas->Root(), "Favorites.Panel")->BoundsInCanvas();
                Check(std::abs(panel.width - expected) < .5F && std::abs(panel.x + panel.width / 2) < .5F,
                      "The collection panel keeps 600 on 4:3 and scales down only where it does not fit.");
            }
            visuals.OnResize(1280, 720);
            windowSize.SetClientSize({1280, 720});
            view.OnResize(1280, 720);
            Check(state.Favorites().Values().folders.size() == 12, "Refused names change nothing saved.");
            click("Favorites.Apply");
            Check(state.Favorites().Values().Find(13) && state.Favorites().Values().Find(13)->name == L"Renamed 練習",
                  "Native names persist together, and cancelling a name dialog preserves the draft name.");
            state.SelectFavoriteFolder(13);
            view.RebuildVisibleSongs();
            Check(state.VisibleSongs().empty() && Find(canvas->Root(), "NoSongs") == nullptr,
                  "Selecting a new empty favorite folder shows an empty list without a line.");
            click("Favorites.Manage");
            Check(!Find(canvas->Root(), "Favorites.Member.1")->IsEnabled(), "No selected pattern disables membership editing while folder management remains available.");
            click("Favorites.Folder.1");
            Check(Find(canvas->Root(), "Favorites.Member.1")->GetComponent<TextVisualComponent>()->Text().empty() &&
                      !Find(canvas->Root(), "Favorites.Member.1")->IsEnabled(),
                  "Without a selected pattern a folder's name only selects it.");
            const auto list = Find(canvas->Root(), "Favorites.Folders")->BoundsInCanvas();
            InputState listWheel;
            InputStateTestAccess::Mouse(listWheel, {list.x + 10, list.y + 10}, -1);
            static_cast<void>(view.Update(listWheel, 0));
            Check(!Find(canvas->Root(), "Favorites.Folder.1") && Find(canvas->Root(), "Favorites.Folder.7"), "Folder management scrolls its own list.");
            while (!Find(canvas->Root(), "Favorites.Folder.13")) click("Favorites.Next");
            click("Favorites.Folder.13");
            click("Favorites.Delete");
            click("Favorites.Apply");
            Check(!state.FavoriteFolder() && state.VisibleSongs().size() == 1 && state.VisiblePatternCount(0) == 3,
                  "Deleting the selected folder returns to All and leaves every chart intact.");
            texts.SetLanguage(Language::English);
            static_cast<void>(view.Update(none, 0));
            Check(Find(canvas->Root(), "Favorites.Tab.0")->GetComponent<TextVisualComponent>()->Text() == L"All",
                  "Folder controls follow language changes while custom names retain Unicode.");
            view.Shutdown();
            Check(visuals.CanvasCount() == 0, "Favorite controls release the view Canvas.");
        }
    }
    void TestFilterProjection()
    {
        for (const auto purpose : {SongSelectPurpose::Gameplay, SongSelectPurpose::Editor})
        {
            Renderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280, 720});
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1280, 720}};
            TextCatalog texts("Client/Texts/Languages");
            const BuiltInAssets assets = InstallTestAssets();
            OptionSettings options("build/song-filter-unused.ini", assets);
            SongSelectionState state;
            SongCatalogEntry song;
            song.music.names = {"Filtered song"};
            song.patterns.resize(3);
            for (std::size_t i = 0; i < 3; ++i) song.patterns[i].noteCount = 100 * i;
            EditCatalog(state, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
            EditFilter(state, [&](auto &filter) { filter.notes.minimum = 100; });
            SkinSetSelection skinSelection{assets};
            const UiFonts fonts{assets};
            const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            const UiTheme &theme = *themeOwner;
            const auto viewOwner = std::make_unique<MusicSelectView>(visuals, state, CreateSongSelectRole(purpose)->Features(), texts, options, skinSelection, theme,
                PlayRecordDatabasePath(assets.ExecutableDirectory()));
            auto &view = *viewOwner;
            view.Initialize({meshes, textRendering, renderer, audio, windowSize});
            auto *canvas = visuals.FindCanvas(1);
            if (!canvas) throw std::runtime_error("Filter projection Canvas missing.");
            Check(!Find(canvas->Root(), "Difficulty.0") && Find(canvas->Root(), "Difficulty.1") &&
                      Find(canvas->Root(), "Difficulty.2"), "Only matching actual pattern rows are drawn.");
            EditFilter(state, [&](auto &filter) { filter.notes.minimum = 1000; });
            view.RebuildVisibleSongs();
            Check(state.VisibleSongs().empty() && Find(canvas->Root(), "NoSongs") == nullptr,
                  "A filter that matches no chart shows an empty list without a line.");
            EditFilter(state, [&](auto &filter) { filter.notes.minimum = 100; });
            view.RebuildVisibleSongs();
            Check(Find(canvas->Root(), "Difficulty.2") != nullptr, "Loosening the filter brings its rows back.");
            Click(*canvas, *Find(canvas->Root(), "Difficulty.2"));
            InputState input;
            Check(!view.Update(input, 0) && state.PatternIndex() == 2,
                  "The first click on a projected pattern selects its original catalog index.");
            Click(*canvas, *Find(canvas->Root(), "Difficulty.2"));
            Check(Asks<SongSelectCommand::Launch>(view.Update(input, 0)) && state.PatternIndex() == 2,
                  "Clicking a projected pattern launches its original catalog index.");
            Check(!view.Update(input, 0), "Filtered clicks launch only once.");
            auto *button = Find(canvas->Root(), "FilterButton");
            if (!button) throw std::runtime_error("Song filter button missing.");
            Click(*canvas, *button);
            static_cast<void>(view.Update(input, 0));
            const auto on = [&](std::size_t row) {
                return ui_kit::SwitchOf(*Find(canvas->Root(), "SongFilter.Switch." + std::to_string(row))).IsOn();
            };
            Check(on(0) && !on(4) && !Find(canvas->Root(), "SongFilter.Switch.4")->IsEnabled(),
                  "A row with a value shows its switch on; an empty row's switch is off and inert.");
            const auto fieldFont = [&](std::size_t field) {
                auto *node = Find(canvas->Root(), "SongFilter.Field." + std::to_string(field));
                if (!node) throw std::runtime_error("Song filter field missing.");
                return ui_modal::FieldInput(*node).Style().text.fonts.base;
            };
            Check(fieldFont(0) == fonts.NumberMedium() && fieldFont(1) == fonts.NumberMedium(),
                  "Song filter range fields show their numbers in the number face.");
            Check(fieldFont(SongFilterRangeCount * 2) == fonts.Latin(), "The tag field keeps the text face.");
            Click(*canvas, *Find(canvas->Root(), "SongFilter.Switch.0"));
            static_cast<void>(view.Update(input, 0));
            Click(*canvas, *Find(canvas->Root(), "SongFilter.Apply"));
            static_cast<void>(view.Update(input, 0));
            Check(!state.Filter().IsActive() && state.Filter().notes.minimum == 100 && Find(canvas->Root(), "Difficulty.0"),
                  "Switching a row off keeps its value but stops it filtering.");
            Click(*canvas, *button);
            static_cast<void>(view.Update(input, 0));
            Check(!on(0) && Find(canvas->Root(), "SongFilter.Switch.0")->IsEnabled(),
                  "Reopening keeps the row switched off and switchable.");
            {
                // The switch is its whole row: a press on the row's name (near its right end) turns it on.
                auto &first = *Find(canvas->Root(), "SongFilter.Switch.0");
                Check(!ui_kit::SwitchOf(first).Caption().empty(), "A song filter row's switch carries the row's name.");
                const auto row = first.BoundsInCanvas();
                Click(*canvas, Point{row.x + row.width - 6, row.y + row.height * .5F});
            }
            static_cast<void>(view.Update(input, 0));
            Check(on(0), "A press on a song filter row's name turns its switch on.");
            const auto selected = state.PatternIndex();
            const auto scroll = Find(canvas->Root(), "SongContent")->Bounds().y;
            InputStateTestAccess::Key(input, VK_DOWN, true);
            InputStateTestAccess::Key(input, VK_SPACE, true);
            Check(!view.Update(input, 0) && state.PatternIndex() == selected &&
                      Find(canvas->Root(), "SongContent")->Bounds().y == scroll,
                  "Filter modal blocks underlying navigation and launch commands.");
            input = {};
            auto *reset = Find(canvas->Root(), "SongFilter.Reset");
            auto *apply = Find(canvas->Root(), "SongFilter.Apply");
            if (!reset || !apply) throw std::runtime_error("Filter action buttons missing.");
            Click(*canvas, *reset);
            static_cast<void>(view.Update(input, 0));
            Click(*canvas, *apply);
            static_cast<void>(view.Update(input, 0));
            Check(!state.Filter().IsActive() && Find(canvas->Root(), "Difficulty.0"),
                  "Applying a reset restores the hidden difficulty row.");
            for (const auto width : {900U, 1920U})
            {
                visuals.OnResize(width, 720);
                windowSize.SetClientSize({width, 720});
                view.OnResize(width, 720);
                const auto sort = Find(canvas->Root(), "SortSelector")->BoundsInCanvas();
                const auto filter = button->BoundsInCanvas();
                Check(sort.x + sort.width < filter.x && sort.y == filter.y && sort.height == filter.height,
                      "Filter and sort controls share their responsive row without overlap.");
            }
            view.Shutdown();
        }
    }
    // The shared song library gives song select the selected chart's Preview Time and the title 0.
    void TestSongLibraryPreviewStart()
    {
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/preview-start-unused.ini", assets);
        AudioPlaybackManager playback;
        ChartLoadWorkers workers;
        ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
        SongLibrary library(playback, options, assets, workers, difficulties, SongFolders::Screen::Gameplay);
        Check(library.StartFor(SongLibrary::Screen::SongSelect) == 0, "Without a song every screen starts at 0.");
        SongCatalogEntry song;
        song.music.names = {"Preview start"};
        song.patterns.resize(2);
        song.patterns[0].pattern.previewMilliseconds = 61'234;
        EditCatalog(library.Selection(), [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        library.Selection().SelectPattern(0);
        Check(library.StartFor(SongLibrary::Screen::SongSelect) == 61'234'000,
              "Song select starts at the selected chart's Preview Time.");
        Check(library.StartFor(SongLibrary::Screen::Title) == 0, "The title starts at the beginning.");
        library.Selection().SelectPattern(1);
        Check(library.StartFor(SongLibrary::Screen::SongSelect) == 0,
              "A chart without a Preview Time starts at the beginning.");
        library.Shutdown();
    }
    // The options' Difficulty type reaches what every screen shows of a chart in the next Update: its number, the hint of
    // every goal, the list's order and the number a play takes along.
    void TestSongLibraryDifficultyType()
    {
        const ScopedTestFolder folder(std::filesystem::temp_directory_path() / L"youmu-library-type", L"songs");
        const auto root = folder.Path() / "Songs";
        for (std::size_t song = 0; song < 3; ++song)
        {
            const auto name = std::string(1, static_cast<char>('A' + song));
            std::filesystem::create_directories(root / name / "Music");
            std::filesystem::create_directories(root / name / "Chart/Set");
            std::ofstream(root / name / "Music/song.ymm") << "Version: 1\nMusic Name 1: " << name << "\n";
            std::ofstream chart(root / name / "Chart/Set/chart.ymp");
            chart << "Version: 1\nPattern Name: P\nBase BPM: 170\n[Difficulty]\nMode: Taiko\nJudgeLevel: 50.00\n[Pattern]\n";
            const std::size_t notes = 32 + 16 * song, run = song + 1; // Runs of one colour, another length in each.
            for (std::size_t note = 0; note < notes; ++note)
                chart << std::format("{}/16,{},0\n{}", note % 16, note / run % 2 + 1, note % 16 == 15 ? "--\n" : "");
        }
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options(folder.Path() / "Option.ini", assets);
        auto values = options.Values();
        values.songFolders = SongFolders::Of(root);
        Check(!options.Save(values), "The folder is saved.");
        AudioSystem audio;
        AudioPlaybackManager playback;
        ChartLoadWorkers workers;
        ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
        SongLibrary library(playback, options, assets, workers, difficulties, SongFolders::Screen::Gameplay);
        library.Initialize(audio);
        library.EnterDifficulties();
        const TextCatalog texts("Client/Texts/Languages");
        const auto &songs = library.Selection().Catalog().songs;
        const auto measured = [&songs] {
            // A song is listed before its charts are read, so for a moment it has none.
            return songs.size() == 3 && std::ranges::all_of(songs, [](const SongCatalogEntry &song) {
                       return !song.patterns.empty() && song.patterns.front().calculatedDifficulty.has_value();
                   });
        };
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{60};
        while (!measured() || library.Selection().CatalogLoading())
        {
            Check(std::chrono::steady_clock::now() < deadline, "The charts are measured.");
            static_cast<void>(library.PollCatalog());
            static_cast<void>(library.UpdateDifficulties(1.0 / 60, true));
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        static_cast<void>(library.UpdateDifficulties(1.0 / 60, true));
        // The shown numbers, checked to be the ones of the options and the play options over what was measured.
        const auto numbers = [&] {
            std::vector<double> shown;
            const auto &play = library.Selection().CurrentPlayOptions();
            for (const auto &song : songs)
            {
                const auto &pattern = song.patterns.front();
                const auto &rules = difficulties.Rules();
                const auto &value = *difficulties.Find(DifficultyKeyOf(pattern).value());
                const auto conversion = rules.ConversionTo(play.AccelerateMultiplier(pattern.pattern.baseBpm), value.rate);
                const auto grades =
                    GradesFor(value.styles, {}, DifficultyStrokesFor(play), options.Values().difficultyType, conversion);
                std::vector<std::optional<double>> goals;
                std::wstring hint;
                for (const auto &goal : DifficultyGoalChoices)
                {
                    goals.push_back(rules.Shown(grades[static_cast<std::size_t>(goal.value)], DifficultyScale::Level));
                    hint += (hint.empty() ? L"" : L"\n") + texts.Format("Difficulty.hintFormat", texts.Get(goal.textKey),
                                                                       display_text::Difficulty(goals.back()));
                }
                Check(pattern.difficultyGoals == goals && song_select::DifficultyHint(pattern, texts).label == hint,
                      "Every goal and its hint show the chosen type.");
                Check(pattern.calculatedDifficulty == goals[static_cast<std::size_t>(DifficultyGoal::Accuracy96)] &&
                          LaunchRequestOf(song, pattern).difficulty == pattern.calculatedDifficulty,
                      "So do the list's number and the one a play takes along.");
                shown.push_back(pattern.calculatedDifficulty.value());
            }
            return shown;
        };
        const auto totals = numbers();
        std::vector<double> physicals;
        for (const auto type : {DifficultyType::Physical, DifficultyType::Total, DifficultyType::Physical, DifficultyType::Total})
        {
            values.difficultyType = type;
            Check(!options.Save(values), "The type is saved.");
            Check(library.UpdateDifficulties(1.0 / 60, true) == SongDifficulties::Change::List,
                  "The next Update asks for the list in its new order.");
            const auto shown = numbers();
            Check(type == DifficultyType::Physical || shown == totals, "Total comes back as it was.");
            if (type == DifficultyType::Physical)
                physicals = shown;
            library.Selection().RebuildVisibleSongs();
            Check(std::ranges::is_sorted(library.Selection().VisibleSongs(), {}, [&shown](const std::size_t song) { return shown[song]; }),
                  "The easiest song by the type comes first.");
        }
        Check(std::ranges::equal(physicals, totals, std::less_equal{}) && physicals != totals,
              "The physical difficulty is never over the total one, and another number.");

        // The play options' Accelerate, as a multiplier and as a target BPM: in the next Update, before anything is measured.
        const auto plays = [&](const PlayOptions::ScrollUnit unit, const double value) {
            auto play = library.Selection().CurrentPlayOptions();
            play.accelerateUnit = unit;
            play.accelerate = value;
            library.Selection().SetPlayOptions(play);
            static_cast<void>(library.UpdateDifficulties(1.0 / 60, false));
            return numbers();
        };
        const auto slightly = plays(PlayOptions::ScrollUnit::Multiplier, 1.02), fast = plays(PlayOptions::ScrollUnit::Multiplier, 1.5);
        Check(std::ranges::equal(totals, slightly, std::less{}) && std::ranges::equal(slightly, fast, std::less{}), "A faster play is harder.");
        Check(plays(PlayOptions::ScrollUnit::Bpm, 255) == fast, "The same speed as a target BPM is the same number.");
        // A record shows its own Accelerate, whatever is chosen now.
        PlayOptions recorded;
        for (std::size_t song = 0; song < songs.size(); ++song)
        {
            Check(library.Difficulties().NumberWith(songs[song].patterns.front(), recorded) == totals[song],
                  "A record played at 1.00 shows the number of 1.00.");
        }
        Check(plays(PlayOptions::ScrollUnit::Multiplier, 1.0) == totals, "Back at 1.00 every number is what it was.");
        library.LeaveDifficulties();
        library.Shutdown();
    }
    // A chart's measured difficulty in the list and the song's information, with every goal's number under the pointer;
    // a list ordered by it keeps the focused card in place when the numbers change the order.
    void TestDifficultyView()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        texts.SetLanguage(Language::English);
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/difficulty-view-unused.ini", assets);
        SongSelectionState state;
        constexpr std::size_t Songs = 30;
        EditCatalog(state, [](auto &catalog) {
            for (std::size_t index = 0; index < Songs; ++index)
            {
                SongCatalogEntry song;
                song.metadataPath = std::format("{}.ymm", index);
                song.music.names = {std::format("Song {}", index)};
                song.patterns.resize(2);
                catalog.songs.push_back(std::move(song));
            }
        });
        // Each chart of a song at `base` and 10 above, with the goals around it.
        const auto measure = [&state](const auto &baseOf) {
            state.UpdateCharts([&](SongCatalogPattern &pattern) {
                for (std::size_t song = 0; song < Songs; ++song)
                    for (std::size_t chart = 0; chart < 2; ++chart)
                        if (&state.Catalog().songs[song].patterns[chart] == &pattern)
                        {
                            const double base = baseOf(song) + 10.0 * static_cast<double>(chart);
                            pattern.calculatedDifficulty = base;
                            pattern.difficultyGoals = {base + 3, base + 2, base + 1, base, std::nullopt, base - 1};
                        }
            });
        };
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals, state, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts, options, skinSelection, *themeOwner,
            PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas) throw std::runtime_error("Difficulty Canvas missing.");
        const auto &root = canvas->Root();
        const auto level = [&](const char *chart) -> Visual2DNode & {
            return Need(Find(Need(Find(canvas->Root(), chart), "The focused card lists its charts."), "Level"), "A chart shows its level.");
        };
        const auto text = [&](Visual2DNode &node) { return std::wstring(TextOf(node).Text()); };
        auto &badge = Need(Find(canvas->Root(), "SelectedLevel"), "The information shows the level.");
        InputState input;
        Check(text(level("Difficulty.0")) == L"—" && text(badge) == L"—", "A chart without a value shows a dash.");
        Rest(view, input, Centre(badge));
        Check(ShownTooltip(canvas->Root()) == nullptr, "A dash has no hint.");

        // Song 0 the hardest: the list's order turns around.
        const auto falling = [](const std::size_t song) { return 72.314 - static_cast<double>(song); };
        measure(falling);
        view.RefreshDifficulties();
        Check(text(level("Difficulty.0")) == L"72.31" && text(level("Difficulty.1")) == L"82.31" && text(badge) == L"72.31",
              "Measured numbers appear with two decimals, without a new list.");
        Check(state.VisibleSongs().front() == 0 && state.FocusedPosition() == 0, "New numbers move no song.");
        const std::wstring goals = L"Perfect  75.31\nFull combo  74.31\n99%  73.31\n96%  72.31\n90%  —\n85%  71.31";
        Rest(view, input, Centre(badge));
        const auto *tip = ShownTooltip(canvas->Root());
        Check(tip != nullptr && tip->Text() == goals, "Resting on the level shows every goal's number.");
        Rest(view, input, Centre(level("Difficulty.0")));
        tip = ShownTooltip(canvas->Root());
        Check(tip != nullptr && tip->Text() == goals, "The list's level shows them too.");
        Rest(view, input, Centre(level("Difficulty.1")));
        tip = ShownTooltip(canvas->Root());
        Check(tip != nullptr && tip->Text().starts_with(L"Perfect  85.31"), "Each chart has its own.");
        Rest(view, input, {4, 4});

        const auto top = [&](const std::size_t position) {
            return Need(Find(canvas->Root(), std::format("Song.{}", position)), "The card must be shown.").BoundsInCanvas().y;
        };
        view.RelistInPlace();
        Check(state.VisibleSongs().front() == Songs - 1 && state.VisibleSongs().back() == 0 && state.FocusedPosition() == Songs - 1,
              "The easiest song comes first and the focused song keeps the focus.");
        const auto &moved = Need(Find(canvas->Root(), std::format("Song.{}", Songs - 1)), "The focused card stays on the screen.");
        const auto viewport = Need(Find(canvas->Root(), "SongViewport"), "The list must exist.").BoundsInCanvas();
        const auto card = moved.BoundsInCanvas();
        Check(card.y >= viewport.y && card.y + card.height <= viewport.y + viewport.height,
              "The focused card stays inside the list at its end.");
        // In the middle of the list there is room on both sides: the card does not move at all.
        state.SelectVisibleSong(Songs / 2);
        view.RefreshCatalogPresentation();
        const auto focused = state.VisibleSongs()[state.FocusedPosition()];
        const float middle = top(state.FocusedPosition());
        measure([&](const std::size_t song) { return song == focused ? 50.5 : static_cast<double>(song * 7 % Songs) * 2.0 + 20.0; });
        const auto place = state.FocusedPosition();
        view.RelistInPlace();
        view.RefreshDifficulties();
        Check(state.VisibleSongs()[state.FocusedPosition()] == focused && state.FocusedPosition() != place + Songs,
              "The same song keeps the focus.");
        Check(std::abs(top(state.FocusedPosition()) - middle) < .01F, "The focused card stays at its place on the screen.");
        // Scrolled away from the focused card: the list stays where the player looks.
        for (int turn = 0; turn < 100 && !HasCard(root, 0); ++turn)
            Wheel(view, input, Centre(Need(Find(canvas->Root(), "SongViewport"), "The list must exist.")), 1.0F);
        Check(HasCard(root, 0) && !HasCard(root, state.FocusedPosition()), "The list is at its top, away from the focus.");
        measure(falling);
        view.RelistInPlace();
        Check(HasCard(root, 0) && !HasCard(root, state.FocusedPosition()), "A new order does not scroll to the focus.");

        // Filling 5000 numbers and ordering by them again stays short.
        EditCatalog(state, [](auto &catalog) {
            const auto song = catalog.songs.front();
            for (std::size_t index = catalog.songs.size(); index < 5000; ++index)
                catalog.songs.push_back(song);
        });
        std::size_t next = 0;
        const auto began = std::chrono::steady_clock::now();
        state.UpdateCharts([&next](SongCatalogPattern &pattern) {
            pattern.calculatedDifficulty = static_cast<double>(next++ * 7919 % 10007) / 100.0;
        });
        view.RelistInPlace();
        view.RefreshDifficulties();
        std::cout << "Ordering 5000 songs by new difficulties: "
                  << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count() << " ms.\n";
        view.Shutdown();
    }
    // Putting charts in collections one after another, with the focused card anywhere in the list: the list stays where
    // it is. The song that leaves the shown collection is the one case that moves it.
    void TestCollectionKeepsListPlace()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/collection-place-unused.ini", assets);
        SongSelectionState state;
        constexpr std::size_t Songs = 40;
        EditCatalog(state, [](auto &catalog) {
            for (std::size_t index = 0; index < Songs; ++index)
            {
                SongCatalogEntry song;
                song.metadataPath = std::format("place-{}.ymm", index);
                song.music.names = {std::format("Song {:02}", index)};
                song.patterns.resize(1);
                song.patterns[0].chartHash = ChartBytesHash(std::format("place-{}", index)).value();
                catalog.songs.push_back(std::move(song));
            }
        });
        SongFavoritesValues values;
        static_cast<void>(values.Create(L"Kept"));
        for (std::size_t index = 0; index < Songs; ++index)
            if (index != Songs / 2)
                static_cast<void>(values.SetMembership(1, *state.Catalog().songs[index].patterns[0].chartHash, true));
        Check(!state.SaveFavorites(values), "Seed in-memory favorites.");
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const auto viewOwner = std::make_unique<MusicSelectView>(
            visuals, state, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts, options, skinSelection,
            *themeOwner, PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas) throw std::runtime_error("Collection Canvas missing.");
        InputState input;
        const auto toggle = [&](const char *member) {
            for (const char *const name : {"Favorites.Manage", member, "Favorites.Apply"})
            {
                Click(*canvas, Need(Find(canvas->Root(), name), "The collection controls exist."));
                InputState none;
                static_cast<void>(view.Update(none, 0));
            }
            Check(!Need(Find(canvas->Root(), "Favorites.Overlay"), "The panel exists.").IsVisible(), "Apply closes the panel.");
        };
        const auto content = [&] { return Need(Find(canvas->Root(), "SongContent"), "The list exists.").BoundsInCanvas(); };
        const auto wheel = [&](const float turns) {
            Wheel(view, input, Centre(Need(Find(canvas->Root(), "SongViewport"), "The list exists.")), turns);
        };
        const auto keeps = [&](const char *when) {
            for (int time = 0; time < 4; ++time)
            {
                const auto before = content();
                const auto focused = state.FocusedPosition();
                toggle("Favorites.Member.1");
                Check(std::abs(content().y - before.y) < .01F && state.FocusedPosition() == focused, when);
            }
        };
        const auto focus = [&](const std::size_t position) {
            state.SelectVisibleSong(position);
            view.RefreshCatalogPresentation();
        };
        focus(Songs / 2);
        wheel(-1.0F);
        keeps("The list stays with the focused card inside it.");
        for (int turn = 0; turn < 8; ++turn)
            wheel(1.0F);
        keeps("And with the focused card scrolled away.");
        focus(Songs - 1);
        keeps("And at its end.");
        focus(0);
        keeps("And at its top.");

        // In the collection itself: another collection's change moves nothing, and leaving it goes to a listed song.
        canvas->Update(0.0); // The saves made the tabs anew; an Update places them.
        Click(*canvas, Need(Find(canvas->Root(), "Favorites.Tab.1"), "The collection has a tab."));
        InputState none;
        static_cast<void>(view.Update(none, 0));
        Check(state.FavoriteFolder() == 1, "The tab shows its collection.");
        Check(state.VisibleSongs().size() == Songs - 1, "The tab lists its charts.");
        focus(20);
        const auto gone = state.VisibleSongs()[20];
        toggle("Favorites.Member.1");
        Check(state.VisibleSongs().size() == Songs - 2 && std::ranges::find(state.VisibleSongs(), gone) == state.VisibleSongs().end(),
              "The chart left the collection and the list.");
        Check(HasCard(canvas->Root(), state.FocusedPosition()), "The song chosen instead is shown.");
        view.Shutdown();
    }
    // A scan's songs come into the list one by one: the focused card does not move on the screen, and with it scrolled
    // away the first card shown does not. The finished catalog, in another order, changes nothing of that.
    void TestListGrowsInPlace()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/list-growth-unused.ini", assets);
        const auto stateOwner = std::make_unique<SongSelectionState>();
        auto &state = *stateOwner;
        constexpr std::size_t Songs = 400, Step = 37; // No common factor: the songs come in all over the list.
        const auto song = [](const std::size_t number) {
            SongCatalogEntry entry;
            entry.metadataPath = std::format("grown-{:03}.ymm", number);
            entry.music.names = {std::format("Song {:03}", number)};
            entry.patterns.resize(1);
            return entry;
        };
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const auto viewOwner = std::make_unique<MusicSelectView>(
            visuals, state, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts, options, skinSelection,
            *themeOwner, PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas) throw std::runtime_error("List Canvas missing.");
        state.SetSort(SongSelectionState::SortMode::Title);
        state.SetCatalogLoading(true);
        std::size_t read = 0;
        const auto come = [&](const std::size_t count) {
            for (std::size_t end = read + count; read < end; ++read)
            {
                state.MergeCatalogProgress({song(read * Step % Songs)});
                view.ShowReadSongs();
            }
        };
        // The height on the screen of a listed song's card; nothing when it has none.
        const auto height = [&](const std::filesystem::path &path) -> std::optional<float> {
            const auto index = state.CatalogIndexOf(path);
            const auto at = std::ranges::find(state.VisibleSongs(), index, [](const std::size_t listed) { return std::optional{listed}; });
            const auto *const card = Find(canvas->Root(), std::format("Song.{}", at - state.VisibleSongs().begin()));
            return card != nullptr ? std::optional{card->BoundsInCanvas().y + card->BoundsInCanvas().height} : std::nullopt;
        };
        const auto stays = [&](const std::filesystem::path &path, const auto &change, const char *when) {
            const auto before = height(path);
            change();
            const auto after = height(path);
            Check(before && after && std::abs(*after - *before) < .01F, when);
        };
        come(1);
        Check(state.FocusedPosition() == 0 && height(state.FocusedSong()->metadataPath), "The first song is shown and focused.");
        come(39);
        // In the middle of the list there is room on both sides.
        view.RebuildVisibleSongs();
        state.SelectVisibleSong(20);
        view.RefreshCatalogPresentation();
        const auto focused = state.FocusedSong()->metadataPath;
        stays(focused, [&] { come(100); }, "The focused card stays where it is while songs come in.");
        Check(state.FocusedSong()->metadataPath == focused, "And keeps the focus.");

        const auto &viewport = Need(Find(canvas->Root(), "SongViewport"), "The list must exist.");
        InputState input;
        Wheel(view, input, Centre(viewport), -12.0F);
        Check(!height(focused), "The focused card is scrolled away.");
        const auto firstShown = [&] {
            const float top = viewport.BoundsInCanvas().y + viewport.BoundsInCanvas().height;
            for (const auto index : state.VisibleSongs())
                if (const auto at = height(state.Catalog().songs[index].metadataPath); at && *at <= top)
                    return state.Catalog().songs[index].metadataPath;
            throw std::runtime_error("The list shows a song.");
        };
        const auto looked = firstShown();
        stays(looked, [&] { come(100); }, "The first card shown stays while songs come in above and below it.");
        stays(looked, [&] {
            EditCatalog(state, [&](auto &catalog) {
                catalog.songs.clear();
                for (std::size_t number = Songs; number > 0; --number)
                    catalog.songs.push_back(song(number - 1));
            });
            view.ShowReadSongs();
        }, "The finished catalog, in another order, keeps it too.");
        Check(state.VisibleSongs().size() == Songs && state.FocusedSong()->metadataPath == focused, "The focus is the same song.");

        // A song the focus went to by itself is shown.
        state.FocusWhenListed(song(3).metadataPath, {});
        view.ShowReadSongs();
        Check(state.FocusedSong()->metadataPath == song(3).metadataPath && height(song(3).metadataPath), "A newly focused song is scrolled to.");

        // A song that is gone: the focus goes to its neighbour, which is shown.
        EditCatalog(state, [](auto &catalog) { catalog.songs.resize(5); });
        view.ShowReadSongs();
        Check(height(state.FocusedSong()->metadataPath).has_value(), "A list that became short shows its focus.");
        EditCatalog(state, [](auto &catalog) { catalog.songs.clear(); });
        view.ShowReadSongs();
        Check(state.VisibleSongs().empty(), "An empty list is empty.");
        view.Shutdown();
    }
    // The song library borrows the audio system for its preview from Initialize to Shutdown, and a library shut down
    // and initialized again borrows it again (Shutdown does not leave it half initialized).
    void TestSongLibraryInitializeAgain()
    {
        constexpr std::size_t Borrowing = PHANTOMCORE_CHECK_BORROWS ? 1 : 0;
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/library-again-unused.ini", assets);
        AudioSystem audio;
        AudioPlaybackManager playback;
        ChartLoadWorkers workers;
        ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
        SongLibrary library(playback, options, assets, workers, difficulties, SongFolders::Screen::Gameplay);
        for (int round = 0; round < 3; ++round)
        {
            library.Initialize(audio);
            Check(audio.Borrows().Count() == Borrowing, "An initialized library borrows the audio system once.");
            library.Shutdown();
            Check(audio.Borrows().Count() == 0, "Shutdown lets the audio system go.");
        }
    }
    // Songs changed outside the game (Explorer): the library scans again only when the Songs folder changed since its
    // last scan, so entering a screen or coming back to the window with nothing changed reads nothing.
    void TestSongLibraryRefreshIfChanged()
    {
        // The test song folder the runner copied in (beside the folder's .gitkeep).
        std::filesystem::path source;
        std::error_code missing;
        for (std::filesystem::directory_iterator entry("Client/Assets/Songs", missing), end; !missing && entry != end;
             entry.increment(missing))
            if (entry->is_directory())
            {
                source = entry->path();
                break;
            }
        if (source.empty())
            throw std::runtime_error("The test song is missing from Client/Assets/Songs.");
        const auto fixture = std::filesystem::temp_directory_path() /
                             ("YOUMURefreshIfChanged-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        const auto songs = fixture / "Songs";
        // Moves a song folder as Explorer would: a scan on its worker may hold one of its files open, Windows then
        // refuses, and the move is tried again until it goes through.
        const auto move = [](const std::filesystem::path &from, const std::filesystem::path &to) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
            std::error_code error;
            std::filesystem::rename(from, to, error);
            while (error && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
                std::filesystem::rename(from, to, error);
            }
            if (error)
                throw std::filesystem::filesystem_error("A song folder could not be moved.", from, to, error);
        };
        std::filesystem::create_directories(songs);
        std::filesystem::copy(source, songs / "A", std::filesystem::copy_options::recursive);
        std::filesystem::copy(source, songs / "B", std::filesystem::copy_options::recursive);
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options(fixture / "Option.ini", assets);
        static_cast<void>(options.Load());
        auto values = options.Values();
        values.songFolders = SongFolders::Of(songs);
        Check(!options.Save(values).has_value(), "The test points the Songs folder at its copy.");
        AudioSystem audio;
        AudioPlaybackManager playback;
        ChartLoadWorkers workers;
        ChartDifficulties difficulties(std::nullopt, DifficultyRules{});
        SongLibrary library(playback, options, assets, workers, difficulties, SongFolders::Screen::Gameplay);
        library.CheckSongsFolder();
        Check(!library.CheckingSongsFolder() && !library.PollSongsFolderCheck(), "Before Initialize nothing is checked.");
        library.Initialize(audio);
        // Waits for the scan that started (catalog loading ends), then gives the song count.
        const auto scanned = [&] {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
            while (library.Selection().CatalogLoading() && std::chrono::steady_clock::now() < deadline)
            {
                static_cast<void>(library.PollCatalog());
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
            return library.Selection().Catalog().songs.size();
        };
        Check(scanned() == 2, "The first scan reads both copies of the test song.");
        // A check as a screen makes it: the listing runs on a worker; the frame only polls. True when a scan started.
        long long longestPollMicroseconds = 0;
        const auto check = [&] {
            library.CheckSongsFolder();
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
            bool started = false;
            while (std::chrono::steady_clock::now() < deadline)
            {
                const auto poll = std::chrono::steady_clock::now();
                started = library.PollSongsFolderCheck();
                longestPollMicroseconds = std::max<long long>(longestPollMicroseconds,
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - poll).count());
                if (started || !library.CheckingSongsFolder())
                    break;
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            return started;
        };
        // Stress: 200 entries or returns to the window with nothing changed start no scan.
        int scans = 0;
        const auto start = std::chrono::steady_clock::now();
        for (int round = 0; round < 200; ++round)
            scans += check() ? 1 : 0;
        const double each = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 200;
        std::cout << "Unchanged Songs check: " << each << " ms each on the worker (2 songs), longest frame poll "
                  << longestPollMicroseconds << " us.\n";
        Check(scans == 0 && !library.Selection().CatalogLoading(), "200 checks of an unchanged Songs folder scan nothing.");
        // Many checks asked at once (a window that comes back in front many times quickly) run one listing at a time.
        for (int round = 0; round < 50; ++round)
            library.CheckSongsFolder();
        Check(!check(), "Checks asked many times at once still scan nothing when nothing changed.");
        // Explorer deletes song B: the next check scans and B leaves the list; a second check finds nothing new.
        library.Selection().SelectVisibleSong(1);
        const auto parked = fixture / "Parked";
        move(songs / "B", parked);
        Check(check() && scanned() == 1, "A deleted song leaves the list on the next check.");
        Check(library.FocusedSong() != nullptr && library.Selection().FocusedPosition() == 0,
              "The focus moves from the deleted song to its neighbour.");
        Check(!check(), "Nothing changed since that scan.");
        // Restored from the Recycle Bin, then a new song copied in.
        move(parked, songs / "B");
        Check(check() && scanned() == 2, "A restored song comes back on the next check.");
        std::filesystem::copy(source, songs / "C", std::filesystem::copy_options::recursive);
        Check(check() && scanned() == 3, "A song copied in appears on the next check.");
        // A listing that finished before the folder changed and a newer request came (the player left for the editor,
        // saved, and came back) answers nothing: another listing sees the change.
        library.CheckSongsFolder();
        static_cast<void>(library.PollSongsFolderCheck());
        std::this_thread::sleep_for(std::chrono::milliseconds{300});
        std::filesystem::copy(source, songs / "D", std::filesystem::copy_options::recursive);
        Check(check() && scanned() == 4, "A listing older than the newest request is listed again and sees the new song.");
        // A request made while a scan runs waits for it, then is listed: a song removed meanwhile still leaves.
        const auto settle = [&] {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{20};
            while (std::chrono::steady_clock::now() < deadline)
            {
                static_cast<void>(library.PollSongsFolderCheck());
                static_cast<void>(library.PollCatalog());
                if (!library.Selection().CatalogLoading() && !library.CheckingSongsFolder())
                    break;
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            }
            return library.Selection().Catalog().songs.size();
        };
        Check(library.RefreshCatalog(), "A scan starts (as an import or a deletion starts one).");
        library.CheckSongsFolder();
        move(songs / "C", fixture / "ParkedC");
        Check(settle() == 3, "A song removed while a scan runs leaves once the waiting request is listed.");
        // Requests made while the screen cannot scan (an osu! import busy) wait and are answered afterwards.
        move(fixture / "ParkedC", songs / "C");
        library.CheckSongsFolder();
        library.CheckSongsFolder();
        Check(library.CheckingSongsFolder() && settle() == 4, "Waiting requests are answered once polling resumes.");
        // Delete confirmed while a scan runs that has already read the folder: the song leaves all the same.
        Check(library.RefreshCatalog(), "A scan starts.");
        std::this_thread::sleep_for(std::chrono::milliseconds{500}); // It has read all, and no frame took its list yet.
        move(songs / "C", fixture / "ParkedC");
        Check(!library.RefreshCatalog(), "The deletion's scan finds one running.");
        Check(settle() == 3, "A song deleted while a scan runs leaves the list once that scan is done.");
        Check(!library.CheckingSongsFolder() && !check(), "Nothing is left to check.");
        // The options take a folder off the list, or put one on it, while a scan runs: the scan of the folders as they are now
        // replaces it, and no song of the removed folder comes in late.
        const auto more = fixture / "More";
        std::filesystem::create_directories(more);
        std::filesystem::copy(source, more / "E", std::filesystem::copy_options::recursive);
        const auto one = options.Values();
        auto two = one;
        Check(!two.songFolders.Add({L"More", more}, options.SongPlaces()), "A second folder is taken.");
        for (int round = 0; round < 20; ++round)
        {
            Check(!options.Save(two) && library.SongsRootsChanged() && library.RefreshCatalog(), "The options add a folder.");
            // Some rounds take the first songs of the running scan before the folder goes.
            for (int poll = 0; poll < round % 4; ++poll)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds{5});
                static_cast<void>(library.PollCatalog());
            }
            Check(!options.Save(one) && library.RefreshCatalog(), "And take it off while its scan may still run.");
            const auto listed = [&] {
                return std::ranges::none_of(library.Selection().Catalog().songs,
                                            [&more](const auto &song) { return song.songsRoot == more; });
            };
            Check(listed(), "Its songs leave the list at once.");
            Check(settle() == 3 && listed(), "They do not come back with the scans.");
        }
        Check(!options.Save(two) && library.RefreshCatalog() && settle() == 4, "Added once more, its song is listed.");
        library.Shutdown();
        std::error_code ignored;
        std::filesystem::remove_all(fixture, ignored);
    }

    void TestHpInformation()
    {
        for (const auto purpose : {SongSelectPurpose::Gameplay, SongSelectPurpose::Editor})
        {
            Renderer renderer;
            ScreenVisual2DManager visuals;
            visuals.Initialize(renderer, {1280, 720});
            MeshRenderSystem meshes;
            TextRenderSystem textRendering;
            AudioSystem audio;
            FixedWindowSize windowSize{{1280, 720}};
            TextCatalog texts("Client/Texts/Languages");
            const BuiltInAssets assets = InstallTestAssets();
            OptionSettings options("build/song-information-unused.ini", assets);
            SongSelectionState selection;
            SongCatalogEntry song;
            song.music.names = {"Song information"};
            song.patterns.resize(4);
            song.patterns[0].pattern.judgementLevel = JudgeLevel{40.37};
            song.patterns[2].pattern.judgementLevel = JudgeLevel{100};
            song.patterns[3].pattern.judgementLevel = JudgeLevel{1};
            EditCatalog(selection, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
            SkinSetSelection skinSelection{assets};
            const UiFonts fonts{assets};
            const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
            const UiTheme &theme = *themeOwner;
            const auto viewOwner = std::make_unique<MusicSelectView>(visuals, selection, CreateSongSelectRole(purpose)->Features(), texts, options, skinSelection, theme,
                PlayRecordDatabasePath(assets.ExecutableDirectory()));
            auto &view = *viewOwner;
            view.Initialize({meshes, textRendering, renderer, audio, windowSize});
            auto *canvas = visuals.FindCanvas(1);
            if (!canvas) throw std::runtime_error("Song information Canvas missing.");
            Check(!Find(canvas->Root(), "Detail.HP.Value"), "A chart has no HP level to show.");
            auto *judge = Find(canvas->Root(), "Detail.JudgeLevel.Value");
            if (!judge) throw std::runtime_error("JudgeLevel label missing.");
            auto *value = judge->GetComponent<TextVisualComponent>();
            if (!value) throw std::runtime_error("JudgeLevel text missing.");
            Check(value->Text() == L"40.37", "Song details show the selected pattern's exact JudgeLevel.");
            {
                // Three figures over two: each row's cells stand side by side over the whole table, with no empty cell.
                const auto cell = [&](const char *name) {
                    auto *node = Find(canvas->Root(), "Detail." + std::string(name) + ".Value");
                    if (!node) throw std::runtime_error("Figure missing.");
                    return node->Bounds();
                };
                const auto bpm = cell("BPM"), length = cell("Length"), notes = cell("Notes");
                const auto judgeLevel = cell("JudgeLevel"), mode = cell("Mode");
                const auto touches = [](const Rect &left, const Rect &right) {
                    return std::abs(left.x + left.width - right.x) < .01F && left.y == right.y;
                };
                Check(touches(bpm, length) && touches(length, notes) && touches(judgeLevel, mode), "A row's cells are side by side.");
                Check(judgeLevel.y < bpm.y && judgeLevel.x == bpm.x &&
                          std::abs(mode.x + mode.width - notes.x - notes.width) < .01F,
                      "The lower row takes the upper one's whole width.");
            }
            selection.SelectPattern(1);
            view.RefreshSelectionPresentation();
            Check(value->Text() == L"50.00", "Unspecified JudgeLevel displays the 50.00 default.");
            texts.SetLanguage(Language::English);
            InputState input;
            static_cast<void>(view.Update(input, 0));
            Check(value->Text() == L"50.00", "Language switching refreshes the figures without changing them.");
            const Point judgeLevel = Centre(*Find(canvas->Root(), "Detail.JudgeLevel.Value"));
            const Point length = Centre(*Find(canvas->Root(), "Detail.Length.Value"));
            const auto select = [&](const std::size_t index) {
                selection.SelectPattern(index);
                view.RefreshSelectionPresentation();
            };
            {
                // Resting on JudgeLevel shows the chart's windows; changing the chart changes them while it shows.
                Rest(view, input, judgeLevel);
                Check(ShownBands(canvas->Root()) == Windows({L"4.5", L"9.5", L"23.5", L"54.5", L"90"}),
                      "Resting on JudgeLevel shows the chart's judgement windows.");
                Check(ShownTooltip(canvas->Root()) == nullptr, "The JudgeLevel hint is bands only.");
                const std::array<std::pair<std::size_t, std::vector<std::wstring>>, 3> charts{{
                    {2, Windows({L"2.25", L"4.75", L"11.75", L"27.25", L"45"})},
                    {3, Windows({L"225", L"475", L"1175", L"2725", L"4500"})},
                    {0, Windows({L"5.57", L"11.77", L"29.11", L"67.5", L"111.47"})}}};
                for (const auto &[index, windows] : charts)
                {
                    select(index);
                    Check(ShownBands(canvas->Root()) == windows,
                          "Changing the chart changes the shown windows at once.");
                    Rest(view, input, judgeLevel);
                    Check(ShownBands(canvas->Root()) == windows, "The changed windows stay while the pointer rests.");
                }
                Rest(view, input, length);
                Check(ShownBands(canvas->Root()).empty(), "Length has no window hint.");

                // The play options' JudgeLevel does not change the chart's windows (user decision).
                ChosenPlayOptions forced = selection.CurrentPlayOptions();
                forced.judgeLevel = JudgeLevel{25};
                selection.SetPlayOptions(forced);
                view.RefreshSelectionPresentation();
                Rest(view, input, judgeLevel);
                Check(ShownBands(canvas->Root()) == std::get<1>(charts[2]),
                      "A play option JudgeLevel leaves the hint at the chart's JudgeLevel.");
                forced.judgeLevel.reset();
                selection.SetPlayOptions(forced);
                Rest(view, input, length);

                // Short stress: the pointer goes on and off JudgeLevel and the chart changes under it many times.
                using Clock = std::chrono::steady_clock;
                const auto started = Clock::now();
                for (int round = 0; round < 200; ++round)
                {
                    select(round % 2 == 0 ? 2U : 3U);
                    Rest(view, input, judgeLevel);
                    Rest(view, input, length);
                }
                Rest(view, input, judgeLevel);
                const double ms = std::chrono::duration<double, std::milli>(Clock::now() - started).count();
                Check(ShownBands(canvas->Root()) == std::get<1>(charts[1]) && canvas->Overlays().OpenCount() == 1,
                      "After 200 hovers and chart changes one hint shows the last chart's windows.");
                std::cout << "JudgeLevel hint stress: 200 hovers and chart changes " << ms << " ms" << std::endl;
                Rest(view, input, length);
                Check(canvas->Overlays().OpenCount() == 0, "Leaving JudgeLevel closes its hint.");
                select(1);
            }
            auto *panel = Find(canvas->Root(), "SongInformation");
            if (!panel) throw std::runtime_error("Song information column missing.");
            for (const auto width : {900U, 1280U, 1920U})
            {
                visuals.OnResize(width, 720);
                windowSize.SetClientSize({width, 720});
                view.OnResize(width, 720);
                const auto bounds = panel->BoundsInCanvas();
                float previousRight = bounds.x;
                for (const auto *name : {"Detail.BPM.Value", "Detail.Length.Value", "Detail.Notes.Value"})
                {
                    auto *cell = Find(canvas->Root(), name);
                    if (!cell) throw std::runtime_error("Pattern figure missing.");
                    const auto actual = cell->BoundsInCanvas();
                    Check(actual.x >= previousRight - .01F && actual.x + actual.width <= bounds.x + bounds.width + .01F &&
                          actual.y >= bounds.y,
                          "The figures sit side by side inside the detail column without overlap.");
                    Check(actual.y + actual.height <= bounds.y + bounds.height + .01F,
                          "The figures sit side by side inside the detail column without overlap.");
                    previousRight = actual.x + actual.width;
                }
            }
            EditCatalog(selection, [&](auto &catalog) { catalog.songs[0].patterns.clear(); });
            view.RebuildVisibleSongs();
            Check(value->Text().empty(), "A song without a pattern clears HP instead of showing a default chart.");
            visuals.OnResize(1280, 720);
            windowSize.SetClientSize({1280, 720});
            view.OnResize(1280, 720);
            Rest(view, input, Centre(*Find(canvas->Root(), "Detail.JudgeLevel.Value")));
            Check(ShownBands(canvas->Root()).empty(), "A song without a pattern has no window hint.");
            EditCatalog(selection, [&](auto &catalog) { catalog.songs.clear(); });
            view.RebuildVisibleSongs();
            Check(value->Text().empty(), "An empty catalog clears the former HP information.");
            view.Shutdown();
            Check(visuals.CanvasCount() == 0, "HP information releases its Canvas.");
        }
    }
    // Right-clicking a song card or a difficulty row opens the song menu; deletes ask first.
    // A loader whose load finishes when the test says so.
    class ManualLoader final
    {
      public:
        explicit ManualLoader(ChartLoadWorkers &) noexcept {}
        [[nodiscard]] bool Busy() const noexcept { return busy_; }
        void Start(const GameplayLaunchRequest &) { busy_ = true; }
        void Cancel() noexcept
        {
            busy_ = false;
            ready_.reset();
        }
        [[nodiscard]] std::optional<int> Poll()
        {
            if (ready_)
                busy_ = false;
            return std::exchange(ready_, std::nullopt);
        }
        static inline std::optional<int> ready_; // Set by the test; the pending launch owns the loader.

      private:
        bool busy_{};
    };
    // A finished load comes once with its own request; leaving its song cancels it.
    void TestPendingLaunch()
    {
        ChartLoadWorkers workers;
        PendingLaunch<ManualLoader> pending(workers);
        const auto wanted = [](const GameplayLaunchRequest &) { return true; };
        const auto left = [](const GameplayLaunchRequest &) { return false; };
        GameplayLaunchRequest request;
        request.patternPath = "first.ymp";
        Check(!pending.Busy() && !pending.Poll(wanted), "Nothing is pending before a start.");
        pending.Start(request);
        Check(pending.Busy() && !pending.Poll(wanted), "A running load has nothing to show.");
        ManualLoader::ready_ = 1;
        const auto finished = pending.Poll(wanted);
        Check(finished && finished->result == 1 && finished->request.patternPath == "first.ymp",
              "The finished load comes with the request it was started for.");
        Check(!pending.Busy() && !pending.Poll(wanted), "A finished load is delivered once.");
        pending.Start(request);
        Check(!pending.Poll(left) && !pending.Busy(), "Selecting another song cancels the load.");
        pending.Start(request);
        pending.Cancel();
        ManualLoader::ready_ = 2;
        Check(!pending.Poll(wanted), "A cancelled load is dropped.");
        pending.Start(request);
        ManualLoader::ready_ = 3;
        const auto again = pending.Poll(wanted);
        Check(again && again->result == 3, "A cancelled launch can be started again.");
    }
    // Each kind of song select has its own parts and its own GO and Back.
    void TestSongSelectRoles()
    {
        struct Launches final : ISongSelectLaunches
        {
            int plays{}, edits{};
            void StartPlay(GameplayLaunchRequest) override { ++plays; }
            void StartEditor(GameplayLaunchRequest) override { ++edits; }
        } launches;
        const auto play = CreateSongSelectRole(SongSelectPurpose::Gameplay);
        const auto editor = CreateSongSelectRole(SongSelectPurpose::Editor);
        play->Launch(launches, {});
        Check(launches.plays == 1 && launches.edits == 0, "The game's song select plays its chart.");
        editor->Launch(launches, {});
        Check(launches.plays == 1 && launches.edits == 1, "The editor's song select opens its chart in the editor.");
        Check(play->KeepsMusicOnBack() && !editor->KeepsMusicOnBack(), "Only the game's song keeps playing on the title.");
        const auto playing = play->Features(), editing = editor->Features();
        Check(playing.records && playing.playControls && playing.editItem, "The game's song select has the play parts.");
        Check(!playing.chartAdding && editing.chartAdding, "Only the editor's song select adds charts.");
        Check(!editing.records && !editing.playControls && !editing.editItem, "The editor's has no play parts.");
    }
    // A record that cannot be read says why; one that is not wanted any more says nothing.
    void TestRecordLaunch()
    {
        const ScopedTestFolder folder(std::filesystem::temp_directory_path() / L"youmu-record-launch", L"read");
        const auto database = folder.Path() / L"damaged.sqlite3";
        std::ofstream(database, std::ios::binary) << std::string(4096, 'x');
        const auto wait = [](RecordLaunch &launch) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
            std::optional<RecordLaunch::Finished> finished;
            while (launch.Busy() && std::chrono::steady_clock::now() < deadline)
            {
                finished = launch.Poll();
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
            return finished;
        };
        RecordLaunch launch;
        Check(!launch.Busy() && !launch.Poll(), "No record is opening at first.");
        launch.Start({}, database, {}, "chart");
        Check(launch.Busy(), "A record is read on its worker.");
        const auto failed = wait(launch);
        Check(failed && std::holds_alternative<std::string>(*failed) && !std::get<std::string>(*failed).empty(),
              "A damaged record file says why.");
        launch.Start({}, database, {}, "chart");
        launch.Cancel();
        Check(launch.Busy(), "A cancelled read still holds its worker.");
        Check(!wait(launch) && !launch.Busy(), "A cancelled record shows nothing, its error included.");

        // A record whose detail its mode cannot read says why, then one without a detail opens nothing.
        const auto records = folder.Path() / L"records.sqlite3";
        PlayRecord kept;
        kept.patternPath = folder.Path() / L"chart.ymp";
        std::ofstream(kept.patternPath) << "Mode: Taiko";
        kept.mode = "Taiko";
        kept.chartVersion = record_results::TestChartVersion;
        kept.completed = kept.cleared = true;
        kept.totalNotes = kept.processedNotes = 1;
        kept.detail = "taiko-result 3 damaged";
        record_results::Saved(PlayRecordStore(records), kept);
        const auto stored = [&] { return record_results::Records(PlayRecordStore(records).Query(record_results::Chart(kept.patternPath), "Taiko", "", 0, 20)); };
        launch.Start({}, records, stored().front(), "chart");
        const auto damaged = wait(launch);
        Check(damaged && std::holds_alternative<std::string>(*damaged) &&
                  std::get<std::string>(*damaged) == "Damaged result detail.",
              "A record whose detail its mode cannot read says why.");
        kept.detail.clear();
        kept.playedAtMilliseconds = 1;
        record_results::Saved(PlayRecordStore(records), kept);
        launch.Start({}, records, stored().front(), "chart");
        const auto empty = wait(launch);
        Check(empty && std::holds_alternative<std::string>(*empty) &&
                  std::get<std::string>(*empty) == "This record keeps no result detail.",
              "After a damaged detail, a record without one opens nothing and says so.");
    }

    // The confirmation deletes only what it last asked about, once, and only for Delete.
    void TestDeletionPrompt()
    {
        constexpr std::size_t Delete = 0, Cancel = 1;
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        texts.SetLanguage(Language::English);
        const auto songs = assets.UserSongsRoot();
        SongCatalogEntry song;
        song.music.names.push_back("Prompt song");
        song.metadataPath = songs / L"Prompt song/Music/prompt.ymm";
        SongCatalogEntry outside = song;
        outside.metadataPath = songs.parent_path() / L"Elsewhere/Music/prompt.ymm";
        SongDeletionPrompt prompt{texts};

        auto nothing = prompt.Answer(Delete);
        Check(!nothing.files && !nothing.record, "Nothing is approved before anything was asked.");
        const auto question = prompt.AskForSong(song, std::nullopt, TextNotation::First, songs);
        Check(question.kind == AlertKind::Warning && question.detail.find(L"Prompt song") != std::wstring::npos,
              "The question names the song it would delete.");
        nothing = prompt.Answer(std::nullopt);
        Check(!nothing.files, "No button yet approves nothing and keeps the question.");
        auto approved = prompt.Answer(Delete);
        Check(approved.files && approved.files->wholeSong && !approved.record, "Delete approves the song asked about.");
        Check(!prompt.Answer(Delete).files, "An answered question approves nothing more.");

        static_cast<void>(prompt.AskForRecord(7, L"detail"));
        Check(!prompt.Answer(Cancel).record && !prompt.Answer(Delete).record, "Cancel forgets the record.");
        static_cast<void>(prompt.AskForRecord(7, L"detail"));
        prompt.Drop();
        Check(!prompt.Answer(Delete).record, "Another alert in its place takes the question back.");
        static_cast<void>(prompt.AskForRecord(7, L"detail"));
        approved = prompt.Answer(Delete);
        Check(approved.record == 7 && !approved.files, "Delete approves the record asked about.");

        // A later question replaces the one before it, and a refused one leaves nothing to approve.
        static_cast<void>(prompt.AskForRecord(7, L"detail"));
        static_cast<void>(prompt.AskForSong(song, std::nullopt, TextNotation::First, songs));
        approved = prompt.Answer(Delete);
        Check(approved.files && !approved.record, "Only the last question may be approved.");
        static_cast<void>(prompt.AskForRecord(7, L"detail"));
        Check(prompt.AskForSong(outside, std::nullopt, TextNotation::First, songs).kind == AlertKind::Error,
              "A delete outside Songs shows an error instead of a question.");
        approved = prompt.Answer(Delete);
        Check(!approved.files && !approved.record, "A refused delete leaves nothing to approve.");
    }

    void TestSongContextMenu(SongSelectPurpose purpose)
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        texts.SetLanguage(Language::English);
        OptionSettings options("build/song-menu-unused.ini", assets);
        SongSelectionState selection;
        const auto songFolder = options.SongsRoot() / L"Menu song";
        SongCatalogEntry song;
        song.music.names.push_back("Menu song");
        song.metadataPath = songFolder / L"Music/menu.ymm";
        song.songsRoot = options.SongsRoot();
        song.folder = songFolder;
        for (const auto *name : {"easy", "hard"})
        {
            SongCatalogPattern pattern;
            pattern.pattern.name = name;
            pattern.pattern.mode = "Taiko";
            pattern.patternPath = songFolder / L"Chart/Set" / (std::string(name) + ".ymp");
            pattern.effectPath = songFolder / L"Chart/Set" / (std::string(name) + ".yme");
            song.patterns.push_back(std::move(pattern));
        }
        EditCatalog(selection, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals, selection, CreateSongSelectRole(purpose)->Features(), texts, options, skinSelection, theme,
            PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas) throw std::runtime_error("Song menu Canvas missing.");
        InputState input;
        const auto rightClick = [&](const Visual2DNode &node)
        {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Mouse(input, Centre(node), 0);
            InputStateTestAccess::RightButton(input, true);
            const auto command = view.Update(input, 0);
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::RightButton(input, false);
            static_cast<void>(view.Update(input, 0));
            return command;
        };
        // A click answers the alert between frames; the next frame takes the answer.
        const auto leftClick = [&](const Visual2DNode &node)
        {
            Click(*canvas, node);
            return view.Update(input, 0);
        };
        const auto press = [&](std::uint16_t key)
        {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Key(input, key, true);
            const auto command = view.Update(input, 0);
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Key(input, key, false);
            static_cast<void>(view.Update(input, 0));
            return command;
        };
        // The open song menu (the engine's popup menu) and its row of an item, found by the item's text.
        const auto menu = [&] { return Find(canvas->Root(), "PopupMenu"); };
        const auto item = [&](const char *name) -> Visual2DNode * {
            auto *open = menu();
            return open ? FindRow(*open, texts.Get(std::string("SongMenu.") + name)) : nullptr;
        };
        // Esc as the window delivers it while the menu holds the keyboard: a key and its edit-key text event.
        const auto escape = [&]
        {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Key(input, VK_ESCAPE, true);
            InputStateTestAccess::Text(input, TextInputEvent{TextInputEvent::EditKey{VK_ESCAPE, false, false, false}});
            const auto command = view.Update(input, 0);
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Key(input, VK_ESCAPE, false);
            static_cast<void>(view.Update(input, 0));
            return command;
        };
        const bool gameplay = purpose == SongSelectPurpose::Gameplay;
        // The card's title line: the expanded card's middle may be one of its difficulty rows.
        const auto songCard = [&]() -> Visual2DNode & {
            return Need(Find(Need(Find(canvas->Root(), "Song.0"), "The song card exists."), "Title"), "The card has a title.");
        };

        Check(!rightClick(Need(Find(canvas->Root(), "Difficulty.1"), "The focused card lists its difficulties.")), "A right-click opens the menu without starting the chart.");
        Check(menu() && menu()->GetComponent<SpriteVisualComponent>()->CornerRadius() == 4.0F,
              "The song menu is a navy plate with rounded corners.");
        Check(menu() && selection.PatternIndex() == 1,
              "Right-clicking a difficulty selects it and opens the song menu.");
        Check(item("newDifficulty") && item("deleteDifficulty"), "A difficulty row's menu offers New difficulty and its delete.");
        Check(item("deleteSong") && item("openFolder"), "A difficulty row's menu also deletes the song and opens its folder.");
        Check(item("collections") && (item("edit") != nullptr) == gameplay,
              "Collections is offered; Edit only in game song select, where a click plays instead.");
        // A right-click on the menu keeps it; the wheel scrolls the list under it and keeps it too.
        rightClick(*item("deleteSong"));
        Check(menu() != nullptr, "A right-click on the menu keeps it open.");
        InputStateTestAccess::Begin(input);
        InputStateTestAccess::Mouse(input, Centre(songCard()), -1);
        static_cast<void>(view.Update(input, 0));
        InputStateTestAccess::Begin(input);
        static_cast<void>(view.Update(input, 0));
        Check(menu() != nullptr, "The wheel scrolls the list under the menu and leaves the menu open.");
        Check(!escape() && !menu(), "Esc closes only the menu.");

        rightClick(songCard());
        Check(menu() && item("deleteSong"), "A song card's menu deletes the whole song.");
        Check(!item("deleteDifficulty") && !item("edit"), "A song card's menu has no one-difficulty items.");
        Click(*canvas, *item("openFolder"));
        const auto openFolder = view.Update(input, 0);
        Check(Asks<SongSelectCommand::OpenFolder>(openFolder) && !menu(), "Open folder asks the scene.");
        Check(std::get<SongSelectCommand::OpenFolder>(*openFolder).folder == songFolder && !view.Update(input, 0),
              "Open folder hands over the song folder once.");

        rightClick(*Find(canvas->Root(), "Difficulty.0"));
        Click(*canvas, *item("newDifficulty"));
        Check(Asks<SongSelectCommand::CreateDifficulty>(view.Update(input, 0)), "New difficulty starts the editor's new difficulty.");

        // Deleting a difficulty asks first; Enter (and Esc) keep everything.
        rightClick(*Find(canvas->Root(), "Difficulty.0"));
        Click(*canvas, *item("deleteDifficulty"));
        static_cast<void>(view.Update(input, 0));
        const auto alertText = [&](const char *name)
        {
            const auto *node = Find(canvas->Root(), name);
            return node ? std::wstring(node->GetComponent<TextVisualComponent>()->Text()) : std::wstring{};
        };
        Check(alertText("Alert.Title") == L"Delete difficulty?", "Delete difficulty asks with the shared alert.");
        {
            auto *box = Find(canvas->Root(), "Alert.Detail");
            const auto *detail = box ? Find(*box, "Text") : nullptr;
            const std::wstring listed = detail ? std::wstring(detail->GetComponent<TextVisualComponent>()->Text()) : L"";
            Check(listed.starts_with(L"Menu song [easy]\nMenu song/Chart/Set/easy.ymp\nMenu song/Chart/Set/easy.yme"),
                  "The confirmation names the difficulty and lists its files under Songs.");
        }
        // The frame that opened the alert has passed; the next one passes its keys to nothing.
        static_cast<void>(view.Update(input, 0));
        Check(!press(VK_RETURN), "Enter cancels the delete.");
        Check(!Need(AlertEntry(*canvas), "The alert exists.").IsVisible(), "Enter closes the confirmation.");
        rightClick(*Find(canvas->Root(), "Difficulty.0"));
        Click(*canvas, *item("deleteDifficulty"));
        static_cast<void>(view.Update(input, 0));
        const auto confirmed = leftClick(Need(Find(canvas->Root(), "Alert.Button0"), "The confirmation has its Delete button."));
        Check(Asks<SongSelectCommand::DeleteFiles>(confirmed), "Delete confirms the delete.");
        const auto *deletion = &std::get<SongSelectCommand::DeleteFiles>(*confirmed).deletion;
        Check( !deletion->wholeSong, "A confirmed difficulty delete is not a song delete.");
        Check(deletion->paths.size() == 2 && deletion->paths.front() == selection.Catalog().songs[0].patterns[0].patternPath,
              "A confirmed difficulty delete recycles its YMP and YME.");
        Check(!view.Update(input, 0), "The approved delete is handed over once.");

        rightClick(songCard());
        Click(*canvas, *item("deleteSong"));
        static_cast<void>(view.Update(input, 0));
        Check(alertText("Alert.Title") == L"Delete song?", "Delete song asks with its own title.");
        const auto wholeConfirmed = leftClick(*Find(canvas->Root(), "Alert.Button0"));
        Check(Asks<SongSelectCommand::DeleteFiles>(wholeConfirmed), "Delete confirms the song delete.");
        const auto *whole = &std::get<SongSelectCommand::DeleteFiles>(*wholeConfirmed).deletion;
        Check( whole->wholeSong && whole->paths == std::vector<std::filesystem::path>{songFolder},
              "A confirmed song delete recycles the whole song folder.");

        // .osu files are only read: nothing that would change them is offered, on the card or on a difficulty. Import
        // takes every chart of the song on its card, and the one chart on its row.
        EditCatalog(selection, [](auto &catalog) { catalog.songs.front().osu = true; });
        static_cast<void>(view.Update(input, 0));
        for (const char *const target : {"Difficulty.1", "Song.0"})
        {
            rightClick(std::string_view(target) == "Song.0" ? songCard() : *Find(canvas->Root(), target));
            for (const char *const offered : {"import", "openFolder", "collections"})
                Check(menu() && item(offered), "A .osu song's menu imports it and opens its folder and its collections.");
            for (const char *const change : {"newDifficulty", "edit", "deleteDifficulty", "deleteSong"})
                Check(!item(change), "It offers nothing that changes a file.");
            const auto asked = leftClick(*item("import"));
            Check(Asks<SongSelectCommand::ImportListed>(asked), "Import asks for the charts.");
            const auto &files = std::get<SongSelectCommand::ImportListed>(*asked).files;
            const auto &chosen = *selection.FocusedSong();
            const bool onCard = std::string_view(target) == "Song.0";
            Check(files.size() == (onCard ? chosen.patterns.size() : 1), "A card is its whole song, a row its chart.");
            Check(files.front() == chosen.patterns[onCard ? 0 : 1].patternPath, "The charts come in the song's order.");
        }
        view.Shutdown();
    }
    // Forgets released images like the D3D12 renderer: a released handle reports no size, and the screen registry
    // loads its path again.
    class ReleasingRenderer final : public Visual2DRenderSystem
    {
      public:
        // The handle of each read of a path (each read is a picture), and the size step it asked for (ImageFitStep;
        // 0 for the file's size).
        std::map<std::filesystem::path, std::vector<std::uint64_t>> loads;
        std::map<std::filesystem::path, std::vector<std::uint32_t>> steps;
        std::vector<std::uint64_t> released;
        // Like the D3D12 renderer, a live picture of the path read at the file's size or a larger step serves the
        // request instead of a new read (ImageStepCovers; a stepped read of these files is always reduced): the
        // request gets its own handle on that picture, which stays while any handle uses it.
        // While set, a new read stays under way (on the engine's worker) until FinishReads; its handle is there at
        // once and draws nothing yet.
        bool holdReads{};
        // Files that open and whose read then fails, like a corrupt picture; and files that do not open.
        std::set<std::filesystem::path> unreadable, unopenable;
        std::variant<ImageHandle, std::string> LoadImageFile(const std::filesystem::path &path, const ImageFit fit) override
        {
            if (unopenable.contains(path))
                return std::string{"The test picture cannot be opened."};
            const std::uint32_t step = ImageFitStep(fit);
            auto &ids = loads[path];
            auto &idSteps = steps[path];
            for (std::size_t index = 0; index < ids.size(); ++index)
                if (Live(ids[index]) && ImageStepCovers(idSteps[index], idSteps[index] != 0, step))
                    return Use(ids[index]);
            // A read's picture is named by its first handle.
            const ImageHandle read = Use(id_ + 1);
            ids.push_back(read.value);
            idSteps.push_back(step);
            if (holdReads)
                reading_.insert(read.value);
            if (unreadable.contains(path))
                failed_.insert(read.value);
            return read;
        }
        ImagePreparationStatus ImageStatus(const ImageHandle image) const override
        {
            const auto found = pictureOf_.find(image.value);
            if (found == pictureOf_.end())
                return std::string{"Unknown image."};
            if (reading_.contains(found->second))
                return ImagePreparation::Pending;
            if (failed_.contains(found->second))
                return std::string{"The test picture cannot be read."};
            return ImagePreparation::Ready;
        }
        // The worker finishes every read under way.
        void FinishReads() noexcept { reading_.clear(); }
        // Reads still under way.
        [[nodiscard]] std::size_t Reading() const noexcept { return reading_.size(); }
        std::optional<Size> GetImageSize(ImageHandle image) const noexcept override
        {
            return pictureOf_.contains(image.value) ? std::optional{Size{16, 9}} : std::nullopt;
        }
        void ReleaseImage(ImageHandle image) noexcept override
        {
            const auto found = pictureOf_.find(image.value);
            if (found == pictureOf_.end())
                return;
            released.push_back(image.value);
            const auto users = users_.find(found->second);
            if (--users->second == 0)
            {
                // The last handle of a picture ends its read too.
                reading_.erase(found->second);
                failed_.erase(found->second);
                users_.erase(users);
            }
            pictureOf_.erase(found);
        }
        // Whether the picture a read made (its first handle) is still used by any handle.
        [[nodiscard]] bool Live(std::uint64_t id) const { return users_.contains(id); }
        void SubmitScreen(const Visual2DCanvas &, const RenderContext &, Point, std::uint32_t) override {}
        void SubmitPlane(const Visual2DCanvas &, const RenderContext &, const Float4x4 &, Size, const Float4x4 &) override {}
        std::variant<RenderTargetTextureHandle, std::string> CreateCanvasRenderTarget(std::uint32_t,
                                                                                      std::uint32_t) override
        {
            return {};
        }
        void RenderToTexture(const Visual2DCanvas &, const RenderTargetTextureHandle &, const RenderContext &) override {}

      private:
        // A new handle on the picture made by the read whose handle is picture.
        ImageHandle Use(const std::uint64_t picture)
        {
            const auto id = ++id_;
            pictureOf_.emplace(id, picture);
            ++users_[picture];
            return ImageHandle{id};
        }

        std::uint64_t id_{};
        std::map<std::uint64_t, std::uint64_t> pictureOf_;
        std::map<std::uint64_t, int> users_;
        // Pictures whose read is under way, and pictures whose read failed.
        std::set<std::uint64_t> reading_, failed_;
    };

    // Song select keeps the last RecentBackgrounds chart backgrounds and releases older ones, so a long browse
    // cannot fill the engine's image descriptors (a later screen's skin images then fail to load and the game ends).
    void TestBackgroundCacheLimit()
    {
        ReleasingRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        // After the skin: the background's skin parts on it borrow the skin.
        Visual2DCanvas canvas{{1280, 720}};
        SongBackgroundPreview preview(visuals, skin);
        preview.CreateBackground(canvas.Root());
        auto &frame = CreateSprite(canvas.Root(), {}, {}, "Frame");
        auto &image = CreateSprite(frame, {}, {}, "Image");
        preview.BindPreview(frame, image);
        const Size viewport{1280, 720};
        constexpr auto limit = SongBackgroundPreview::RecentBackgrounds;
        const auto path = [](std::size_t index) { return std::filesystem::path(L"bg-" + std::to_wstring(index) + L".jpg"); };
        const auto loadsOf = [&](std::size_t index) { return renderer.loads[path(index)].size(); };
        const auto liveBackgrounds = [&] {
            std::size_t live = 0;
            for (const auto &[file, ids] : renderer.loads)
                if (file.filename().wstring().starts_with(L"bg-") && renderer.Live(ids.back()))
                    ++live;
            return live;
        };
        const auto shown = [&] { return image.GetComponent<SpriteVisualComponent>()->Style().normalImage.value; };
        for (std::size_t i = 0; i < limit; ++i)
            preview.SetImage(path(i), viewport);
        Check(renderer.released.empty() && liveBackgrounds() == limit, "The last RecentBackgrounds backgrounds stay loaded.");
        preview.SetImage(path(0), viewport);
        Check(loadsOf(0) == 1 && renderer.released.empty(), "Showing a kept background again does not load it again.");
        // One more: the oldest kept one (path 1; path 0 was just shown again) is released.
        preview.SetImage(path(limit), viewport);
        Check(renderer.released == std::vector{renderer.loads[path(1)].back()}, "The least recently shown background leaves first.");
        preview.SetImage(path(1), viewport);
        Check(loadsOf(1) == 2 && renderer.Live(renderer.loads[path(1)].back()) && shown() == renderer.loads[path(1)].back(),
              "A released background loads again when its song is shown.");
        for (std::size_t i = 0; i < 1'000; ++i)
            preview.SetImage(path(10'000 + i), viewport);
        Check(liveBackgrounds() == limit && shown() == renderer.loads[path(10'999)].back() && renderer.Live(shown()),
              "A long browse keeps RecentBackgrounds backgrounds, the shown one among them.");
        // Each kept background is held by exactly one lease, the recent list's; the one the full-screen layer draws
        // also by the layer's own.
        std::size_t singlyLeased = 0;
        for (const auto &[file, ids] : renderer.loads)
            if (file.filename().wstring().starts_with(L"bg-") && renderer.Live(ids.back()))
                singlyLeased += visuals.LeaseCount(ImageHandle{ids.back()}) == 1 ? 1 : 0;
        Check(singlyLeased == limit - 1 && visuals.LeaseCount(ImageHandle{shown()}) == 2,
              "The recent list holds one lease of each kept background, and the drawing layer one of its own.");
        // Only this preview leases the shown picture (no other view can release it): showing the same song again
        // reads nothing.
        const std::uint64_t kept = shown();
        preview.SetImage(path(10'999), viewport);
        Check(loadsOf(10'999) == 1 && shown() == kept, "Showing the same song again reads nothing.");
        Check(renderer.Live(kept) && visuals.LeaseCount(ImageHandle{kept}) == 2,
              "Showing the same song again keeps the same two leases of its one picture.");
    }

    // The one picture is read for the screen: a larger screen that needs a larger size step reads it again and releases
    // the smaller one; a smaller screen, or one in the same step, keeps it.
    void TestBackgroundScreenSteps()
    {
        ReleasingRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        // After the skin: the background's skin parts on it borrow the skin.
        Visual2DCanvas canvas{{1280, 720}};
        SongBackgroundPreview preview(visuals, skin);
        preview.CreateBackground(canvas.Root());
        auto &frame = CreateSprite(canvas.Root(), {}, {}, "Frame");
        auto &image = CreateSprite(frame, {}, {}, "Image");
        preview.BindPreview(frame, image);
        const Size viewport{1280, 720};
        const std::filesystem::path path = L"bg-screen.jpg";
        const auto shown = [&] { return image.GetComponent<SpriteVisualComponent>()->Style().normalImage.value; };
        preview.SetScreen({1280, 720});
        preview.SetImage(path, viewport);
        Check(renderer.steps[path] == std::vector<std::uint32_t>{2048}, "A 1280x720 screen reads the picture at the 2048 step.");
        const auto first = shown();
        preview.SetScreen({1920, 1080});
        preview.Update(0);
        Check(renderer.loads[path].size() == 1, "A larger screen in the same step keeps the picture.");
        preview.SetScreen({2560, 1440});
        preview.Update(0);
        Check(renderer.steps[path] == std::vector<std::uint32_t>{2048, 4096} && shown() == renderer.loads[path].back(),
              "A screen that needs the next step reads the picture again and shows it.");
        Check(renderer.released == std::vector{first} && !renderer.Live(first), "The picture read for the smaller screen is released.");
        preview.SetScreen({1280, 720});
        preview.SetImage(path, viewport);
        Check(renderer.loads[path].size() == 2 && renderer.Live(shown()), "A smaller screen keeps the larger picture.");
        // Another song and back: the picture kept for this path is the 4096 one, shown without reading.
        preview.SetImage(L"bg-other.jpg", viewport);
        preview.SetImage(path, viewport);
        Check(renderer.loads[path].size() == 2, "Showing the song again keeps the picture read for the larger screen.");
        // Repeated growth and shrinking: one read per step reached, one live picture for the path.
        for (int round = 0; round < 100; ++round)
        {
            preview.SetScreen({round % 2 == 0 ? 7680U : 640U, 720});
            preview.SetImage(round % 3 == 0 ? std::filesystem::path(L"bg-other.jpg") : path, viewport);
            preview.Update(0);
        }
        std::size_t livePath = 0;
        for (const auto id : renderer.loads[path])
            livePath += renderer.Live(id) ? 1 : 0;
        Check(renderer.steps[path].back() == 8192 && renderer.loads[path].size() == 3 && livePath == 1,
              "Resizing back and forth reads each larger step once and keeps one picture of the path.");
    }

    // Coming back to song select shows its background again when another screen released it meanwhile (the
    // title player moving past the song, or the other song select dropping it from its recent backgrounds).
    // MusicSelectScene::BeginScene calls RebuildVisibleSongs on every entry, which sets the selected artwork.
    // A picture read again for a larger screen is laid out for the board's size when its read finishes, not the
    // size the board had when the read began (MusicSelectView lays the board out after SetScreen).
    void TestBackgroundLatestViewport()
    {
        ReleasingRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        // After the skin: the background's skin parts on it borrow the skin.
        Visual2DCanvas canvas{{1280, 720}};
        SongBackgroundPreview preview(visuals, skin);
        preview.CreateBackground(canvas.Root());
        auto &frame = CreateSprite(canvas.Root(), {}, {}, "Frame");
        auto &image = CreateSprite(frame, {}, {}, "Image");
        preview.BindPreview(frame, image);
        preview.SetScreen({1280, 720});
        preview.SetImage(L"bg-latest.jpg", {1280, 720});
        auto &page = Need(Find(canvas.Root(), "SongBackground"), "The page background exists.");
        Check(page.IsVisible(), "The first picture is shown once read.");
        // MusicSelectView's order: SetScreen and LayoutBackground back to back, then the frames' Updates.
        renderer.holdReads = true;
        preview.SetScreen({3440, 1440});
        const Size wider{2400, 1000};
        preview.LayoutBackground(wider);
        preview.Update(0);
        Check(renderer.Reading() == 1, "The read for the larger screen is still under way.");
        renderer.FinishReads();
        renderer.holdReads = false;
        preview.Update(0);
        const Rect bounds = page.Bounds();
        Check(renderer.steps[L"bg-latest.jpg"] == std::vector<std::uint32_t>{2048, 4096},
              "A larger screen reads the picture again.");
        Check(bounds.width >= wider.width && bounds.height >= wider.height,
              "The picture read again covers the board's size when it is shown.");
        preview.Reset();
    }

    // ChartBackgroundCrossfade alone, without nodes or a renderer: pictures with empty leases, told apart by path.
    void TestChartBackgroundCrossfade()
    {
        using Fade = ChartBackgroundCrossfade;
        constexpr double Quarter = Fade::FadeSeconds / 4;
        // size tells two reads of one path apart (a larger read for a larger window).
        const auto picture = [](const wchar_t *path, const Size size = {16, 9}) {
            return ChartBackgroundPicture{path, ImageLease{}, size};
        };
        const auto on = [](const Fade::Layer &layer) {
            return layer.picture ? layer.picture->path.wstring() : std::wstring{};
        };
        // Bottom to top.
        const auto alphas = [](const Fade &fade) {
            return std::array{fade.Backdrop(), fade.Previous().alpha, fade.Current().alpha};
        };
        // A BG fully in, with the backdrop, starting from nothing; covers: whether it covers the board.
        const auto whole = [&](Fade &fade, const wchar_t *path, const bool covers) {
            fade.Show(picture(path));
            fade.Advance(Fade::FadeSeconds, covers);
            fade.Advance(Fade::FadeSeconds, covers);
        };

        {
            // Time that is not a forward, finite amount advances nothing; a huge one does one whole step.
            Fade fade;
            whole(fade, L"a", true);
            fade.Show(picture(L"b"));
            const auto before = alphas(fade);
            Check(before == std::array{1.0F, 1.0F, 0.0F} && on(fade.Current()) == L"b" && on(fade.Previous()) == L"a",
                  "A decoded BG goes on top of the whole one.");
            Check(!fade.Advance(std::nan(""), true) && !fade.Advance(-1, true) && alphas(fade) == before,
                  "A NaN or negative frame time changes nothing.");
            Check(!fade.Advance(std::numeric_limits<double>::infinity(), true) && alphas(fade) == before,
                  "An infinite frame time changes nothing either.");
            Check(fade.Advance(1e300, true) && alphas(fade) == std::array{1.0F, 1.0F, 1.0F},
                  "A huge frame does one whole step: the new BG is in and the one under waits for the next frame.");
            fade.Advance(0, true);
            Check(!fade.Previous().picture, "Under a BG that covers the board the previous one leaves at once.");
        }
        {
            // A -> B -> A: the layers trade places at the same mix and A is whole again within one step.
            Fade fade;
            whole(fade, L"a", true);
            fade.Show(picture(L"b"));
            fade.Advance(Quarter, true);
            fade.Show(picture(L"a", {32, 18}));
            Check(on(fade.Current()) == L"a" && fade.Current().alpha == .75F && fade.Current().picture->size.width == 32,
                  "Back to the BG under: it goes on top at 1 - x with the new picture...");
            Check(on(fade.Previous()) == L"b" && fade.Previous().alpha == 1 && !fade.Next(),
                  "...over the other at 1: .75A + .25B as before.");
            fade.Advance(Quarter, true);
            fade.Advance(0, true);
            Check(fade.Current().alpha == 1 && !fade.Previous().picture, "A is whole again a quarter step later.");
        }
        {
            // The BG under that is already leaving (at an uncovered edge) does not trade places: it waits.
            Fade fade;
            whole(fade, L"a", false);
            fade.Show(picture(L"b"));
            fade.Advance(Fade::FadeSeconds, false);
            fade.Advance(Quarter, false);
            Check(fade.Previous().alpha == .75F, "A leaves at the edge B leaves uncovered.");
            fade.Show(picture(L"a"));
            Check(on(fade.Current()) == L"b" && fade.Next() && fade.Next()->path == L"a",
                  "A BG partly gone under waits instead of trading places.");
            for (int step = 0; step < 3; ++step)
                fade.Advance(Quarter, false);
            Check(on(fade.Current()) == L"a" && fade.Current().alpha == 0 && on(fade.Previous()) == L"b",
                  "Once the layer under is free, the waiting BG goes on top.");
        }
        {
            // Holds: the waiting and shown pictures are the selection's.
            Fade fade;
            whole(fade, L"a", true);
            fade.Show(picture(L"b"));
            fade.Advance(Quarter, true);
            fade.Show(picture(L"c"));
            Check(fade.Holds(L"b") && fade.Holds(L"c") && !fade.Holds(L"a"),
                  "The shown and waiting BGs are held; the one under is not the selection's.");
        }
        {
            // To no BG during a fade-in: one part moves at a time, bottom to top (backdrop, the BG under, the BG on
            // top), until only the skin background is left.
            Fade fade;
            whole(fade, L"a", false);
            fade.Show(picture(L"b"));
            fade.Advance(Quarter * 2, false);
            fade.Hide();
            std::vector<std::size_t> order;
            bool single = true;
            for (int step = 0; step < 20; ++step)
            {
                const auto before = alphas(fade);
                fade.Advance(Quarter, false);
                const auto after = alphas(fade);
                std::size_t changed = 0;
                for (std::size_t part = 0; part < before.size(); ++part)
                {
                    if (before[part] == after[part])
                        continue;
                    ++changed;
                    order.push_back(part);
                }
                single = single && changed <= 1;
            }
            Check(single && std::is_sorted(order.begin(), order.end()) && order.size() == 4 + 4 + 2,
                  "Going to no BG moves one part at a time: the backdrop, then the BG under, then the half-in one.");
            Check(!fade.Current().picture && !fade.Previous().picture && fade.Backdrop() == 0,
                  "Only the skin background is left.");
        }
    }

    // Song select changes its chart BG as osu! does: the shown one stays while the next is read, then the next fades
    // in over it. Where a picture leaves the board uncovered, the one under it (or the black backdrop) follows in an
    // order that never shows the board through two half-faded parts. Browsing fast keeps one waiting picture, and
    // every picture a layer draws stays leased.
    void TestBackgroundCrossfade()
    {
        ReleasingRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        const BuiltInAssets assets = InstallTestAssets();
        SkinSetSelection skin{assets};
        // After the skin: the background's skin parts on it borrow the skin.
        Visual2DCanvas canvas{{1280, 720}};
        SongBackgroundPreview preview(visuals, skin);
        preview.CreateBackground(canvas.Root());
        auto &frame = CreateSprite(canvas.Root(), {}, {}, "Frame");
        auto &jacket = CreateSprite(frame, {}, {}, "Image");
        preview.BindPreview(frame, jacket);
        const Size viewport{1280, 720};
        preview.SetScreen({1280, 720});
        preview.LayoutBackground(viewport);
        auto &top = Need(Find(canvas.Root(), "SongBackground"), "The selected BG's layer exists.");
        auto &under = Need(Find(canvas.Root(), "SongBackground.Previous"), "The previous BG's layer exists.");
        auto &backdrop = Need(Find(canvas.Root(), "SongBackdrop"), "The backdrop exists.");
        Check(DrawsBelow(backdrop, under) && DrawsBelow(under, top),
              "Bottom to top: the black backdrop, the previous BG, the selected BG.");
        const auto image = [](const Visual2DNode &node) {
            return node.GetComponent<SpriteVisualComponent>()->Style().normalImage.value;
        };
        // How much of a node shows: its tint's alpha while it is visible.
        const auto shown = [](const Visual2DNode &node) {
            return node.IsVisible() ? node.GetComponent<SpriteVisualComponent>()->Style().normal.alpha : 0.0F;
        };
        const auto handle = [&renderer](const wchar_t *file) {
            const auto &ids = renderer.loads[file];
            return ids.empty() ? 0 : ids.back();
        };
        const auto same = [](const float a, const float b) { return std::abs(a - b) < .001F; };
        constexpr double Quarter = ChartBackgroundCrossfade::FadeSeconds / 4;
        const std::vector<float> fadingIn{.25F, .5F, .75F, 1}, fadingOut{.75F, .5F, .25F, 0};
        // Four quarter frames of one node's alpha while another stays as it was.
        const auto quarters = [&](const Visual2DNode &moving, const Visual2DNode &still) {
            const float held = shown(still);
            std::vector<float> alphas;
            bool steady = true;
            for (int step = 0; step < 4; ++step)
            {
                preview.Update(Quarter);
                alphas.push_back(shown(moving));
                steady = steady && same(shown(still), held);
            }
            return std::pair{alphas, steady};
        };
        // Frames enough for every step of a change to finish.
        const auto settle = [&] {
            for (int step = 0; step < 16; ++step)
                preview.Update(Quarter);
        };

        // No BG -> A (no offset; it covers the board).
        preview.SetImage(L"bg-a.jpg", viewport);
        Check(image(top) == handle(L"bg-a.jpg") && shown(top) == 0, "A BG just read starts faded out on the top layer...");
        Check(shown(backdrop) == 0 && !under.IsVisible(), "...over the skin background alone.");
        Check(quarters(top, backdrop) == std::pair{fadingIn, true},
              "A BG fades in over the skin background in equal steps over FadeSeconds; the backdrop waits.");
        preview.Update(Quarter);
        Check(shown(backdrop) == 1 && HasTint(backdrop, ChartBackgroundEdge),
              "Under a BG that covers the board the backdrop comes in at once (nothing shows through).");

        // A -> B (no offset), read over several frames: its handle is there at once and is not shown yet.
        renderer.holdReads = true;
        preview.SetImage(L"bg-b.jpg", viewport);
        Check(handle(L"bg-b.jpg") != 0 && renderer.Reading() == 1, "The next BG's read starts with the selection.");
        for (int waited = 0; waited < 3; ++waited)
        {
            Check(image(top) == handle(L"bg-a.jpg") && shown(top) == 1 && !under.IsVisible(),
                  "The shown BG stays, whole, while the next one is read.");
            Check(!jacket.IsVisible(), "The jacket empties as soon as the selection changes, as before.");
            preview.Update(Quarter);
        }
        renderer.FinishReads();
        renderer.holdReads = false;
        preview.Update(Quarter);
        Check(image(top) == handle(L"bg-b.jpg") && image(under) == handle(L"bg-a.jpg") && shown(under) == 1,
              "A BG just read goes on top of the shown one, which stays whole under it.");
        Check(shown(top) == .25F && shown(backdrop) == 1, "The frame a BG is ready in is its first fade step.");
        for (const float expected : {.5F, .75F, 1.0F})
        {
            preview.Update(Quarter);
            Check(shown(top) == expected && shown(under) == 1,
                  "The new BG fades in over the previous one, which stays whole until the new one is in.");
        }
        preview.Update(Quarter);
        Check(!under.IsVisible() && image(under) == 0,
              "Under a BG that covers the board the previous one leaves at once and its sprite lets go of it.");

        // B -> no BG: under the covering BG the backdrop leaves at once, then B fades out over the skin background.
        preview.SetImage({}, viewport);
        Check(image(top) == handle(L"bg-b.jpg") && shown(top) == 1, "Going to no BG starts from the shown one.");
        Check(quarters(top, under).first == fadingOut && shown(backdrop) == 0,
              "To no BG, the covered backdrop goes at once and the BG fades out over the skin background.");
        Check(!top.IsVisible() && image(top) == 0 && !backdrop.IsVisible(), "No BG leaves the skin background alone.");

        // No BG -> D: D comes in over the skin background, then the backdrop it covers at once.
        preview.SetImage(L"bg-d.jpg", viewport);
        Check(quarters(top, backdrop) == std::pair{fadingIn, true},
              "From no BG, a BG fades in over the skin background first.");
        preview.Update(Quarter);
        Check(shown(backdrop) == 1 && ChartBackgroundCovers(backdrop, top),
              "Then the backdrop it covers comes in at once.");

        // D -> an unreadable BG: D stays while the read runs, then fades to the skin background. The failed read
        // leaves no handle.
        renderer.unreadable.insert(L"bg-e.jpg");
        renderer.holdReads = true;
        preview.SetImage(L"bg-e.jpg", viewport);
        preview.Update(Quarter);
        preview.Update(Quarter);
        Check(image(top) == handle(L"bg-d.jpg") && shown(top) == 1 && shown(backdrop) == 1,
              "The shown BG stays while a BG that will fail is read.");
        renderer.FinishReads();
        renderer.holdReads = false;
        for (int step = 0; step < 16; ++step)
            preview.Update(Quarter);
        Check(!top.IsVisible() && !backdrop.IsVisible() && !jacket.IsVisible(),
              "A BG that cannot be read fades the shown one to the skin background.");
        Check(!renderer.Live(handle(L"bg-e.jpg")), "A read that failed leaves no handle.");

        // No BG -> D -> a BG whose file does not open: the shown one starts fading at once.
        preview.SetImage(L"bg-d.jpg", viewport);
        settle();
        renderer.unopenable.insert(L"bg-f.jpg");
        preview.SetImage(L"bg-f.jpg", viewport);
        Check(image(top) == handle(L"bg-d.jpg") && handle(L"bg-f.jpg") == 0, "A file that does not open makes no handle.");
        settle();
        Check(!top.IsVisible() && !backdrop.IsVisible() && !jacket.IsVisible(),
              "A BG that does not open fades the shown one to the skin background.");

        // A BG that has not begun to fade in, then a chart without one: its layer lets go of it on the next frame, even
        // a frame that advances no fade.
        preview.SetImage(L"bg-a.jpg", viewport);
        preview.SetImage({}, viewport);
        preview.Update(0);
        Check(!top.IsVisible() && image(top) == 0, "A BG still faded out leaves its layer when the selection loses it.");

        // One frame longer than a fade does one whole step and no more.
        preview.SetImage(L"bg-a.jpg", viewport);
        preview.Update(10 * ChartBackgroundCrossfade::FadeSeconds);
        Check(image(top) == handle(L"bg-a.jpg") && shown(top) == 1 && shown(backdrop) == 0,
              "A frame longer than a fade brings the BG fully in, and the backdrop still waits for the next frame.");
        preview.Update(Quarter);
        Check(shown(backdrop) == 1, "The backdrop follows on the next frame.");

        // A BG fading in over another while the window widens: both layers are laid out centred for the new board,
        // and the BG under leaves at once once the new one is in.
        preview.SetImage(L"bg-g.jpg", viewport);
        preview.Update(Quarter);
        preview.LayoutBackground({1920, 720});
        {
            const Rect fading = top.Bounds(), centred = under.Bounds();
            Check(same(fading.width, 1920) && same(fading.x + fading.width / 2, 960) && same(fading.y + fading.height / 2, 360),
                  "After a resize the fading-in BG is centred on the new board...");
            Check(same(centred.width, 1920) && same(centred.y + centred.height / 2, 360) && image(under) == handle(L"bg-a.jpg"),
                  "...and so is the BG under it.");
            Check(ChartBackgroundCovers(backdrop, top), "On the wider board the BG covers it.");
        }
        for (int step = 0; step < 3; ++step)
            preview.Update(Quarter);
        Check(shown(top) == 1 && shown(under) == 1, "The BG under stays whole until the new one is in.");
        preview.Update(Quarter);
        Check(!under.IsVisible(), "On the wider board the covered BG under leaves at once.");
        preview.LayoutBackground(viewport);

        // A larger window while a BG just read waits: the waiting one is read again at the larger step, its smaller read
        // is released, and the larger one is what fades in.
        preview.SetImage(L"bg-h.jpg", viewport);
        preview.Update(Quarter);
        preview.SetImage(L"bg-i.jpg", viewport);
        const auto smallI = handle(L"bg-i.jpg");
        Check(image(top) == handle(L"bg-h.jpg") && image(jacket) == smallI, "The next BG waits while one fades in.");
        preview.SetScreen({2560, 1440});
        preview.Update(0);
        const auto largeI = handle(L"bg-i.jpg");
        Check(largeI != smallI && !renderer.Live(smallI) && image(jacket) == largeI,
              "The waiting BG is read again for the larger window and its smaller read is released.");
        settle();
        Check(image(top) == largeI && shown(top) == 1, "The larger read is the one that fades in.");
        preview.SetScreen({1280, 720});

        // Back to the BG under the one fading in (K -> L -> K): the layers trade places, so K is whole again within
        // the rest of one fade step. K is read again for a larger window meanwhile, and selected twice while it is
        // read.
        preview.SetImage(L"bg-k.jpg", viewport);
        settle();
        const auto smallK = handle(L"bg-k.jpg");
        preview.SetImage(L"bg-l.jpg", viewport);
        preview.Update(Quarter);
        Check(image(top) == handle(L"bg-l.jpg") && shown(top) == .25F && image(under) == smallK,
              "L fades in over K.");
        renderer.holdReads = true;
        preview.SetScreen({2560, 1440});
        preview.SetImage(L"bg-k.jpg", viewport);
        preview.SetImage(L"bg-k.jpg", viewport);
        Check(image(under) == smallK && same(under.Bounds().x + under.Bounds().width / 2, 640),
              "Selecting the BG under again leaves it centred where it is.");
        preview.Update(0);
        preview.Update(0);
        Check(image(under) == smallK && image(top) == handle(L"bg-l.jpg") && renderer.Reading() == 1,
              "K's smaller read stays under L while the larger one is read.");
        renderer.FinishReads();
        renderer.holdReads = false;
        preview.Update(0);
        const auto largeK = handle(L"bg-k.jpg");
        Check(largeK != smallK && image(top) == largeK && shown(top) == .75F,
              "Back to K: K, read for the larger window, goes on top at 1 - x...");
        Check(image(under) == handle(L"bg-l.jpg") && shown(under) == 1, "...over L at 1, which draws the same mix.");
        Check(!renderer.Live(smallK), "K's smaller read is released once nothing holds it.");
        preview.Update(Quarter);
        Check(shown(top) == 1, "K is whole again after the rest of one fade step.");
        settle();
        Check(!under.IsVisible() && same(top.Bounds().x + top.Bounds().width / 2, 640),
              "Then L leaves under K, which stays centred.");
        preview.SetScreen({1280, 720});

        // A BG that fails to read while another fades in: the shown ones fade to the skin background.
        preview.SetImage(L"bg-m.jpg", viewport);
        preview.Update(Quarter);
        renderer.unreadable.insert(L"bg-n.jpg");
        preview.SetImage(L"bg-n.jpg", viewport);
        Check(image(top) == handle(L"bg-m.jpg") && shown(under) == 1, "Both shown BGs stay while the failing read runs.");
        settle();
        Check(!top.IsVisible() && !under.IsVisible() && !backdrop.IsVisible(),
              "A failed read during a fade leaves the skin background.");

        // Fast browsing while a fade runs: only the newest BG read waits, and the waiting one is already the
        // registered picture the loading screen leases for the same window.
        preview.SetImage(L"bg-a.jpg", viewport);
        settle();
        preview.SetImage(L"bg-b.jpg", viewport);
        preview.Update(Quarter);
        preview.SetImage(L"bg-c.jpg", viewport);
        Check(image(top) == handle(L"bg-b.jpg") && image(under) == handle(L"bg-a.jpg") && image(jacket) == handle(L"bg-c.jpg"),
              "A BG read during a fade waits; the jacket shows it at once.");
        {
            auto leased = visuals.TryLeaseImage(L"bg-c.jpg", ScreenImageFit(viewport));
            const auto *const lease = std::get_if<ImageLease>(&leased);
            Check(lease != nullptr && lease->Get().value == image(jacket) && renderer.loads[L"bg-c.jpg"].size() == 1,
                  "Entering play now leases the waiting BG's handle without reading it again.");
        }
        preview.SetImage(L"bg-d.jpg", viewport);
        bool skipped = true;
        for (int step = 0; step < 16; ++step)
        {
            preview.Update(Quarter);
            skipped = skipped && image(top) != handle(L"bg-c.jpg") && image(under) != handle(L"bg-c.jpg");
        }
        Check(skipped && image(top) == handle(L"bg-d.jpg") && shown(top) == 1,
              "A newer selection replaces the waiting BG, which is never drawn.");

        // A layer's picture outlives the recent list's limit: browse past it while the previous BG is still whole.
        preview.SetImage(L"bg-hold.jpg", viewport);
        settle();
        preview.SetImage(L"bg-cover.jpg", viewport);
        const auto held = image(top) == handle(L"bg-cover.jpg") ? image(under) : 0;
        Check(held == handle(L"bg-hold.jpg"), "The previous BG stays whole under the one fading in.");
        constexpr std::size_t browsed = SongBackgroundPreview::RecentBackgrounds * 2;
        for (std::size_t index = 0; index < browsed; ++index)
            preview.SetImage(L"bg-past-" + std::to_wstring(index) + L".jpg", viewport);
        Check(image(under) == held && renderer.GetImageSize(ImageHandle{held}).has_value() && shown(under) == 1,
              "A picture a layer draws stays leased however many newer ones come.");
        // Chart BG pictures only; the jacket frame is a skin image.
        const auto liveBackgrounds = [&renderer] {
            std::size_t live = 0;
            for (const auto &[file, ids] : renderer.loads)
            {
                const bool background = file.filename().wstring().starts_with(L"bg-");
                live += background && !ids.empty() && renderer.Live(ids.back()) ? 1 : 0;
            }
            return live;
        };
        // The recent list's pictures, and at most three more the layers hold that the list has dropped.
        constexpr std::size_t KeptAtMost = SongBackgroundPreview::RecentBackgrounds + 3;
        Check(liveBackgrounds() <= KeptAtMost, "Browsing keeps the recent pictures and the ones the layers draw.");

        // Stress: a new song every 240 Hz frame for 1,000 frames (each picture ready at once). The board
        // always shows one whole picture over the backdrop, a layer's picture changes only as described above, and
        // every drawn picture stays leased.
        settle();
        constexpr double Frame = 1.0 / 240;
        const float step = static_cast<float>(Frame / ChartBackgroundCrossfade::FadeSeconds);
        bool whole = true, continuous = true, leased = true;
        auto lastTop = image(top);
        float lastAlpha = shown(top);
        for (int index = 0; index < 1'000; ++index)
        {
            preview.SetImage(L"bg-run-" + std::to_wstring(index) + L".jpg", viewport);
            preview.Update(Frame);
            whole = whole && same(std::max(shown(top), shown(under)), 1) && same(shown(backdrop), 1);
            const bool kept = image(top) == lastTop;
            const bool fresh = shown(top) <= step + .001F;
            const bool movedUnder = lastAlpha == 0 || (image(under) == lastTop && same(shown(under), lastAlpha));
            continuous = continuous && (kept ? shown(top) >= lastAlpha : fresh && movedUnder);
            for (const auto *const node : {&top, &under})
                leased = leased && (!node->IsVisible() || renderer.GetImageSize(ImageHandle{image(*node)}).has_value());
            lastTop = image(top);
            lastAlpha = shown(top);
        }
        Check(whole, "Browsing fast always shows one whole BG over the backdrop: no empty or dimmed frame.");
        Check(continuous, "A BG only fades in, or goes under unchanged; nothing jumps.");
        Check(leased && liveBackgrounds() <= KeptAtMost,
              "Every drawn BG stays leased and the kept pictures stay bounded while browsing fast.");
        // The fade running when browsing stops ends, the BG under it leaves (where it shows), then the last one fades in.
        constexpr int ThreeFades = 12;
        int frames = 0;
        while (image(top) != handle(L"bg-run-999.jpg") || shown(top) < 1)
        {
            if (++frames > ThreeFades)
                break;
            preview.Update(Quarter);
        }
        Check(frames <= ThreeFades, "After browsing stops the last selection is in within three fades.");
        settle();
        Check(!under.IsVisible() && shown(top) == 1, "Then the last selection alone is left.");
        preview.Reset();
        Check(liveBackgrounds() == 0, "Leaving song select releases every BG picture.");
    }

    void TestBackgroundAfterReentry(SongSelectPurpose purpose)
    {
        ReleasingRenderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        texts.SetLanguage(Language::English);
        OptionSettings options("build/background-reentry-test-unused.ini", assets);
        SongSelectionState selection;
        SongCatalogEntry song;
        song.music.names.push_back("Re-entry test");
        SongCatalogPattern pattern;
        pattern.pattern.backgroundFile = "reentry.jpg";
        pattern.backgroundPath = options.SongsRoot() / L"Re-entry test/BG/reentry.jpg";
        pattern.patternPath = options.SongsRoot() / L"Re-entry test/Chart/Set/reentry.ymp";
        song.patterns.push_back(std::move(pattern));
        EditCatalog(selection, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals, selection, CreateSongSelectRole(purpose)->Features(), texts, options, skinSelection, theme,
            PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        view.RebuildVisibleSongs();
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas) throw std::runtime_error("Re-entry Canvas missing.");
        auto *jacket = Find(canvas->Root(), "PreviewImage");
        auto *page = Find(canvas->Root(), "SongBackground");
        if (!jacket || !page) throw std::runtime_error("Re-entry background nodes missing.");
        const auto shown = [](const Visual2DNode &node) {
            return node.GetComponent<SpriteVisualComponent>()->Style().normalImage.value;
        };
        const auto before = shown(*page);
        Check(before != 0 && renderer.Live(before), "Song select shows the selected chart's background.");
        const auto backgroundSteps = [&renderer]() -> std::vector<std::uint32_t> {
            for (const auto &[file, steps] : renderer.steps)
                if (file.filename() == L"reentry.jpg")
                    return steps;
            return {};
        };
        // Initialize reads the first picture for the window, before its first layout.
        Check(backgroundSteps() == std::vector<std::uint32_t>{2048}, "The first entry reads the background for the window.");
        Check(shown(*jacket) == before, "The jacket shows the same picture as the page background.");
        const auto alpha = [](const Visual2DNode &node) {
            return node.GetComponent<SpriteVisualComponent>()->Style().normal.alpha;
        };
        {
            const InputState rest;
            for (int step = 0; step < 4; ++step)
                static_cast<void>(view.Update(rest, ChartBackgroundCrossfade::FadeSeconds));
        }
        Check(alpha(*page) == 1, "The first BG fades fully in.");
        // The window grows while song select is away; then song select is entered again (BeginScene before OnResize).
        visuals.OnResize(2560, 1440);
        view.RebuildVisibleSongs();
        windowSize.SetClientSize({2560, 1440});
        view.OnResize(2560, 1440);
        // Song select's lease keeps the picture it showed (nothing else can release it); the frames after the entry
        // read the larger step for the new window.
        Check(shown(*page) == before && renderer.Live(before), "Re-entry keeps showing the picture until the larger read.");
        Check(alpha(*page) == 1, "Re-entering song select on the same chart keeps its BG fully in, without a new fade.");
        const InputState idle;
        constexpr int ReadFrames = 8;
        for (int frame = 0; frame < ReadFrames && backgroundSteps().size() < 2; ++frame)
            static_cast<void>(view.Update(idle, 0));
        static_cast<void>(view.Update(idle, 0));
        Check(backgroundSteps() == std::vector<std::uint32_t>{2048, 4096},
              "Re-entry after the window grew reads the background once, for the new window.");
        const auto after = shown(*page);
        Check(after != before && renderer.Live(after), "Re-entering song select shows the background read for the new window.");
        Check(shown(*jacket) == after && page->IsVisible(), "The page background and jacket show the new picture.");
        Check(alpha(*page) == 1, "The larger read replaces the BG in place, without a new fade.");
        Check(jacket->IsVisible(), "The page background and jacket show the new picture.");
        view.Shutdown();
    }

    void TestBackgroundPreview(SongSelectPurpose purpose)
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        const BuiltInAssets assets = InstallTestAssets();
        TextCatalog texts{assets};
        texts.SetLanguage(Language::English);
        OptionSettings options("build/background-test-unused.ini", assets);
        SongSelectionState selection;
        SongCatalogEntry song;
        song.music.names.push_back("Background test");
        for (const auto *file : {"preview-wide.jpg", "preview-portrait.jpg", "", "preview-cpu-fail.jpg", "preview-gpu-fail.jpg"})
        {
            SongCatalogPattern pattern;
            pattern.pattern.backgroundFile = file;
            if (!pattern.pattern.backgroundFile.empty())
                pattern.backgroundPath = options.SongsRoot() / L"Background test/BG" / file;
            pattern.patternPath = options.SongsRoot() / L"Background test/Chart/Set/background.ymp";
            song.patterns.push_back(std::move(pattern));
        }
        song.patterns.front().pattern.judgementLevel = JudgeLevel{40.37};
        song.patterns.front().pattern.backgroundOffsetX = 70;
        song.patterns.front().pattern.backgroundOffsetY = -25;
        song.patterns.front().bpmRange = std::pair{120.0, 180.0};
        song.patterns.front().pattern.baseBpm = 150.0;
        song.patterns.front().chartEndSeconds = 125.9;
        EditCatalog(selection, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals, selection, CreateSongSelectRole(purpose)->Features(), texts, options, skinSelection, theme,
            PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas) throw std::runtime_error("Background Canvas missing.");
        const auto detail = [&](const char *name) -> std::wstring_view {
            const auto *node = Find(canvas->Root(), name);
            if (!node || !node->GetComponent<TextVisualComponent>()) throw std::runtime_error("Missing detail label.");
            return node->GetComponent<TextVisualComponent>()->Text();
        };
        Check(detail("Detail.JudgeLevel.Value") == L"40.37" && detail("Detail.BPM.Value") == L"150", "Selected pattern details use real data.");
        {
            // The first figure is the chart's Base BPM; its BPM range is the tooltip.
            Check(detail("Detail.BPM.Caption") == L"Base BPM", "The first figure is labelled Base BPM.");
            InputState input;
            Rest(view, input, Centre(*Find(canvas->Root(), "Detail.BPM.Value")));
            const auto *tip = ShownTooltip(canvas->Root());
            Check(tip != nullptr && tip->Text() == L"BPM 120–180", "Resting on Base BPM shows the chart's BPM range.");
            Rest(view, input, Centre(*Find(canvas->Root(), "Detail.Length.Value")));
            Check(ShownTooltip(canvas->Root()) == nullptr, "Other figures have no range tooltip.");
        }
        Check(detail("Detail.Length.Value") == L"2:05", "Selected pattern details use real data.");
        {
            // The figures sit in a 448-wide table: strong rules above and below, light ones between the rows and
            // the cells, three above two.
            const auto *information = Find(canvas->Root(), "SongInformation");
            if (!information) throw std::runtime_error("Song information column missing.");
            const auto column = information->BoundsInCanvas();
            const float tableLeft = column.x + column.width * .5F - 224.0F;
            const float tableTop = column.y + column.height - 419.5F;
            std::array<Rect, 6> rules{};
            for (std::size_t i = 0; i < rules.size(); ++i)
            {
                const auto *rule = Find(canvas->Root(), ("Detail.Rule." + std::to_string(i)).c_str());
                if (rule == nullptr)
                    throw std::runtime_error("Every figure table rule is shown for a chart.");
                Check(rule->IsVisible(), "Every figure table rule is shown for a chart.");
                rules[i] = rule->BoundsInCanvas();
            }
            Check(std::abs(rules[0].x - tableLeft) < .01F && std::abs(rules[0].width - 448.0F) < .01F &&
                  std::abs(rules[0].y + 1.0F - tableTop) < .01F,
                  "Strong rules close the figure table above and below.");
            Check(std::abs(rules[1].y - (tableTop - 137.0F)) < .01F,
                  "Strong rules close the figure table above and below.");
            Check(std::abs(rules[2].y - (tableTop - 69.0F)) < .01F &&
                  std::abs(rules[3].x - (tableLeft + 448.0F / 3.0F)) < .01F &&
                  std::abs(rules[4].x - (tableLeft + 896.0F / 3.0F)) < .01F,
                  "Light rules divide the two rows and the upper row's three cells.");
            const auto spans = [](const Rect &rule, const float top, const float bottom) {
                return std::abs(rule.y + rule.height - top) < .01F && std::abs(rule.y - bottom) < .01F;
            };
            const float rowRule = tableTop - 68.0F;
            Check(spans(rules[3], tableTop, rowRule) && spans(rules[4], tableTop, rowRule), "The upper row's rules end at the row rule.");
            Check(std::abs(rules[5].x - (tableLeft + 224.0F)) < .01F && spans(rules[5], rowRule, tableTop - 137.0F),
                  "One rule halves the lower row.");
            const auto *artistIcon = Find(canvas->Root(), "ArtistIcon");
            const bool hasArtist = !detail("SelectedArtist").empty();
            Check(artistIcon != nullptr && artistIcon->IsVisible() == hasArtist &&
                      artistIcon->BoundsInCanvas().x + 16.0F < column.x + column.width * .5F,
                  "A music note stands before the artist name, as the quill does before the creator.");
        }
        const auto *keyPanel = Find(canvas->Root(), "Options.Taiko.Keys.Panel");
        if (!keyPanel)
            throw std::runtime_error("Taiko key settings modal missing.");
        // Column heads: the Gameplay key faces at one height, Kat raised above Don as on the input panel.
        constexpr std::array<Rect, 4> gameplayKeys{{
            {16, 68, 39, 70}, {68, 92, 39, 70}, {120, 92, 39, 70}, {172, 68, 39, 70}}};
        constexpr float columnWidth = (432.0F - 48.0F - 30.0F) / 4.0F, faceScale = 24.0F / 70.0F;
        const auto panelHeight = keyPanel->NodeSize().height;
        std::size_t keyIndex{};
        for (const auto &child : keyPanel->Children())
        {
            if (child->Name() != "Options.Taiko.KeyImage") continue;
            Check(keyIndex < gameplayKeys.size(), "Unexpected extra Gameplay key image.");
            const auto actual = child->Bounds();
            const auto expected = gameplayKeys[keyIndex];
            const float centre = 24.0F + columnWidth * .5F + (columnWidth + 10.0F) * static_cast<float>(keyIndex++);
            const float top = 78.0F + (expected.y - 68.0F) * faceScale;
            Check(child->IsVisible() && std::abs(actual.x + actual.width * .5F - centre) < .01F &&
                  std::abs(panelHeight - actual.y - actual.height - top) < .01F,
                  "Taiko key settings heads must reuse the Gameplay key faces over their columns.");
            Check(std::abs(actual.width - expected.width * faceScale) < .01F && std::abs(actual.height - 24.0F) < .01F,
                  "Taiko key settings heads must reuse the Gameplay key faces over their columns.");
        }
        Check(keyIndex == gameplayKeys.size(), "Taiko key settings must display all four Gameplay key faces.");
        auto *image = Find(canvas->Root(), "PreviewImage");
        auto *preview = Find(canvas->Root(), "BackgroundPreview");
        if (!image || !preview) throw std::runtime_error("Background nodes missing.");
        auto *sprite = image->GetComponent<SpriteVisualComponent>();
        if (!sprite) throw std::runtime_error("Background sprite missing.");
        auto *pageBackground = Find(canvas->Root(), "SongBackground");
        if (!pageBackground) throw std::runtime_error("Full-screen song background missing.");
        auto *pageSprite = pageBackground->GetComponent<SpriteVisualComponent>();
        if (!pageSprite) throw std::runtime_error("Full-screen song background sprite missing.");
        auto *pageBackdrop = Find(canvas->Root(), "SongBackdrop");
        if (!pageBackdrop) throw std::runtime_error("Song background backdrop missing.");
        InputState input;
        const auto tick = [&] { static_cast<void>(view.Update(input, 0)); };
        // Frames long enough for every step of a BG change to finish.
        const auto settle = [&] {
            for (int step = 0; step < 4; ++step)
                static_cast<void>(view.Update(input, ChartBackgroundCrossfade::FadeSeconds));
        };
        const auto select = [&](std::size_t index) {
            selection.SelectPattern(index);
            view.RefreshSelectionPresentation();
        };
        const auto songBackgrounds = options.SongsRoot() / L"Background test/BG";
        Check(renderer.loaded.size() == 1 && renderer.loaded.back() == songBackgrounds / L"preview-wide.jpg",
              "Artwork must load from where the list says the selected pattern's background is.");
        Check(pageBackground->IsVisible() && pageSprite->Style().normalImage.value == sprite->Style().normalImage.value,
              "The selected pattern image is shared by the full-screen background and existing preview.");
        select(1);
        tick();
        Check(renderer.loaded.size() == 2 && renderer.loaded.back() == songBackgrounds / L"preview-portrait.jpg",
              "Changing a difficulty must load the selected pattern from its song folder's BG.");
        Check(image->IsVisible() && sprite->Style().normalImage.value,
              "Ready artwork fills the jacket.");
        Check(std::abs(sprite->UvScale().x - 1) < .001F && std::abs(sprite->UvScale().y - .5625F) < .001F &&
                  std::abs(sprite->UvOffset().y - .21875F) < .001F,
              "Portrait artwork must use a centered aspect-preserving crop.");
        select(0);
        tick();
        Check(std::abs(sprite->UvScale().x - .5625F) < .001F && std::abs(sprite->UvScale().y - 1) < .001F,
              "Landscape artwork must retain its original aspect ratio.");
        const auto calls = renderer.loaded.size();
        EditCatalog(selection, [&](auto &catalog) { catalog.songs[0].patterns[0].pattern.backgroundOffsetX = 35; });
        EditCatalog(selection, [&](auto &catalog) { catalog.songs[0].patterns[0].pattern.backgroundOffsetY = -15; });
        view.RefreshSelectionPresentation();
        for (int i = 0; i < 10; ++i) tick();
        Check(renderer.loaded.size() == calls, "Ready artwork must not be requested every frame.");
        settle();
        for (const auto width : {900U, 1920U})
        {
            visuals.OnResize(width, 720);
            windowSize.SetClientSize({width, 720});
            view.OnResize(width, 720);
            constexpr float coverSize = song_select::layout::JacketSize - 2 * song_select::layout::JacketBorder;
            Check(image->NodeSize().width == coverSize && image->NodeSize().height == coverSize &&
                      preview->NodeSize().width == song_select::layout::JacketSize + song_select::layout::JacketShadow,
                  "The square cover keeps its size inside the frame's border on every screen width.");
            const auto bg = pageBackground->BoundsInCanvas();
            const auto size = canvas->LogicalSize();
            // Narrower than 16:9, the 16:9 arrangement is scaled down between letterbox bands.
            const float scale = std::min(1.0F, size.width / 1280.0F);
            const float coveredWidth = std::max(size.width, 1280.0F) * scale, coveredHeight = 720.0F * scale;
            // The 16:9 artwork covers the arrangement at its own size, centred: song select does not apply the
            // chart's authored offset (the loading, play and result screens do).
            const float cover = std::max(coveredWidth / 1600, coveredHeight / 900);
            Check(std::abs(bg.width - 1600 * cover) < .01F && std::abs(bg.height - 900 * cover) < .01F,
                  "Selected artwork covers the whole 16:9-or-wider arrangement at its own size and source aspect ratio.");
            Check(std::abs(bg.x + bg.width / 2) < .01F && std::abs(bg.y + bg.height / 2) < .01F,
                  "A chart BG with an authored offset is centred in song select, after the offset changed too.");
            const bool across = bg.x <= -coveredWidth / 2 + .01F && bg.x + bg.width >= coveredWidth / 2 - .01F;
            const bool down = bg.y <= -coveredHeight / 2 + .01F && bg.y + bg.height >= coveredHeight / 2 - .01F;
            Check(across && down, "The centred artwork covers the whole arrangement: no edge is left to the backdrop.");
            const auto edge = pageBackdrop->BoundsInCanvas();
            Check(pageBackdrop->IsVisible() && std::abs(edge.x + coveredWidth / 2) < .01F &&
                      std::abs(edge.width - coveredWidth) < .01F,
                  "A black backdrop fills the arrangement behind the artwork.");
            Check(std::abs(edge.y + coveredHeight / 2) < .01F && std::abs(edge.height - coveredHeight) < .01F,
                  "A black backdrop fills the arrangement behind the artwork.");
            Check(DrawsBelow(*pageBackdrop, *pageBackground) && HasTint(*pageBackdrop, ChartBackgroundEdge),
                  "A black backdrop fills the arrangement behind the artwork.");
            const auto *band = Find(canvas->Root(), "SongSelect.LetterboxBand");
            Check(band && band->IsVisible() == (scale < 1.0F),
                  "Letterbox bands appear only when the screen is narrower than 16:9.");
        }
        {
            // From the chart with an offset to one without (the portrait one) on the 1920-wide screen: the new BG
            // covers the 1920x720 board exactly around its centre too, and the backdrop stays under it.
            select(1);
            tick();
            const auto native = visuals.GetImageSize(pageSprite->Style().normalImage).value_or(Size{});
            const float cover = native.width > 0 ? std::max(1920 / native.width, 720 / native.height) : 0.0F;
            const auto bg = pageBackground->BoundsInCanvas();
            Check(pageBackground->IsVisible() && std::abs(bg.width - native.width * cover) < .01F &&
                      std::abs(bg.height - native.height * cover) < .01F,
                  "A chart without an offset covers the board exactly, as the one with an offset did.");
            Check(std::abs(bg.x + bg.width / 2) < .01F && std::abs(bg.y + bg.height / 2) < .01F && pageBackdrop->IsVisible(),
                  "A chart without an offset is centred, as the one with an offset was.");
        }
        select(2);
        tick();
        Check(!image->IsVisible() && !sprite->Style().normalImage.value,
              "An unassigned background must clear the previous image.");
        Check(pageBackdrop->IsVisible(), "An unassigned BG fades the shown one out instead of cutting to the skin.");
        settle();
        Check(!pageBackground->IsVisible() && !pageSprite->Style().normalImage && !pageBackdrop->IsVisible(),
              "An unassigned BG restores the skin background instead of leaving the previous chart image.");
        for (const auto index : {3U, 4U})
        {
            select(index);
            tick();
            Check(!image->IsVisible(), "Decode/upload errors keep the empty jacket.");
            Check(!pageBackground->IsVisible() && !pageBackdrop->IsVisible(),
                  "Failed BG loads also preserve the screen's existing background.");
            const auto failedCalls = renderer.loaded.size();
            tick();
            view.RefreshSelectionPresentation();
            Check(renderer.loaded.size() == failedCalls, "Failed artwork must not retry every frame.");
        }
        select(0);
        tick();
        selection.SetSearchText(L"no match");
        view.RebuildVisibleSongs();
        Check(!image->IsVisible(), "Empty search results must clear the selected artwork.");
        settle();
        Check(!pageBackground->IsVisible(), "Empty search results fade the full-screen selected BG out.");
        view.Shutdown();
        Check(visuals.CanvasCount() == 0, "Background shutdown must release the Canvas.");
    }
    // One play of the record column's status band: what the record stores and the colour its band must have.
    struct StatusBandCase
    {
        const char *what;
        bool completed, cleared, pauseMenuUsed;
        std::uint32_t accuracyUnits;
        std::size_t maximumCombo;
        Color expected;
        const wchar_t *name; // The first line of the row's tooltip.
        // The gauge that decided the play; a play before today's gauges by default.
        HpGaugeKind judged{HpGaugeKind::Legacy};
    };
    struct StatusBandShown
    {
        Color band;
        std::wstring name;
    };
    constexpr std::size_t StatusBandNotes = 10;
    constexpr std::uint32_t Almost = AccuracyScore::MaximumUnits - 1, Perfect = AccuracyScore::MaximumUnits;
    // The first page of the column for these plays, newest first as listed: each row's band colour and the first line
    // of its tooltip, top row first.
    std::vector<StatusBandShown> RecordBandShown(const std::vector<StatusBandCase> &cases)
    {
        const auto directory=std::filesystem::temp_directory_path()/
            ("YOUMU-record-band-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(directory);
        struct Cleanup { std::filesystem::path path; ~Cleanup(){std::error_code e;std::filesystem::remove_all(path,e);} } cleanup{directory};
        const auto database=directory/"plays.sqlite3", patternPath=directory/"fixture.ymp";
        std::ofstream(patternPath)<<"Mode: Taiko";
        PlayRecord record;record.patternPath=patternPath;record.mode="Taiko";record.chartVersion=record_results::TestChartVersion;
        record.totalNotes=record.processedNotes=StatusBandNotes;
        // The list shows the newest first, so the last listed case is saved first.
        for(auto it=cases.rbegin();it!=cases.rend();++it)
        {
            record.completed=it->completed;record.cleared=it->cleared;record.pauseMenuUsed=it->pauseMenuUsed;
            record.accuracy=AccuracyScore::FromUnits(it->accuracyUnits);record.maximumCombo=it->maximumCombo;
            record.judgedGauge=it->judged;
            record_results::Saved(PlayRecordStore(database), record);
        }
        Renderer renderer;ScreenVisual2DManager visuals;visuals.Initialize(renderer,{1280,720});
        MeshRenderSystem meshes;TextRenderSystem textRendering;AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options(directory / "Option.ini", assets);
        SongSelectionState selection;SongCatalogEntry song;song.music.names.push_back("Record fixture");
        SongCatalogPattern pattern;pattern.patternPath=patternPath;pattern.chartHash=record_results::TestChartHash;pattern.pattern.mode="Taiko";pattern.pattern.name="Recorded";
        song.patterns.push_back(pattern);
        EditCatalog(selection, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals,selection,CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(),texts,options,skinSelection,*themeOwner,database);
        auto &view = *viewOwner;
        view.Initialize({meshes,textRendering,renderer,audio, windowSize});auto *canvas=visuals.FindCanvas(1);
        if(!canvas) throw std::runtime_error("The record band fixture owns its selection canvas.");
        InputState input;
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds{5};
        while(Find(canvas->Root(),"RecordRows")->Children().size()!=cases.size())
        {
            static_cast<void>(view.Update(input,0));
            if(std::chrono::steady_clock::now()>deadline) throw std::runtime_error("The record band page did not publish its rows.");
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        }
        std::vector<StatusBandShown> shown;
        const auto bandOf=[](Visual2DNode &row)
        {
            const auto *sprite=Need(Find(row,"Status"),"A record row has its status band.").GetComponent<SpriteVisualComponent>();
            std::vector<DrawPacket> packets;sprite->AppendDrawPackets(packets);
            if(packets.empty()) throw std::runtime_error("The status band draws.");
            return packets.front().color;
        };
        // Every band first, before any time has passed.
        for(const auto &row:Find(canvas->Root(),"RecordRows")->Children())
            shown.push_back({bandOf(*row),{}});
        std::size_t named=0;
        for(const auto &row:Find(canvas->Root(),"RecordRows")->Children())
        {
            Rest(view,input,{4,4}); // Off the rows, so the last row's tooltip is gone before the next rests.
            Rest(view,input,Centre(*row));
            const auto *tip=ShownTooltip(canvas->Root());
            const std::wstring text=tip?std::wstring(tip->Text()):L"";
            shown[named++].name=text.substr(0,text.find(L'\n'));
        }
        // A 100% play alone has the lamp over its band: an edge and slices whose colours time moves. Time leaves every
        // band as it is.
        const auto differs=[](const Color a,const Color b)
        { return std::abs(a.red-b.red)+std::abs(a.green-b.green)+std::abs(a.blue-b.blue)>.02F; };
        const auto sliceColours=[](Visual2DNode &row)
        {
            std::vector<Color> colours;
            for(const auto &child:row.Children())
            {
                if(child->Name()!=RecordPerfectLamp::SliceName) continue;
                std::vector<DrawPacket> packets;child->GetComponent<SpriteVisualComponent>()->AppendDrawPackets(packets);
                if(!packets.empty()) colours.push_back(packets.front().color);
            }
            return colours;
        };
        const auto &rows=Find(canvas->Root(),"RecordRows")->Children();
        for(std::size_t i=0;i<rows.size();++i)
        {
            const bool perfect=!differs(shown[i].band,ui_colors::theme::PerfectEdge);
            const auto before=sliceColours(*rows[i]);
            Check(before.empty()!=perfect && (Find(*rows[i],RecordPerfectLamp::EdgeName)!=nullptr)==perfect,
                  "Only a 100% play has the moving lamp over its band.");
            static_cast<void>(view.Update(input,0.1));
            const auto after=sliceColours(*rows[i]);
            std::size_t moved=0;
            for(std::size_t slice=0;slice<before.size()&&slice<after.size();++slice) moved+=differs(before[slice],after[slice]);
            Check(after.size()==before.size() && (moved!=0)==perfect,"Time moves the colours of a 100% play's lamp.");
            Check(!differs(shown[i].band,bandOf(*rows[i])),"Time leaves the band itself as it is.");
        }
        view.Shutdown();
        return shown;
    }
    // The lamp of a 100% play: pale colours on white, a white streak, and no jump where the cycle starts again.
    void TestPerfectLampColours()
    {
        const auto differs=[](const Color a,const Color b)
        { return std::abs(a.red-b.red)+std::abs(a.green-b.green)+std::abs(a.blue-b.blue)>.001F; };
        constexpr int Steps=240;
        float palest=1,largestStep=0;
        bool white=false,coloured=false;
        for(int step=0;step<Steps;++step)
        {
            const float turn=static_cast<float>(step)/Steps;
            for(const float position:{0.02F,0.25F,0.5F,0.75F,0.98F})
            {
                const Color now=RecordPerfectLamp::ColorAt(position,turn),next=RecordPerfectLamp::ColorAt(position,turn+1.0F/Steps);
                const float low=std::min({now.red,now.green,now.blue}),high=std::max({now.red,now.green,now.blue});
                palest=std::min(palest,low);
                white=white||low>.999F;
                coloured=coloured||high-low>.3F;
                Check(high>.999F && now.alpha==1,"The lamp is as bright as white everywhere.");
                largestStep=std::max(largestStep,std::abs(now.red-next.red)+std::abs(now.green-next.green)+std::abs(now.blue-next.blue));
                Check(!differs(now,RecordPerfectLamp::ColorAt(position,turn+1)) && !differs(now,RecordPerfectLamp::ColorAt(position,turn+3)),
                      "The lamp is the same one cycle on: nothing jumps where it starts again.");
            }
        }
        Check(palest>.6F && white && coloured,"The colours are pale, and the streak is white.");
        Check(largestStep<.2F,"The colours move in small steps from one moment to the next.");
        // The colours stand in a row down the band at one moment.
        Check(differs(RecordPerfectLamp::ColorAt(.1F,.3F),RecordPerfectLamp::ColorAt(.9F,.3F)),"The top and the bottom differ.");
    }
    // The band is the play's lamp: the first that fits of left early, pause menu used, below the clear line, 100%,
    // full combo, clear. The six states, then the pairs where two conditions meet.
    void TestRecordStatusBand()
    {
        namespace theme = ui_colors::theme;
        const auto same=[](const Color a,const Color b)
        {
            return std::abs(a.red-b.red)<.01F && std::abs(a.green-b.green)<.01F && std::abs(a.blue-b.blue)<.01F;
        };
        const auto run=[&](const std::vector<StatusBandCase> &cases)
        {
            const auto shown=RecordBandShown(cases);
            Check(shown.size()==cases.size(),"Every play of the fixture is listed.");
            for(std::size_t i=0;i<cases.size()&&i<shown.size();++i)
            {
                Check(same(shown[i].band,cases[i].expected),(std::string("The band of this play is wrong: ")+cases[i].what).c_str());
                Check(shown[i].name==cases[i].name,(std::string("The tooltip of this play names the wrong status: ")+cases[i].what).c_str());
            }
        };
        const auto N=StatusBandNotes;
        run({{"left early",false,false,false,Almost,3,theme::Danger,L"Failed"},
             {"pause menu used",true,false,true,Almost,N,theme::InkSoft,L"Practice"},
             {"below the clear line",true,false,false,Almost,N-1,theme::Danger,L"Failed"},
             {"100%",true,true,false,Perfect,N,theme::PerfectEdge,L"100%"},
             {"full combo",true,true,false,Almost,N,theme::FullCombo,L"Full combo"},
             {"clear before today's gauges",true,true,false,Almost,N-1,theme::ClearedNormal,L"Normal clear"}});
        run({{"full combo below the clear line",true,false,false,Almost,N,theme::Danger,L"Failed"},
             {"100% below the clear line",true,false,false,Perfect,N,theme::Danger,L"Failed"},
             {"100% with the pause menu used",true,false,true,Perfect,N,theme::InkSoft,L"Practice"},
             {"left early after the pause menu",false,false,true,Almost,2,theme::Danger,L"Failed"},
             {"left early at 100% of what was played",false,false,false,Perfect,N,theme::Danger,L"Failed"},
             {"100% with a broken combo",true,true,false,Perfect,N-1,theme::PerfectEdge,L"100%"}});
        // A clear has the colour of the gauge that decided it; a full combo and a 100% come before the gauge.
        run({{"Easy clear",true,true,false,Almost,N-1,theme::ClearedEasy,L"Easy clear",HpGaugeKind::Easy},
             {"Normal clear",true,true,false,Almost,N-1,theme::ClearedNormal,L"Normal clear",HpGaugeKind::Normal},
             {"Hard clear",true,true,false,Almost,N-1,theme::ClearedHard,L"Hard clear",HpGaugeKind::Hard},
             {"Lunatic clear",true,true,false,Almost,N-1,theme::ClearedLunatic,L"Lunatic clear",HpGaugeKind::Lunatic},
             {"full combo on Lunatic",true,true,false,Almost,N,theme::FullCombo,L"Full combo",HpGaugeKind::Lunatic},
             {"Hard that ran out",true,false,false,Almost,3,theme::Danger,L"Failed",HpGaugeKind::Hard}});
    }
    void TestRecordHistoryView()
    {
        const auto directory=std::filesystem::temp_directory_path()/
            ("YOUMU-record-view-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(directory);
        struct Cleanup { std::filesystem::path path; ~Cleanup(){std::error_code e;std::filesystem::remove_all(path,e);} } cleanup{directory};
        const auto database=directory/"plays.sqlite3", patternPath=directory/"fixture.ymp";
        std::ofstream(patternPath)<<"Mode: Taiko";
        PlayRecord record;record.patternPath=patternPath;record.mode="Taiko";record.completed=true;record.cleared=true;
        record.totalNotes=record.processedNotes=1;record.chartVersion=record_results::TestChartVersion;
        // The highest Random play keeps a result detail: its row's tooltip lists the judgement counts.
        TaikoPlayResult judged;judged.judgements={5,4,3,2,1,0};judged.okCount=7;judged.poorCount=8;
        const auto judgedDetail=judged.SaveDetail();
        // The counts the record keeps for the list, as PlayRecord::From takes them from the result.
        std::vector<RecordJudgement> judgedCounts;
        for(const auto &count:judged.JudgementCounts()) judgedCounts.push_back({std::string(count.key),count.count});
        // Played in an order that is neither the scores' nor its reverse: the list goes by score (GAME-02.15).
        for(const int i:{3,0,7,5,1,6,2,4})
        {
            record.detail=i==6?judgedDetail:std::string{};
            record.judgements=i==6?judgedCounts:std::vector<RecordJudgement>{};
            record.pauseMenuUsed=i==6;record.maximumCombo=i==6?321:0;
            record.options.random.enabled=i%2==0;record.judgeLevel=record.options.random.enabled?JudgeLevel{70}:JudgeLevel{50};
            // One plain play used three strokes; every row shows its count, the default 2 included.
            SetTaikoMaxStrokes(record.options,i==3?3:2);
            // The highest play was left early.
            record.completed=record.cleared=i!=7;
            record.accuracy=AccuracyScore::FromRate(.90+i*.001);record.score=static_cast<std::uint32_t>(90'000'000+i*1'000);
            record_results::Saved(PlayRecordStore(database), record);
        }
        Renderer renderer;ScreenVisual2DManager visuals;visuals.Initialize(renderer,{1280,720});
        MeshRenderSystem meshes;TextRenderSystem textRendering;AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options(directory / "Option.ini", assets);
        SongSelectionState selection;SongCatalogEntry song;song.music.names.push_back("Record fixture");
        SongCatalogPattern pattern;pattern.patternPath=patternPath;pattern.chartHash=record_results::TestChartHash;pattern.pattern.mode="Taiko";pattern.pattern.name="Recorded";
        song.patterns.push_back(pattern);pattern.patternPath=directory/"other.ymp";pattern.chartHash=std::string(64,'d');song.patterns.push_back(pattern);
        EditCatalog(selection, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        for (int i=0;i<20;++i)
        {
            auto extra=selection.Catalog().songs.front();
            extra.music.names={"Record fixture "+std::to_string(i)};
            EditCatalog(selection, [&](auto &catalog) { catalog.songs.push_back(std::move(extra)); });
        }
        selection.SetSearchText(L"Record");
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals,selection,CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(),texts,options,skinSelection,theme,database);
        auto &view = *viewOwner;
        view.Initialize({meshes,textRendering,renderer,audio, windowSize});auto *canvas=visuals.FindCanvas(1);
        Check(canvas!=nullptr,"Record history owns its selection canvas.");InputState input;
        const auto rows=[&]{return Find(canvas->Root(),"RecordRows")->Children().size();};
        const auto wait=[&](std::size_t expected){
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds{5};
            do{static_cast<void>(view.Update(input,0));if(rows()==expected)return;std::this_thread::sleep_for(std::chrono::milliseconds{1});}
            while(std::chrono::steady_clock::now()<deadline);
            throw std::runtime_error("Record history page did not publish the expected rows.");
        };
        wait(6);
        // The status is the colour of the band at the plate's slanted end; the chip is gone.
        const auto bandColour=[&](Visual2DNode &row)
        {
            const auto *band=Find(row,"Status");
            const auto *sprite=band?band->GetComponent<SpriteVisualComponent>():nullptr;
            if(!sprite) throw std::runtime_error("A record row has its status band.");
            std::vector<DrawPacket> packets;sprite->AppendDrawPackets(packets);
            if(packets.empty()) throw std::runtime_error("The status band draws.");
            return packets.front().color;
        };
        const auto sameColour=[](const Color a,const Color b)
        {
            const bool redGreen=std::abs(a.red-b.red)<.01F && std::abs(a.green-b.green)<.01F;
            return redGreen && std::abs(a.blue-b.blue)<.01F;
        };
        {
            auto &firstRow=*Find(canvas->Root(),"RecordRows")->Children().front();
            Check(sameColour(bandColour(firstRow),ui_colors::theme::Danger),"A play that was left early has the red band.");
            // The second row is the play that used the pause menu; the third is a plain clear.
            Check(sameColour(bandColour(*Find(canvas->Root(),"RecordRows")->Children()[1]),ui_colors::theme::InkSoft),
                  "A play that used the pause menu has the navy band.");
            Check(sameColour(bandColour(*Find(canvas->Root(),"RecordRows")->Children()[2]),ui_colors::theme::ClearedNormal),
                  "A play cleared before today's gauges has Normal's green band.");
            Check(!Find(firstRow,"StatusText"),"The status chip is gone.");
        }
        auto *next=Find(canvas->Root(),"RecordNext");if(!next)throw std::runtime_error("Record next page control is missing.");Check(next->IsEnabled(),"Actual history has an older page.");
        {
            // The column has no sheet: rows are plates of one width from the left screen edge, 58 apart.
            const auto &recordRows=Find(canvas->Root(),"RecordRows")->Children();
            const auto first=recordRows.front()->BoundsInCanvas();
            bool aligned=true;
            for(std::size_t i=0;i<recordRows.size();++i)
            {
                const auto bounds=recordRows[i]->BoundsInCanvas();
                const bool placed=std::abs(bounds.x+640)<.01F && std::abs(bounds.width-336)<.01F &&
                                  std::abs(first.y-bounds.y-58*static_cast<float>(i))<.01F;
                aligned=aligned && placed && recordRows[i]->GetComponent<SpriteVisualComponent>()!=nullptr;
            }
            Check(aligned && std::abs(first.height-52)<.01F,"Record rows are equal plates from the left screen edge, not following the sheet edge.");
            const auto *pagerPlate=Find(canvas->Root(),"RecordPagerPlate"), *notice=Find(canvas->Root(),"RecordMessagePlate");
            if(!pagerPlate||!notice)throw std::runtime_error("Record plates are missing.");
            Check(pagerPlate->IsVisible() && !notice->IsVisible(),"A history longer than one page puts its page controls on a plate and shows no notice.");
            const auto plate=pagerPlate->BoundsInCanvas(), previous=Find(canvas->Root(),"RecordPrevious")->BoundsInCanvas();
            const auto following=next->BoundsInCanvas();
            Check(plate.x<=previous.x && following.x+following.width<=plate.x+plate.width,"The page plate lies under both page buttons.");
        }
        {
            // Highest first: the fifth row is the three-stroke play. Its count sits between the details and the date.
            const auto &shown=Find(canvas->Root(),"RecordRows")->Children();
            auto &three=*shown[4];
            const auto *strokes=Find(three,"MaxStrokes"), *icon=Find(three,"MaxStrokes.Icon"), *two=Find(*shown[0],"MaxStrokes");
            if(!strokes||!icon) throw std::runtime_error("A changed stroke count shows the afterimage icon and the count.");
            if(!two) throw std::runtime_error("The default two strokes show too.");
            Check(strokes->GetComponent<TextVisualComponent>()->Text()==L"3","A changed stroke count shows the afterimage icon and the count.");
            Check(two->GetComponent<TextVisualComponent>()->Text()==L"2","The default two strokes show too.");
            const auto accuracy=Need(Find(three,"Accuracy"),"The bottom line starts with the accuracy.").BoundsInCanvas();
            const auto count=strokes->BoundsInCanvas();
            const auto date=Need(Find(three,"Date"),"The bottom line ends with the date.").BoundsInCanvas();
            Check(accuracy.x+accuracy.width<=icon->BoundsInCanvas().x && count.x<date.x+date.width,
                  "The stroke count stays between the accuracy and the date.");
        }
        Click(*canvas,*next);static_cast<void>(view.Update(input,0));wait(2);
        Click(*canvas,*Find(canvas->Root(),"RecordPrevious"));static_cast<void>(view.Update(input,0));wait(6);
        const auto viewport=Find(canvas->Root(),"SongViewport")->BoundsInCanvas();
        InputStateTestAccess::Mouse(input,{viewport.x+viewport.width/2,viewport.y+viewport.height/2},-3);
        static_cast<void>(view.Update(input,0));input={};
        const auto contentY=Find(canvas->Root(),"SongContent")->BoundsInCanvas().y;
        const auto selectedSong=selection.FocusedPosition(), selectedPattern=selection.PatternIndex();
        auto *recordPanel = Find(canvas->Root(),"RecordPanel");
        if (!recordPanel) throw std::runtime_error("Record panel missing.");
        const auto recordBounds = recordPanel->BoundsInCanvas();
        // The query button inverts (cobalt fill, white icon) while a filter limits the records.
        const auto queryColours=[&]{
            auto &button=*Find(canvas->Root(),"RecordQuery");
            return std::pair{button.GetComponent<SpriteVisualComponent>()->Style().normal,
                             Find(button,"Icon")->GetComponent<SpriteVisualComponent>()->Style().normal};
        };
        const auto idleColours=queryColours();
        Check(idleColours.first.blue>.9F&&idleColours.second.blue<.7F,"Without a filter the query button is light with a cobalt icon.");
        Click(*canvas,*Find(canvas->Root(),"RecordQuery"));static_cast<void>(view.Update(input,0));
        canvas->Update(0.0); // A frame passes before the next click: the tab groups lay out at their placed size.
        auto *filter = Find(canvas->Root(),"RecordFilter.Overlay");
        if (!filter) throw std::runtime_error("Record filter overlay missing.");
        for (std::size_t field = 0; field < 2; ++field)
        {
            auto *node = Find(canvas->Root(), "RecordFilter.Field." + std::to_string(field));
            Check(node && ui_modal::FieldInput(*node).Style().text.fonts.base == fonts.NumberMedium(),
                  "Record filter fields show their numbers in the number face.");
        }
        Check(filter && filter->IsVisible() && rows()==6,"Record filtering opens separately and leaves records in their assigned area.");
        {
            // Each range row is one switch with its name; a row without a value takes no press and keeps its name in ink.
            auto &first = *Find(canvas->Root(), "RecordFilter.Switch.0");
            auto &rowSwitch = ui_kit::SwitchOf(first);
            Check(!rowSwitch.Caption().empty() && first.Bounds().width > 100, "A record filter row's switch spans its name.");
            const bool was = rowSwitch.IsOn();
            const auto row = first.BoundsInCanvas();
            const auto pressName = [&] {
                Click(*canvas, Point{row.x + row.width - 6, row.y + row.height * .5F});
                static_cast<void>(view.Update(input, 0));
            };
            const Visual2DNode *caption = nullptr;
            for (const auto &child : first.Children())
                caption = child->Name() == "Switch.Caption" ? child.get() : caption;
            Check(caption != nullptr && caption->GetComponent<TextVisualComponent>()->TextColor().alpha == 1,
                  "A record filter row's name is in ink, with or without a value.");
            pressName();
            if (first.IsEnabled())
            {
                Check(rowSwitch.IsOn() != was, "A press on a record filter row's name turns its switch.");
                pressName(); // Back as it was for the rest of this test.
            }
            Check(rowSwitch.IsOn() == was, "A row without a value does not turn; one with a value turns back.");
        }
        Click(*canvas,*FindTab(*canvas,"RecordFilter.Choice.1.Tabs",1));static_cast<void>(view.Update(input,0));
        Check(filter->IsVisible() && rows()==6 &&
                  ui_kit::TabsOf(*Find(canvas->Root(),"RecordFilter.Choice.1.Tabs")).Chosen()==std::size_t{1},
              "Choosing Random On remains a draft until Apply.");
        {
            // Max strokes starts at Any; choosing 2 keeps these default-count records.
            const auto strokes=[&]{return ui_kit::TabsOf(*Find(canvas->Root(),"RecordFilter.MaxStrokes.Tabs")).Chosen();};
            Check(strokes()==std::size_t{0},"Max strokes starts at Any.");
            Click(*canvas,*FindTab(*canvas,"RecordFilter.MaxStrokes.Tabs",2));static_cast<void>(view.Update(input,0));
            Check(strokes()==std::size_t{2},"Clicking a stroke count selects it.");
        }
        Click(*canvas,*Find(canvas->Root(),"RecordFilter.Apply"));static_cast<void>(view.Update(input,0));
        Check(!filter->IsVisible(),"Apply closes only the record filter.");wait(4);
        {
            const auto activeColours=queryColours();
            Check(activeColours.first.blue<.7F&&activeColours.second.blue>.99F&&activeColours.second.red>.99F,
                  "With a filter on the query button turns cobalt with a white icon.");
        }
        Check(recordPanel->BoundsInCanvas().x==recordBounds.x && recordPanel->BoundsInCanvas().width==recordBounds.width,
              "Record results reuse the existing panel without relocating it.");
        Check(Find(canvas->Root(),"SongContent")->BoundsInCanvas().y==contentY && selection.SearchText()==L"Record" &&
              selection.FocusedPosition()==selectedSong,
              "Applying a record filter preserves song list scroll, search and the selected chart.");
        Check(selection.PatternIndex()==selectedPattern,
              "Applying a record filter preserves song list scroll, search and the selected chart.");
        for(const auto &row:Find(canvas->Root(),"RecordRows")->Children())
        {
            const auto *optionLine=Find(*row,"Options");
            Check(optionLine && optionLine->GetComponent<TextVisualComponent>()->Text().find(L"RD")!=std::wstring::npos,"Only the Random plays appear.");
        }
        {
            // A row shows the score on its large line and the accuracy where the judge level was.
            auto &highest=*Find(canvas->Root(),"RecordRows")->Children().front();
            const auto textOf=[&](const char *name){return std::wstring(Find(highest,name)->GetComponent<TextVisualComponent>()->Text());};
            Check(textOf("Score")==L"90,006,000","The highest Random play shows its score on the large line.");
            Check(textOf("Accuracy")==AccuracyText(AccuracyScore::FromRate(.90+6*.001)),"The bottom line gives the accuracy.");
            Check(textOf("Options")==L"RD","The top line ends with the play's options in two capitals.");
            // Resting on the row hints what it does not show.
            Rest(view,input,Centre(highest));
            const auto *tip=ShownTooltip(canvas->Root());
            const std::wstring hint=tip?std::wstring(tip->Text()):L"";
            // This play used the pause menu, so its status name is Practice.
            Check(hint.starts_with(L"Practice\nJudge 70.00 · Combo 321\nMAX 5 · PERFECT 4\nGREAT 3 · GOOD 2\nBAD 1 · OK 7\nMISS 0 · POOR 8\nRD\nStroke 2\n"),
                  "A record row's tooltip gives the judge level, combo, judgement counts, options and strokes, not the mode.");
            Check(hint.find(L" UTC · Pause menu used")!=std::wstring::npos,"The tooltip ends with the play time and the pause menu use.");
            {
                // The record tooltip is large and sits to the right of its row.
                auto *tooltip=Find(canvas->Root(),"Tooltip");
                const auto *plate=tooltip?Find(*tooltip,"Tooltip.Plate"):nullptr;
                if(!tip||!plate) throw std::runtime_error("The record tooltip is large, to the right of the row.");
                const auto row=highest.BoundsInCanvas(), shown=plate->BoundsInCanvas();
                Check(shown.x>=row.x+row.width && tip->FontSize()==15.0F,"The record tooltip is large, to the right of the row.");
            }
            input={};
            Click(*canvas,highest);
            const auto opened=view.Update(input,0);
            Check(Asks<SongSelectCommand::OpenRecord>(opened),"Clicking a record row asks to open its result.");
            Check(std::get<SongSelectCommand::OpenRecord>(*opened).record.score==90'006'000,"The clicked row hands over its record.");
            Check(!view.Update(input,0),"The clicked record is handed over once.");
        }
        selection.SelectPattern(1);view.RefreshSelectionPresentation();static_cast<void>(view.Update(input,0));wait(0);
        {
            const auto *notice=Find(canvas->Root(),"RecordMessagePlate");
            const auto plate=notice->BoundsInCanvas();
            Check(notice->IsVisible() && Find(canvas->Root(),"NoRecord")->IsVisible() && !Find(canvas->Root(),"RecordPagerPlate")->IsVisible(),
                  "A chart without history shows its notice on a plate and no page controls.");
            Check(std::abs(plate.x+640)<.01F && std::abs(plate.width-336)<.01F && std::abs(plate.height-52)<.01F,
                  "The notice plate takes the first record row's place.");
        }
        view.Shutdown();
    }
    // Coming back from a play rebuilds the list: the focused song keeps the difficulty that was played.
    void TestRebuildKeepsDifficulty()
    {
        SongSelectionState state;
        for (int song = 0; song < 3; ++song)
        {
            SongCatalogEntry entry;
            entry.music.names = {"Rebuild " + std::to_string(song)};
            entry.patterns.resize(3);
            // The search reads chart names too, so these share no word with the song names below.
            entry.patterns[0].pattern.name = "Easy";
            entry.patterns[1].pattern.name = "Normal";
            entry.patterns[2].pattern.name = "Hard";
            EditCatalog(state, [&](auto &catalog) { catalog.songs.push_back(std::move(entry)); });
        }
        state.RebuildVisibleSongs();
        state.SelectVisibleSong(1);
        state.SelectPattern(2);
        state.RebuildVisibleSongs();
        Check(state.FocusedPosition() == 1 && state.PatternIndex() == 2,
              "Rebuilding the list must keep the focused song's selected difficulty.");
        state.SetSearchText(L"Rebuild 0");
        state.RebuildVisibleSongs();
        Check(state.VisibleSongs().size() == 1 && state.PatternIndex() == 0,
              "A song that left the list must fall back to the first difficulty of the new focus.");
    }

    void TestOptionsToggle(MusicSelectView &view, Visual2DCanvas &canvas)
    {
        auto *button = Find(canvas.Root(), "OptionSelect");
        auto *panel = Find(canvas.Root(), "Options.Panel");
        if (!button || !panel)
            throw std::runtime_error("Options toggle controls missing.");
        const auto *mode = Find(canvas.Root(), "GameModeSelect");
        if (mode == nullptr)
            throw std::runtime_error("Mode and the gear must have separate footer bounds.");
        Check(mode->BoundsInCanvas().x + mode->BoundsInCanvas().width <= button->BoundsInCanvas().x, "Mode and the gear must have separate footer bounds.");
        const auto *playOptions = Find(canvas.Root(), "PlayOptions");
        Check(playOptions && mode->BoundsInCanvas().x + mode->BoundsInCanvas().width <= playOptions->BoundsInCanvas().x &&
                  playOptions->BoundsInCanvas().x + playOptions->BoundsInCanvas().width <= button->BoundsInCanvas().x,
              "Mode, Play options and the gear sit side by side in the footer.");
        Check(Find(canvas.Root(), "RecordQuery") != nullptr, "History panel exposes its condition query action.");
        InputState keys;
        InputStateTestAccess::Key(keys,VK_LCONTROL,true);
        InputStateTestAccess::Key(keys,'O',true);
        static_cast<void>(view.Update(keys,.2));
        InputStateTestAccess::Begin(keys);
        InputStateTestAccess::Key(keys,'O',false);
        static_cast<void>(view.Update(keys,.2));
        Check(panel->IsVisible(), "Ctrl+O opens global settings independently of play options.");
        InputStateTestAccess::Begin(keys);
        InputStateTestAccess::Key(keys,'O',true);
        static_cast<void>(view.Update(keys,.2));
        InputStateTestAccess::Begin(keys);
        InputStateTestAccess::Key(keys,'O',false);
        static_cast<void>(view.Update(keys,.2));
        Check(!panel->IsVisible(), "Ctrl+O closes global settings.");
    }
    // A right-click on a record row asks at once whether to delete that record (user request). Only Delete
    // deletes it, from the record database; the page is read again, a page left empty steps back, a filter stays,
    // and a failed delete keeps the record and says so.
    void TestRecordDeletion()
    {
        namespace fs = std::filesystem;
        const auto directory = fs::temp_directory_path() /
            ("YOUMU-record-delete-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(directory);
        const auto database = directory / "plays.sqlite3", patternPath = directory / "fixture.ymp";
        struct Cleanup
        {
            fs::path path, database;
            ~Cleanup()
            {
                std::error_code e;
                fs::permissions(database, fs::perms::owner_all, e);
                fs::remove_all(path, e);
            }
        } cleanup{directory, database};
        std::ofstream(patternPath) << "Mode: Taiko";
        PlayRecord record;
        record.patternPath = patternPath;
        record.mode = "Taiko";
        record.chartVersion = record_results::TestChartVersion;
        record.completed = record.cleared = true;
        record.totalNotes = record.processedNotes = 1;
        record.playedAtMilliseconds = 1'795'000'000'000;
        // Not played in the order of the scores: the list goes by score (GAME-02.15).
        for (const int i : {4, 7, 0, 2, 6, 1, 5, 3})
        {
            record.options.random.enabled = i % 2 == 0;
            record.playedAtMilliseconds += 60'000;
            record.accuracy = AccuracyScore::FromRate(.90 + i * .001);
            record.score = static_cast<std::uint32_t>(90'000'000 + i * 1'000);
            record_results::Saved(PlayRecordStore(database), record);
        }
        const auto stored = [&] { return record_results::Records(PlayRecordStore(database).Query(record_results::Chart(patternPath), "Taiko", "", 0, 20)); };
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options(directory / "Option.ini", assets);
        SongSelectionState selection;
        SongCatalogEntry song;
        song.music.names.push_back("Delete fixture");
        SongCatalogPattern pattern;
        pattern.patternPath = patternPath;
        pattern.chartHash = record_results::TestChartHash;
        pattern.pattern.mode = "Taiko";
        pattern.pattern.name = "Recorded";
        song.patterns.push_back(pattern);
        EditCatalog(selection, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals, selection, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts,
                                                                 options, skinSelection, theme, database);
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        Check(canvas != nullptr, "Record deletion owns its selection canvas.");
        InputState input;
        const auto rows = [&]() -> std::vector<Visual2DNode *> {
            std::vector<Visual2DNode *> shown;
            for (const auto &row : Need(Find(canvas->Root(), "RecordRows"), "The record rows exist.").Children())
                shown.push_back(row.get());
            return shown;
        };
        const auto textOf = [](Visual2DNode &node, const char *name)
        {
            const auto *child = Find(node, name);
            return child ? std::wstring(child->GetComponent<TextVisualComponent>()->Text()) : std::wstring{};
        };
        const auto waitFor = [&](const auto &done, const char *message)
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
            do
            {
                static_cast<void>(view.Update(input, 0));
                if (done())
                    return;
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            } while (std::chrono::steady_clock::now() < deadline);
            throw std::runtime_error(message);
        };
        const auto topScore = [&](std::uint32_t score)
        {
            return [&, score]
            {
                const auto shown = rows();
                return !shown.empty() && textOf(*shown.front(), "Score") == ScoreText(score);
            };
        };
        const auto rightClick = [&](const Visual2DNode &node)
        {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Mouse(input, Centre(node), 0);
            InputStateTestAccess::RightButton(input, true);
            static_cast<void>(view.Update(input, 0));
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::RightButton(input, false);
            static_cast<void>(view.Update(input, 0));
        };
        const auto press = [&](std::uint16_t key)
        {
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Key(input, key, true);
            static_cast<void>(view.Update(input, 0));
            InputStateTestAccess::Begin(input);
            InputStateTestAccess::Key(input, key, false);
            static_cast<void>(view.Update(input, 0));
        };
        const auto alert = [&]() -> Visual2DNode & { return Need(AlertEntry(*canvas), "The alert exists."); };
        const auto answer = [&](const char *button)
        {
            Click(*canvas, Need(Find(canvas->Root(), button), "The confirmation has its buttons."));
            static_cast<void>(view.Update(input, 0));
        };
        waitFor([&] { return rows().size() == 6; }, "The first record page did not show.");

        // Highest first: the top row is the play with the best score, not the last one. The confirmation names the chart and the play.
        rightClick(*rows().front());
        Check(alert().IsVisible() && textOf(canvas->Root(), "Alert.Title") == L"Delete record?",
              "A right-click on a record row asks at once whether to delete that record.");
        Check(textOf(canvas->Root(), "Alert.Message").find(L"cannot be undone") != std::wstring::npos,
              "The confirmation says a deleted record cannot come back.");
        {
            const auto highest = stored().front();
            auto *box = Find(canvas->Root(), "Alert.Detail");
            const auto detail = box ? textOf(*box, "Text") : std::wstring{};
            const auto line = RankText(highest.accuracy, texts) + L" · " + ScoreText(highest.score) + L" · " +
                              AccuracyText(highest.accuracy);
            const bool named = detail.starts_with(L"Delete fixture [Recorded]\n" + line + L"\nNormal clear\n"); // A record before today's gauges.
            Check(named && detail.ends_with(L" UTC"),
                  "The confirmation lists the chart, the rank, score and accuracy, the status and the play time.");
        }
        // Enter, Esc and Cancel leave the record.
        static_cast<void>(view.Update(input, 0));
        press(VK_RETURN);
        Check(!alert().IsVisible() && stored().size() == 8, "Enter keeps the record.");
        rightClick(*rows().front());
        static_cast<void>(view.Update(input, 0));
        press(VK_ESCAPE);
        Check(!alert().IsVisible() && stored().size() == 8, "Esc keeps the record.");
        rightClick(*rows().front());
        static_cast<void>(view.Update(input, 0));
        answer("Alert.Button1");
        Check(!alert().IsVisible() && stored().size() == 8, "Cancel keeps the record.");
        // Delete removes it, and the page is read again at once.
        rightClick(*rows().front());
        static_cast<void>(view.Update(input, 0));
        answer("Alert.Button0");
        waitFor(topScore(90'006'000), "The page did not show the record after the deleted one.");
        Check(stored().size() == 7 && rows().size() == 6, "Delete removes that one record and the page is read again.");

        // The last row of the last page: the page before it is shown.
        Click(*canvas, Need(Find(canvas->Root(), "RecordNext"), "Seven records have a second page."));
        static_cast<void>(view.Update(input, 0));
        waitFor([&] { return rows().size() == 1; }, "The second record page did not show.");
        rightClick(*rows().front());
        static_cast<void>(view.Update(input, 0));
        answer("Alert.Button0");
        waitFor([&] { return rows().size() == 6 && textOf(canvas->Root(), "RecordPage") == L"1"; },
                "Deleting the last row of the last page did not step back a page.");
        Check(stored().size() == 6 && !Need(Find(canvas->Root(), "RecordNext"), "Next exists.").IsVisible(),
              "With six records left there is one page.");

        // Back from a play, its record is at its place by score, not on top; deleting it closes the gap.
        const auto shows = [&](const std::vector<std::uint32_t> &scores)
        {
            const auto shown = rows();
            return std::ranges::equal(shown, scores, [&](Visual2DNode *row, const std::uint32_t score)
                                      { return textOf(*row, "Score") == ScoreText(score); });
        };
        view.SetVisible(false);
        record.options.random.enabled = false;
        record.score = 90'003'500;
        record_results::Saved(PlayRecordStore(database), record);
        view.SetVisible(true);
        waitFor([&] { return shows({90'006'000, 90'005'000, 90'004'000, 90'003'500, 90'003'000, 90'002'000}); },
                "A new record did not show at its place by score.");
        rightClick(*rows()[3]);
        static_cast<void>(view.Update(input, 0));
        answer("Alert.Button0");
        waitFor([&] { return shows({90'006'000, 90'005'000, 90'004'000, 90'003'000, 90'002'000, 90'001'000}); },
                "Deleting a record in the middle did not keep the others in order.");

        // A filter stays on: the deleted record goes and the rest of the filtered page stays.
        Click(*canvas, Need(Find(canvas->Root(), "RecordQuery"), "The query button exists."));
        static_cast<void>(view.Update(input, 0));
        canvas->Update(0.0); // A frame passes before the next click: the tab groups lay out at their placed size.
        Click(*canvas, Need(FindTab(*canvas, "RecordFilter.Choice.1.Tabs", 1), "Random On exists."));
        static_cast<void>(view.Update(input, 0));
        Click(*canvas, Need(Find(canvas->Root(), "RecordFilter.Apply"), "Apply exists."));
        static_cast<void>(view.Update(input, 0));
        waitFor([&] { return rows().size() == 3; }, "The Random filter did not show its three plays.");
        rightClick(*rows().front());
        static_cast<void>(view.Update(input, 0));
        answer("Alert.Button0");
        waitFor([&] { return rows().size() == 2; }, "The filtered page did not drop the deleted record.");
        bool filtered = stored().size() == 5;
        for (auto *row : rows())
            filtered = filtered && textOf(*row, "Options") == L"RD";
        Check(filtered, "After a delete the filter still limits the page.");

        // A database that cannot be written keeps the record and says so.
        fs::permissions(database, fs::perms::owner_read | fs::perms::group_read | fs::perms::others_read);
        rightClick(*rows().front());
        static_cast<void>(view.Update(input, 0));
        answer("Alert.Button0");
        waitFor([&] { return alert().IsVisible() && textOf(canvas->Root(), "Alert.Title") == L"Record not deleted"; },
                "A failed delete was not reported.");
        Check(stored().size() == 5, "A failed delete keeps the record.");
        fs::permissions(database, fs::perms::owner_all);
        view.Shutdown();
    }
    // Song select with one song of two charts, the first with 20 records in the database, scores 90,000,000 +
    // i * 1,000 (Random on for even i): four pages of 6, 6, 6 and 2.
    class RecordPages final
    {
      public:
        RecordPages()
        {
            std::ofstream(chart_) << "Mode: Taiko";
            for (std::uint32_t i = 0; i < 20; ++i)
                record_results::Saved(PlayRecordStore(database_), Record(90'000'000 + i * 1'000, i % 2 == 0));
            visuals_.Initialize(renderer_, {1280, 720});
            SongCatalogEntry song;
            song.music.names.push_back("Page fixture");
            for (const auto &path : {chart_, folder_.Path() / L"other.ymp"})
            {
                SongCatalogPattern pattern;
                pattern.patternPath = path;
                pattern.chartHash = path == chart_ ? record_results::TestChartHash : std::string(64, 'd');
                pattern.pattern.mode = "Taiko";
                pattern.pattern.name = "Recorded";
                song.patterns.push_back(std::move(pattern));
            }
            EditCatalog(selection_, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
            view_.emplace(visuals_, selection_, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts_,
                          options_, skins_, theme_, database_);
            view_->Initialize({meshes_, textRendering_, renderer_, audio_, window_});
            AwaitPage(L"1", 90'019'000);
        }
        ~RecordPages() { view_->Shutdown(); }
        RecordPages(const RecordPages &) = delete;
        RecordPages &operator=(const RecordPages &) = delete;

        [[nodiscard]] PlayRecord Record(const std::uint32_t score, const bool random = false) const
        {
            PlayRecord record;
            record.patternPath = chart_;
            record.mode = "Taiko";
            record.chartVersion = record_results::TestChartVersion;
            record.completed = record.cleared = true;
            record.totalNotes = record.processedNotes = 1;
            record.options.random.enabled = random;
            record.score = score;
            return record;
        }
        // A play that ends: song select is left, the result screen queues the save, and Back comes here at once.
        void Play(const PlayRecord &record)
        {
            view_->SetVisible(false);
            slot_.PutSave(save_ = writer_.Enqueue(database_, record));
            Return();
        }
        // Two plays before Back (Retry on the first one's result).
        void PlayTwice(const PlayRecord &first, const PlayRecord &second)
        {
            view_->SetVisible(false);
            slot_.PutSave(writer_.Enqueue(database_, first));
            slot_.PutSave(save_ = writer_.Enqueue(database_, second));
            Return();
        }
        // Back from another screen, as MusicSelectScene::BeginScene and the resize after it do.
        void Leave() { view_->SetVisible(false); }
        void Return()
        {
            view_->SetVisible(true);
            view_->ShowSavedRecord(slot_.TakeSave());
            view_->OnResize(1280, 720);
        }
        void Frame() { static_cast<void>(view_->Update(input_, 0)); }
        // Waits until the page `label` shows a row of `score`.
        void AwaitPage(const std::wstring &label, const std::uint32_t score)
        {
            const auto shows = [&] {
                const auto scores = Scores();
                return Page() == label && std::ranges::find(scores, ScoreText(score)) != scores.end();
            };
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
            Frame(); // What was asked for before this call starts here; the rows still there are the earlier ones.
            while (!shows())
            {
                if (std::chrono::steady_clock::now() > deadline)
                    throw std::runtime_error("Record page " + std::to_string(std::stoi(label)) + " with score " +
                                             std::to_string(score) + " did not show; the page is " +
                                             std::to_string(std::stoi(Page())) + ".");
                Frame();
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
        }
        // The save ended and everything it could start has run.
        void AwaitSave()
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
            while (!save_->Finished() && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            Check(save_->Finished(), "The save ends.");
            for (int frame = 0; frame < 100; ++frame)
            {
                Frame();
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
        }
        void Press(const char *name)
        {
            Click(Canvas(), Need(Find(Canvas().Root(), name), "The control exists."));
            Frame();
        }
        void FilterRandom()
        {
            Press("RecordQuery");
            Canvas().Update(0.0); // The tab groups lay out at their placed size.
            Click(Canvas(), Need(FindTab(Canvas(), "RecordFilter.Choice.1.Tabs", 1), "Random On exists."));
            Frame();
            Press("RecordFilter.Apply");
        }
        void OpenFilter()
        {
            Press("RecordQuery");
            Canvas().Update(0.0); // The tab groups lay out at their placed size.
        }
        // Turns a switch of Play options over and closes the panel with Done.
        void TurnPlayOption(const char *tab, const char *name)
        {
            Press("PlayOptions");
            Canvas().Update(0.0);
            Press(tab);
            Canvas().Update(0.0);
            Press(name);
            Press("PlayOptions.Apply");
        }
        [[nodiscard]] bool CurrentOptionsOn()
        {
            return ui_kit::SwitchOf(Need(Find(Canvas().Root(), "RecordFilter.CurrentOptions"), "The switch exists.")).IsOn();
        }
        [[nodiscard]] std::optional<std::size_t> RandomTab()
        {
            return ui_kit::TabsOf(Need(Find(Canvas().Root(), "RecordFilter.Choice.1.Tabs"), "The tabs exist.")).Chosen();
        }
        void PressRandomTab(const std::size_t tab)
        {
            Click(Canvas(), Need(FindTab(Canvas(), "RecordFilter.Choice.1.Tabs", tab), "The tab exists."));
            Frame();
        }
        [[nodiscard]] bool FilterFieldUsable() { return Need(Find(Canvas().Root(), "RecordFilter.Field.0"), "The field exists.").IsEnabled(); }
        // The query button is inverted while the filter limits the records.
        [[nodiscard]] bool FilterShownActive()
        {
            const auto &button = Need(Find(Canvas().Root(), "RecordQuery"), "The query button exists.");
            return button.GetComponent<SpriteVisualComponent>()->Style().normal.blue < .7F;
        }
        // Waits until the list shows no record and says so.
        void AwaitEmpty()
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
            const auto empty = [&] {
                const auto &notice = Need(Find(Canvas().Root(), "NoRecord"), "The notice exists.");
                return Scores().empty() && notice.GetComponent<TextVisualComponent>()->Text() == texts_.Get("MusicSelect.noRecord");
            };
            Frame();
            while (!empty())
            {
                Check(std::chrono::steady_clock::now() < deadline, "The list did not become empty.");
                Frame();
                std::this_thread::sleep_for(std::chrono::milliseconds{1});
            }
        }
        void Choose(const std::size_t pattern)
        {
            selection_.SelectPattern(pattern);
            view_->RefreshSelectionPresentation();
            Frame();
        }
        [[nodiscard]] std::wstring Page()
        {
            const auto &label = Need(Find(Canvas().Root(), "RecordPage"), "The page label exists.");
            return std::wstring(label.GetComponent<TextVisualComponent>()->Text());
        }
        [[nodiscard]] std::vector<std::wstring> Scores()
        {
            std::vector<std::wstring> scores;
            for (const auto &row : Need(Find(Canvas().Root(), "RecordRows"), "The record rows exist.").Children())
                scores.emplace_back(Need(Find(*row, "Score"), "A row has its score.").GetComponent<TextVisualComponent>()->Text());
            return scores;
        }
        [[nodiscard]] const std::filesystem::path &Database() const noexcept { return database_; }
        [[nodiscard]] const RecordSave &Save() const noexcept { return *save_; }

      private:
        [[nodiscard]] Visual2DCanvas &Canvas() { return *visuals_.FindCanvas(1); }

        const ScopedTestFolder folder_{std::filesystem::temp_directory_path(), L"YOUMU-record-pages"};
        const std::filesystem::path chart_ = folder_.Path() / L"fixture.ymp", database_ = folder_.Path() / L"plays.sqlite3";
        Renderer renderer_;
        ScreenVisual2DManager visuals_;
        MeshRenderSystem meshes_;
        TextRenderSystem textRendering_;
        AudioSystem audio_;
        FixedWindowSize window_{{1280, 720}};
        TextCatalog texts_{"Client/Texts/Languages"};
        const BuiltInAssets assets_ = InstallTestAssets();
        OptionSettings options_{folder_.Path() / L"Option.ini", assets_};
        SongSelectionState selection_;
        SkinSetSelection skins_{assets_};
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        InputState input_;
        PlayResultSlot slot_;
        std::shared_ptr<const RecordSave> save_; // The last play's.
        RecordWriter writer_;
        std::optional<MusicSelectView> view_; // Last: it borrows the rest.
    };
    // The record filter's Current options switch: on, only the records played with the scoring options chosen in Play
    // options show, and the rows wait with their values.
    void TestCurrentOptionsFilter()
    {
        const auto pagesOwner = std::make_unique<RecordPages>(); // On the heap: tests keep their stack small.
        auto &pages = *pagesOwner;
        const char *const Switch = "RecordFilter.CurrentOptions";
        pages.FilterRandom();
        pages.AwaitPage(L"1", 90'018'000);
        pages.OpenFilter();
        Check(!pages.CurrentOptionsOn() && pages.FilterFieldUsable(), "The switch starts off and the rows are usable.");
        pages.Press(Switch);
        Check(pages.CurrentOptionsOn() && !pages.FilterFieldUsable(), "On, the rows are not usable.");
        pages.PressRandomTab(2);
        Check(pages.RandomTab() == std::size_t{1}, "On, a row takes no press and keeps its value.");
        pages.Press("RecordFilter.Cancel");
        pages.AwaitPage(L"1", 90'018'000);
        pages.OpenFilter();
        Check(!pages.CurrentOptionsOn(), "Cancel drops the switch.");
        pages.Press(Switch);
        pages.Press("RecordFilter.Apply");
        // The default options: the ten plays without Random, whatever the Random row says.
        pages.AwaitPage(L"1", 90'019'000);
        Check(pages.Scores().back() == ScoreText(90'009'000) && pages.FilterShownActive(),
              "On, only the records of the chosen options show, and the query button is inverted.");
        pages.Press("RecordNext");
        pages.AwaitPage(L"2", 90'007'000);
        Check(pages.Scores().size() == 4, "The ten plays fill a page and four rows.");

        // An option that is not compared keeps the page; a compared one starts the list again.
        pages.TurnPlayOption("PlayOptions.Tab.General", "PlayOptions.metronome");
        pages.AwaitPage(L"2", 90'007'000);
        Check(pages.Scores().size() == 4, "The metronome changes nothing in the list.");
        pages.TurnPlayOption("PlayOptions.Tab.Mode", "PlayOptions.mirror");
        pages.AwaitEmpty();
        pages.TurnPlayOption("PlayOptions.Tab.Mode", "PlayOptions.mirror");
        pages.AwaitPage(L"1", 90'019'000);

        // Another chart and back, still on.
        pages.Choose(1);
        pages.AwaitEmpty();
        pages.Choose(0);
        pages.AwaitPage(L"1", 90'019'000);

        // Back from a play: its place among the records of the same options; one of other options keeps the page.
        pages.Play(pages.Record(1));
        pages.AwaitPage(L"2", 1);
        pages.Play(pages.Record(90'050'000, true));
        pages.AwaitSave();
        pages.AwaitPage(L"2", 1);

        // Off again, the rows limit as before.
        pages.OpenFilter();
        Check(pages.CurrentOptionsOn() && pages.RandomTab() == std::size_t{1}, "Reopened, the switch and the rows are as applied.");
        pages.Press(Switch);
        Check(pages.FilterFieldUsable(), "Off, the rows are usable again.");
        pages.Press("RecordFilter.Apply");
        pages.AwaitPage(L"1", 90'050'000);
        Check(pages.Scores()[1] == ScoreText(90'018'000), "The Random row limits the list again.");

        // Reset turns the switch off with everything else.
        pages.OpenFilter();
        pages.Press(Switch);
        pages.Press("RecordFilter.Reset");
        Check(!pages.CurrentOptionsOn() && pages.FilterFieldUsable() && pages.RandomTab() == std::size_t{0}, "Reset turns it off.");
        pages.Press("RecordFilter.Apply");
        pages.AwaitPage(L"1", 90'019'000);
        Check(!pages.FilterShownActive(), "Without a limit the query button is plain.");
        // Turned over and over and applied, the list follows and the rows keep their values.
        pages.FilterRandom();
        for (int round = 0; round < 20; ++round)
        {
            pages.OpenFilter();
            pages.Press(Switch);
            pages.Press("RecordFilter.Apply");
            pages.AwaitPage(L"1", round % 2 == 0 ? 90'019'000 : 90'018'000);
        }
        pages.OpenFilter();
        Check(!pages.CurrentOptionsOn() && pages.RandomTab() == std::size_t{1}, "After twenty turns the rows are as they were.");
    }
    // Another writer in the middle of its transaction: saves wait for it (up to the store's busy timeout), reads do
    // not.
    class HeldDatabase final
    {
      public:
        explicit HeldDatabase(const std::filesystem::path &database)
        {
            Check(sqlite3_open16(database.c_str(), &db_) == SQLITE_OK, "The record database opens.");
            Check(sqlite3_exec(db_, "BEGIN IMMEDIATE", nullptr, nullptr, nullptr) == SQLITE_OK, "Its write lock is taken.");
        }
        ~HeldDatabase() { sqlite3_close_v2(db_); }
        HeldDatabase(const HeldDatabase &) = delete;
        HeldDatabase &operator=(const HeldDatabase &) = delete;

      private:
        sqlite3 *db_{};
    };
    // Back from a play, the record list opens the page of the record just saved, once (GAME-02.15).
    void TestSavedRecordPage()
    {
        const auto pagesOwner = std::make_unique<RecordPages>(); // On the heap: tests keep their stack small.
        auto &pages = *pagesOwner;
        pages.Play(pages.Record(90'017'500));
        pages.AwaitPage(L"1", 90'017'500);
        pages.Play(pages.Record(90'014'500));
        pages.AwaitPage(L"2", 90'014'500);
        Check(pages.Scores().front() == ScoreText(90'014'500), "The seventh record opens the second page.");
        pages.Play(pages.Record(1));
        pages.AwaitPage(L"4", 1);
        Check(pages.Scores().size() == 5 && pages.Scores().back() == ScoreText(1), "The lowest record opens the last page.");

        // The sixth record is 90,015,000: an equal later play takes its place and moves it to the next page.
        pages.Play(pages.Record(90'015'000));
        pages.AwaitPage(L"1", 90'015'000);
        pages.Press("RecordNext");
        pages.AwaitPage(L"2", 90'015'000);
        Check(pages.Scores().front() == ScoreText(90'015'000), "The equal earlier play is first on the next page.");
        // Moved once: coming back without a new record keeps the page the player turned to.
        pages.Leave();
        pages.Return();
        pages.AwaitPage(L"2", 90'015'000);

        // A failed save keeps the page.
        auto refused = pages.Record(90'020'000);
        refused.processedNotes = refused.totalNotes + 1;
        pages.Play(refused);
        pages.AwaitSave();
        Check(pages.Save().Error().has_value(), "The inconsistent record is not saved.");
        pages.AwaitPage(L"2", 90'015'000);

        // Two plays before Back: the last one's page.
        pages.PlayTwice(pages.Record(2), pages.Record(90'030'000));
        pages.AwaitPage(L"1", 90'030'000);

        // With a filter the place is the one in the filtered list; a record it leaves out keeps the page.
        pages.FilterRandom();
        pages.AwaitPage(L"1", 90'018'000);
        pages.Play(pages.Record(3, true));
        pages.AwaitPage(L"2", 3);
        pages.Play(pages.Record(90'040'000));
        pages.AwaitSave();
        pages.AwaitPage(L"2", 3);
    }
    // A save that ends after song select came back: its page opens then, unless the player acted first. Song select goes
    // on meanwhile.
    void TestLateSavedRecordPage()
    {
        const auto pagesOwner = std::make_unique<RecordPages>(); // On the heap: tests keep their stack small.
        auto &pages = *pagesOwner;
        const auto late = [&](const std::uint32_t score, const auto &meanwhile)
        {
            const HeldDatabase held(pages.Database());
            pages.Play(pages.Record(score));
            pages.AwaitPage(L"1", 90'019'000);
            meanwhile();
            Check(!pages.Save().Finished(), "The save is still waiting.");
        };
        late(1, [] {});
        pages.AwaitPage(L"4", 1);
        pages.Choose(1);
        pages.Choose(0);
        pages.AwaitPage(L"1", 90'019'000);

        late(2, [&] { pages.Press("RecordNext"); });
        pages.AwaitSave();
        pages.AwaitPage(L"2", 90'013'000);
        pages.Press("RecordPrevious");

        late(3, [&] {
            pages.Choose(1);
            pages.Choose(0);
        });
        pages.AwaitSave();
        pages.AwaitPage(L"1", 90'019'000);

        // An old record opened, and Back from it.
        late(4, [&] {
            pages.Leave();
            pages.Return();
        });
        pages.AwaitSave();
        pages.AwaitPage(L"1", 90'019'000);

        late(5, [&] { pages.FilterRandom(); });
        pages.AwaitSave();
        pages.AwaitPage(L"1", 90'018'000);
    }
    // While the shared alert is open, Enter and Esc answer it and never reach song select.
    // The notation option switches every shown song and chart text and the name order at once.
    void TestNotationOption()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const std::filesystem::path file = "build/notation-view-options.ini";
        std::filesystem::remove(file);
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options(file, assets);
        SongSelectionState state;
        SongCatalogEntry kana, latin;
        kana.metadataPath = "build/notation/kana.ymm";
        kana.music.names = {"\xE3\x82\xAA\xE3\x83\xA2\xE3\x82\xA4"};
        kana.music.romanizedName = "Aaa";
        kana.music.artists = {"\xE6\x9F\x8A"};
        kana.music.romanizedArtist = "Hiiragi";
        kana.patterns.resize(1);
        kana.patterns[0].patternPath = "build/notation/kana.ymp";
        kana.patterns[0].pattern.name = "\xE3\x82\xBD";
        kana.patterns[0].pattern.romanizedName = "Soflan";
        kana.patterns[0].pattern.makers = {PatternMaker{"\xE9\xAD\x82", "Tamashii"}};
        latin.metadataPath = "build/notation/latin.ymm";
        latin.music.names = {"Middle"};
        latin.patterns.resize(1);
        latin.patterns[0].patternPath = "build/notation/latin.ymp";
        EditCatalog(state, [&](auto &catalog) { catalog.songs = {latin, kana}; });
        state.SetSort(SongSelectionState::SortMode::Title);
        state.RebuildVisibleSongs();
        state.SelectVisibleSong(1);
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals, state, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts, options, skinSelection, theme,
            PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas) throw std::runtime_error("Notation Canvas missing.");
        const auto caption = [&](const std::string &card, const std::string &line)
        {
            auto *node = Find(canvas->Root(), card);
            auto *text = node ? Find(*node, line) : nullptr;
            if (!text) throw std::runtime_error("Notation caption missing: " + card + "/" + line);
            return text->GetComponent<TextVisualComponent>()->Text();
        };
        InputState none;
        static_cast<void>(view.Update(none, 0));
        Check(caption("Song.1", "Title") == L"\u30AA\u30E2\u30A4" && caption("Song.1", "Artist") == L"\u67CA" &&
                  caption("Song.0", "Title") == L"Middle",
              "Song cards start in the first notation, with the kana title sorted last.");
        auto values = options.Values();
        values.notation = TextNotation::Romanized;
        std::string error;
        error = options.Save(values).value_or(std::string{});
        Check(error.empty(), error.c_str());
        static_cast<void>(view.Update(none, 0));
        Check(caption("Song.0", "Title") == L"Aaa" && caption("Song.0", "Artist") == L"Hiiragi" &&
              caption("Song.1", "Title") == L"Middle",
              "Romanized notation renames the cards, re-sorts them and keeps the focused song.");
        Check(state.FocusedPosition() == 0,
              "Romanized notation renames the cards, re-sorts them and keeps the focused song.");
        Check(Find(canvas->Root(), "Difficulty.0")->GetComponent<TextVisualComponent>()->Text() == L"Soflan",
              "The chart name follows the notation.");
        values.notation = TextNotation::First;
        error = options.Save(values).value_or(std::string{});
        Check(error.empty(), error.c_str());
        static_cast<void>(view.Update(none, 0));
        Check(caption("Song.1", "Title") == L"\u30AA\u30E2\u30A4" && state.FocusedPosition() == 1,
              "Switching back restores the first notation.");
        view.Shutdown();
        std::filesystem::remove(file);
        Check(visuals.CanvasCount() == 0, "The notation test releases its Canvas.");
    }
    void TestAlertHoldsKeys()
    {
        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        OptionSettings options("build/alert-unused.ini", assets);
        SongSelectionState state;
        SongCatalogEntry song;
        song.music.names = {"Song"};
        song.patterns.resize(1);
        EditCatalog(state, [&](auto &catalog) { catalog.songs.push_back(std::move(song)); });
        state.RebuildVisibleSongs();
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner = std::make_unique<MusicSelectView>(visuals, state, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts, options, skinSelection, theme,
            PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas) throw std::runtime_error("Alert Canvas missing.");
        InputState input;
        const auto press = [&](const std::uint16_t key) {
            input = {};
            InputStateTestAccess::Key(input, key, true);
            return view.Update(input, 0);
        };
        for (const std::uint16_t key : {std::uint16_t{VK_RETURN}, std::uint16_t{VK_ESCAPE}})
        {
            view.ShowAlert({AlertKind::Error, L"Conversion failed", L"", L"converter output", {{L"OK", true}}});
            auto *alert = AlertEntry(*canvas);
            if (!alert) throw std::runtime_error("Alert node missing.");
            Check(!press(key) && alert->IsVisible(),
                  "The frame that opens an alert passes its keys to nothing.");
            Check(!press(key) && !alert->IsVisible(),
                  "Enter or Esc answers the alert without reaching song select.");
            const auto after = press(key);
            Check(key == VK_RETURN ? Asks<SongSelectCommand::Launch>(after) : Asks<SongSelectCommand::Back>(after),
                  "Once the alert closes, song select takes its keys again.");
        }
        view.Shutdown();
        Check(visuals.CanvasCount() == 0, "The alert test releases its Canvas.");
    }
} // namespace

int main()
{
    ReportTestFailuresWithoutWindows();
    try
    {
        TestConverterProcess();
        TestMetadataLines();
        TestBaseBpmSortView();
        TestDifficultyView();
        TestCollectionKeepsListPlace();
        TestListGrowsInPlace();
        TestFilterProjection();
        TestFavoriteFolders();
        TestHpInformation();
        TestSongLibraryPreviewStart();
        TestSongLibraryDifficultyType();
        TestSongLibraryInitializeAgain();
        TestSongLibraryRefreshIfChanged();
        TestRecordHistoryView();
        TestPerfectLampColours();
        TestRecordStatusBand();
        TestDeletionPrompt();
        TestPendingLaunch();
        TestSongSelectRoles();
        TestRecordLaunch();
        TestRecordDeletion();
        TestSavedRecordPage();
        TestCurrentOptionsFilter();
        TestLateSavedRecordPage();
        TestAlertHoldsKeys();
        TestNotationOption();
        TestOsuImportPanel();
        TestJudgementWindowHint();
        TestRankText();
        TestBackgroundPreview(SongSelectPurpose::Gameplay);
        TestBackgroundPreview(SongSelectPurpose::Editor);
        TestBackgroundCacheLimit();
        TestBackgroundScreenSteps();
        TestBackgroundLatestViewport();
        TestChartBackgroundCrossfade();
        TestBackgroundCrossfade();
        TestBackgroundAfterReentry(SongSelectPurpose::Gameplay);
        TestBackgroundAfterReentry(SongSelectPurpose::Editor);
        TestSongContextMenu(SongSelectPurpose::Gameplay);
        TestSongContextMenu(SongSelectPurpose::Editor);
        TestSongPanelTransparency(SongSelectPurpose::Gameplay);
        TestSongPanelTransparency(SongSelectPurpose::Editor);
        TestSongListCommonParts(SongSelectPurpose::Gameplay);
        TestSongListCommonParts(SongSelectPurpose::Editor);
        TestPerformanceBand();
        TestCornerToasts();
        TestCornerToastIcons();
        TestAlertIcons();
        TestVolumeWheelWritesNothing();
        TestSortListThroughScreen();
        TestScanRecordVersions();
        TestScanSongFolders();
        TestSongLibraryFollowsOptions();
        TestSongLibraryListsOsu();
        TestSongLibraryOfOsuOnly();
        TestSongLibraryOfRefusedOsu();
        TestSongFolderList(SongSelectPurpose::Gameplay);
        TestSongFolderList(SongSelectPurpose::Editor);
        ChartLoadWorkers workers;
        SongCatalogLoader loader(workers, std::nullopt);
        const BuiltInAssets assets = InstallTestAssets();
        loader.Refresh({assets.UserSongsRoot()});
        const auto first = AwaitCatalog(loader);
        Check(!first.songs.empty(), "Worker must publish the real catalog.");
        const auto playable = std::ranges::find_if(first.songs, [](const auto &song) { return !song.patterns.empty(); });
        Check(playable != first.songs.end(), "The worker regression requires a real playable chart.");
        const auto &pattern = playable->patterns.front();
        Check(pattern.pattern.notes.empty() && pattern.noteCount.has_value(),
              "Runtime catalog loading must publish compact metadata with the logical note count.");
        PlaySessionLoader sessions(workers);
        sessions.Start({pattern.patternPath, pattern.effectPath, playable->audioPath, pattern.pattern.mode});
        Check(sessions.Busy(), "A session worker must retain its job until publication.");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        std::optional<PlaySessionLoader::Result> loaded;
        while (!(loaded = sessions.Poll()) && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        Check(loaded && std::holds_alternative<PreparedPlay>(*loaded) && !sessions.Busy(),
              "The worker must create and transfer a real playable session without loading on Poll.");
        const auto &session = std::get<std::unique_ptr<PlaySession>>(std::get<PreparedPlay>(*loaded));
        Check(!session->Gear().Lanes().empty(),
              "The worker must create and transfer a real playable session without loading on Poll.");
        Check(pattern.noteCount == session->PlayableNoteCount(),
              "Displayed catalog counts must equal the playable session logical note objects.");
        sessions.Start({"missing-regression.ymp", {}, "missing.mp3", "Taiko"});
        loaded.reset();
        while (!(loaded = sessions.Poll()) && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds{1});
        Check(loaded && std::holds_alternative<std::string>(*loaded) && !std::get<std::string>(*loaded).empty(),
              "A failed pattern worker must return its cause instead of throwing on the UI thread.");
        loader.Refresh({assets.UserSongsRoot()});
        const auto repeated = AwaitCatalog(loader);
        Check(first.songs.size() == repeated.songs.size() && first.PatternCount() == repeated.PatternCount(),
              "A retained parser cache must preserve catalog results.");
        loader.Refresh({assets.UserSongsRoot() / "nonexistent-regression-directory"});
        const auto failed = AwaitCatalog(loader);
        Check(failed.songs.empty() && !failed.diagnostics.empty(),
              "Worker I/O errors must be published as diagnostics.");
        loader.Refresh({assets.UserSongsRoot()});
        loader.Refresh({assets.UserSongsRoot() / "missing-new-root"});
        const auto superseded = AwaitCatalog(loader);
        Check(superseded.songs.empty() && !superseded.diagnostics.empty(),
              "A root change must discard the older pending catalog.");
        loader.Refresh({assets.UserSongsRoot()});
        loader.Refresh({assets.UserSongsRoot() / "missing-new-root"});
        loader.Refresh({assets.UserSongsRoot()});
        Check(!AwaitCatalog(loader).songs.empty(), "Switching back must cancel an obsolete queued root.");

        Renderer renderer;
        ScreenVisual2DManager visuals;
        visuals.Initialize(renderer, {1280, 720});
        MeshRenderSystem meshes;
        TextRenderSystem textRendering;
        AudioSystem audio;
        FixedWindowSize windowSize{{1280, 720}};
        TextCatalog texts{assets};
        OptionSettings options("build/performance-view-test-unused.ini", assets);
        auto manyFolders = options.Values();
        for (std::size_t index = 1; index < SongFolders::MaximumFolders; ++index)
            Check(!manyFolders.songFolders.Add({L"f" + std::to_wstring(index), "E:/f" + std::to_string(index)}, options.SongPlaces()),
                  "Up to the limit folders are taken.");
        Check(!options.Save(manyFolders), "The folders are saved.");
        const auto roots = options.SongsRoots();
        SongSelectionState selection;
        // Synthetic data stays in this test process; no song or settings file is written.
        EditCatalog(selection, [&roots](auto &catalog) {
            for (int i = 0; i < 5000; ++i)
            {
                SongCatalogEntry song;
                song.songsRoot = roots[static_cast<std::size_t>(i) % roots.size()];
                song.music.names.push_back("Test song " + std::to_string(i));
                song.music.artists.push_back("Test artist");
                song.patterns.resize(2);
                catalog.songs.push_back(std::move(song));
            }
        });
        SkinSetSelection skinSelection{assets};
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        const auto viewOwner =
            std::make_unique<MusicSelectView>(visuals, selection, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts, options, skinSelection, theme,
                PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &view = *viewOwner;
        view.Initialize({meshes, textRendering, renderer, audio, windowSize});
        auto *canvas = visuals.FindCanvas(1);
        if (!canvas)
            throw std::runtime_error("Music selection Canvas missing.");
        Check(canvas && !Find(canvas->Root(), "AddDifficulty.0"), "Gameplay cards must not offer chart creation.");
        Check(canvas != nullptr && Cards(canvas->Root()) > 0 && Cards(canvas->Root()) < 20,
              "A 5,000-song library must create only viewport cards.");
        for (const auto target : {2500U, 4999U, 0U})
        {
            selection.SelectVisibleSong(target);
            view.RebuildVisibleSongs();
            Check(Cards(canvas->Root()) < 20 && HasCard(canvas->Root(), target),
                  "Focus changes must preserve the original row index and keep the active tree bounded.");
        }
        TestSongListKeepsCards(view, *canvas, 5000);
        TestSongListAtScale(view, *canvas, selection, options);
        TestSongFoldersAtScale(view, *canvas, selection);
        selection.SelectVisibleSong(0);
        view.RebuildVisibleSongs();
        visuals.OnResize(900, 720);
        windowSize.SetClientSize({900, 720});
        view.OnResize(900, 720);
        Check(Cards(canvas->Root()) < 20 && HasCard(canvas->Root(), 0), "Resize must retain the focused visible card.");
        selection.SetSearchText(L"4999 ARTIST");
        view.RebuildVisibleSongs();
        Check(selection.VisibleSongs() == std::vector<std::size_t>{4999} && HasCard(canvas->Root(), 0),
              "AND search must update actual cards using separate title/artist fields.");
        selection.SetSearchText(L"ARTIST 4999 missing");
        view.RebuildVisibleSongs();
        Check(Cards(canvas->Root()) == 0, "One unmatched AND term must remove all former cards.");
        selection.SetSearchText(L"no matching song");
        view.RebuildVisibleSongs();
        Check(Cards(canvas->Root()) == 0, "Empty searches must remove the former cards.");
        Check(Find(canvas->Root(), "NoSongs") == nullptr, "An empty search result is an empty list without a line.");
        selection.SetCatalogLoading(true);
        view.RebuildVisibleSongs();
        Check(Find(canvas->Root(), "NoSongs") == nullptr, "An empty search result during a reload shows no line either.");
        selection.SetCatalogLoading(false);
        selection.SetSearchText({});
        view.RebuildVisibleSongs();
        Check(Cards(canvas->Root()) > 0 && Find(canvas->Root(), "NoSongs") == nullptr,
              "Clearing the search brings the cards back without a line.");
        TestOptionsToggle(view, *canvas);
        view.Shutdown();
        Check(visuals.CanvasCount() == 0, "Virtualized view must release its Canvas.");
        selection.SetSearchText({});
        TestDifficultyClick(visuals, selection, texts, options, {meshes, textRendering, renderer, audio, windowSize});
        EditCatalog(selection, [&](auto &catalog) { catalog.songs[0].patterns.clear(); });
        const auto editorOwner =
            std::make_unique<MusicSelectView>(visuals, selection, CreateSongSelectRole(SongSelectPurpose::Editor)->Features(), texts, options, skinSelection, theme,
                PlayRecordDatabasePath(assets.ExecutableDirectory()));
        auto &editor = *editorOwner;
        editor.Initialize({meshes, textRendering, renderer, audio, windowSize});
        canvas = visuals.FindCanvas(4);
        if (!canvas)
            throw std::runtime_error("Editor song-select Canvas missing.");
        auto *add = Find(canvas->Root(), "AddDifficulty.0");
        if (!add)
            throw std::runtime_error("Songs without a chart must offer the plus button.");
        Check(add->IsEnabled(), "Chart creation must be enabled after catalog loading.");
        Click(*canvas, *add);
        InputState input;
        Check(Asks<SongSelectCommand::CreateDifficulty>(editor.Update(input, 0)) && selection.FocusedPosition() == 0,
              "Plus must select its song and start a new difficulty without a popup.");
        Check(Find(canvas->Root(), "SongAddition.Menu") == nullptr, "The plus popup must be gone.");
        // osu! import moved to the top of the left column, outside the song cards.
        auto *importButton = Find(canvas->Root(), "SongAddition.ImportOsu");
        if (!importButton)
            throw std::runtime_error("The editor song select must offer Import osu! folder in its left column.");
        const auto importBounds = importButton->BoundsInCanvas();
        const auto size = canvas->LogicalSize();
        Check(importBounds.x + importBounds.width <= -size.width * .5F + 362 && importBounds.y > 0,
              "Import osu! folder must sit at the top of the left column.");
        // The button holds a name only (UI-02 allows no explanatory line); the name sits in the middle of the button.
        const auto *importLabel = Find(*importButton, "Label");
        Check(Find(*importButton, "Help") == nullptr && importLabel != nullptr &&
                  std::abs(importLabel->BoundsInCanvas().y + importLabel->BoundsInCanvas().height * .5F -
                           (importBounds.y + importBounds.height * .5F)) < .01F,
              "Import osu! folder shows no explanation line and keeps its name vertically centred.");
        Click(*canvas, *importButton);
        Check(Asks<SongSelectCommand::ConvertOsu>(editor.Update(input, 0)), "Import osu! folder must issue the import command.");
        editor.Shutdown();
        TestFocusLeavesWithScene(visuals, selection, texts, options, {meshes, textRendering, renderer, audio, windowSize});
        TestRebuildKeepsDifficulty();
        TestNativeSongSearch();
        TestDifficultyPanel();
        TestPlayOptionsPanel();
        TestStillPointer();
        std::cout << "Music selection viewport, catalog worker and native Unicode search tests passed.\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
