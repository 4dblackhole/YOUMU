#include "MusicSelectTestInput.h"
#include "Presentation/PlayOptionsPanel.h"
#include "GameScene/MusicSelectScene/Submodules/MusicSelectView.h"
#include "Presentation/UiKit.h"
#include "Presentation/UiModal.h"
#include "Presentation/UiTheme.h"
#include "TestAssets.h"
#include "Taiko/TaikoModeOptions.h"
#include "../SongSelectionEdits.h"
#include "../CommandChecks.h"
#include <algorithm>
#include <memory>
#include <Windows.h>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <utility>

using namespace PhantomCore;

namespace
{
    void Check(bool value, const char *message)
    {
        if (!value) { std::cerr << message << '\n'; throw std::runtime_error(message); }
    }
    Visual2DNode &Find(Visual2DNode &node, std::string_view name)
    {
        if (node.Name() == name) return node;
        for (const auto &child : node.Children())
            try { return Find(*child, name); } catch (const std::out_of_range &) {}
        throw std::out_of_range(std::string(name));
    }
    Action ActionFor(Visual2DCanvas &canvas, std::string_view name, Action::Change change = Action::Clicked{})
    {
        Action action; action.change = change; action.source = Find(canvas.Root(), name).Id(); return action;
    }
    // The text field of a Play options number box, in field order (speed, accelerate, JudgeLevel, seed, probability).
    TextFieldComponent &Field(Visual2DCanvas &canvas, std::size_t index)
    {
        static constexpr std::array names{"PlayOptions.scrollSpeed.Field", "PlayOptions.accelerate.Field",
                                          "PlayOptions.judgeLevel.Field", "PlayOptions.seed.Field",
                                          "PlayOptions.probability.Field"};
        return ui_modal::FieldInput(Find(canvas.Root(), names[index]));
    }
    // Shown: the node and every ancestor are visible.
    bool Shown(const Visual2DNode &node)
    {
        for (const Visual2DNode *at = &node; at; at = at->Parent())
            if (!at->IsVisible()) return false;
        return true;
    }
    bool FieldShown(Visual2DCanvas &canvas, std::size_t index) { return Shown(Field(canvas, index).Owner()); }
    bool SwitchOn(Visual2DCanvas &canvas, std::string_view row)
    {
        return ui_kit::SwitchOf(Find(Find(canvas.Root(), row), "Switch")).IsOn();
    }
    // What a click on the tab labelled label reports: SelectionChanged from its group.
    Action ChooseTab(Visual2DCanvas &canvas, std::string_view group, std::wstring_view label)
    {
        const auto &tabs = ui_kit::TabsOf(Find(canvas.Root(), group)).Tabs();
        const auto found = std::ranges::find(tabs, label, &Tab::label);
        if (found == tabs.end()) throw std::runtime_error("Tab missing.");
        return ActionFor(canvas, group, Action::SelectionChanged{static_cast<std::size_t>(found - tabs.begin())});
    }
    std::wstring ChosenTab(Visual2DCanvas &canvas, std::string_view group)
    {
        auto &tabs = ui_kit::TabsOf(Find(canvas.Root(), group));
        const auto chosen = tabs.Chosen();
        return chosen ? tabs.Tabs()[*chosen].label : std::wstring();
    }
    // F1 and F2 are the panel's even while a number field has the focus; Escape and Enter are the field's then.
    void TestFunctionKeysWhileTyping()
    {
        Visual2DCanvas canvas(Size{1280, 720}, CanvasScaleMode::Fixed);
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        SkinSetSelection skin{assets};
        PlayOptionsPanel panel(canvas, texts, skin, theme);
        panel.SetViewport(720);
        PlayOptions options;
        options.scrollSpeed = 2;
        panel.Open(options, TaikoOptionDefinitions());
        const KeyboardResult typing{true};
        for (const auto key : {VK_ESCAPE, VK_RETURN})
        {
            InputState input;
            InputStateTestAccess::Key(input, static_cast<std::uint16_t>(key), true);
            panel.ProcessInput(input, typing);
            Check(panel.IsVisible(), "Escape and Enter taken by a focused field leave the panel open.");
        }
        InputState f2;
        InputStateTestAccess::Key(f2, VK_F2, true);
        panel.ProcessInput(f2, typing);
        InputState f1;
        InputStateTestAccess::Key(f1, VK_F1, true);
        panel.ProcessInput(f1, typing);
        const auto applied = panel.TakeApplied();
        Check(!panel.IsVisible() && applied && applied->scrollSpeed == 1,
              "F2 resets and F1 closes the panel while a field has the focus.");
    }
    // A press on a flag row's name turns its switch, as a press on the switch itself does: the whole row is the control.
    void TestFlagRowPress()
    {
        auto canvasOwner = std::make_unique<Visual2DCanvas>(Size{1280, 720}, CanvasScaleMode::Fixed);
        auto &canvas = *canvasOwner;
        TextCatalog texts("Client/Texts/Languages");
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        SkinSetSelection skin{assets};
        std::optional<PlayOptionsPanel> panelOwner(std::in_place, canvas, texts, skin, *themeOwner);
        auto &panel = *panelOwner;
        panel.SetViewport(720);
        panel.Open({}, TaikoOptionDefinitions());
        canvas.Update(0.0);
        const auto press = [&](const Visual2DNode &target) {
            const auto bounds = target.BoundsInCanvas();
            Visual2DInputRouter router;
            PointerInput pointer;
            pointer.available = true;
            pointer.position = {bounds.x + bounds.width * .5F, bounds.y + bounds.height * .5F};
            pointer.leftButtonDown = pointer.leftButtonPressed = true;
            router.Process(canvas, pointer);
            pointer.leftButtonDown = pointer.leftButtonPressed = false;
            pointer.leftButtonReleased = true;
            router.Process(canvas, pointer);
            for (const Action &action : canvas.TakeActions())
                static_cast<void>(panel.ProcessAction(action));
            canvas.Update(0.0);
        };
        auto &row = Find(canvas.Root(), "PlayOptions.mirror");
        const bool before = SwitchOn(canvas, "PlayOptions.mirror");
        press(Find(row, "Label"));
        Check(SwitchOn(canvas, "PlayOptions.mirror") != before, "A press on a flag's name turns its switch.");
        press(Find(row, "Switch"));
        Check(SwitchOn(canvas, "PlayOptions.mirror") == before, "A press on the switch turns it back.");
        // Short stress: the mode option rows replaced 300 times (none, then the Taiko ones again). Each replacement
        // ends the rows' borrows before it removes their nodes, and the Canvas keeps one set of rows.
        const auto countNodes = [](const Visual2DNode &root) {
            std::size_t count = 0;
            std::vector<const Visual2DNode *> open{&root};
            while (!open.empty())
            {
                const Visual2DNode *node = open.back();
                open.pop_back();
                ++count;
                for (const auto &child : node->Children())
                    open.push_back(child.get());
            }
            return count;
        };
        const std::size_t nodesBefore = countNodes(canvas.Root());
        for (int round = 0; round < 300; ++round)
        {
            panel.Open({}, {});
            panel.Open({}, TaikoOptionDefinitions());
        }
        canvas.Update(0.0);
        Check(countNodes(canvas.Root()) == nodesBefore,
              "Replacing the mode option rows 300 times keeps one set of rows.");
        std::cout << "Play options flag row: name and switch presses passed." << std::endl;
    }

    void TestDraftValidationAndReset()
    {
        auto canvasOwner = std::make_unique<Visual2DCanvas>(Size{1280, 720}, CanvasScaleMode::Fixed);
        auto &canvas = *canvasOwner;
        TextCatalog texts("Client/Texts/Languages"); texts.SetLanguage(Language::Japanese);
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
        const UiTheme &theme = *themeOwner;
        SkinSetSelection skin{assets};
        std::optional<PlayOptionsPanel> panelOwner(std::in_place, canvas, texts, skin, theme);
        auto &panel = *panelOwner; panel.SetViewport(720);
        panel.Open({}, TaikoOptionDefinitions());
        Check(FieldShown(canvas, 0) && FieldShown(canvas, 1), "Only active fields appear after opening.");
        Check(!FieldShown(canvas, 2) && !FieldShown(canvas, 3), "Only active fields appear after opening.");
        const auto panelBounds = Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas();
        Check(std::abs(panelBounds.width - 960) < .5F && panelBounds.x > -640 && panelBounds.x + panelBounds.width < 640,
              "The flat modal is 960 wide and centred.");
        Check(Find(canvas.Root(), "PlayOptions.HpGauge.Clear").GetComponent<TextVisualComponent>()->Text() == L"Clear 60%" &&
                  ui_kit::DropdownOf(Find(canvas.Root(), "PlayOptions.HpGauge")).Items() == std::vector<std::wstring>{L"Default"},
              "HP gauge offers the default gauge with its clear criterion.");
        const auto click = [&](std::string_view name) {
            Check(panel.ProcessAction(ActionFor(canvas, name)), "A visible control can be used.");
        };
        Check(panel.ProcessAction(ChooseTab(canvas, "PlayOptions.Unit", L"BPM")) &&
                  ChosenTab(canvas, "PlayOptions.Unit") == L"BPM",
              "The BPM unit tab chooses BPM.");
        click("PlayOptions.random"); click("PlayOptions.mirror");
        click("PlayOptions.ignoreScroll"); click("PlayOptions.metronome");
        click("PlayOptions.accelerate.More");
        click("PlayOptions.musicPitch"); click("PlayOptions.overrideJudge");
        Check(ChosenTab(canvas, "PlayOptions.MaxStrokes.Tabs") == L"2", "Max strokes starts on its default tab, 2.");
        Check(panel.ProcessAction(ChooseTab(canvas, "PlayOptions.MaxStrokes.Tabs", L"3")) &&
                  ChosenTab(canvas, "PlayOptions.MaxStrokes.Tabs") == L"3",
              "A max strokes tab selects itself.");
        Check(FieldShown(canvas, 2) && FieldShown(canvas, 3) && FieldShown(canvas, 4),
              "Judge and Random reveal their own fields.");
        Check(Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas().height <= 720, "All expanded content fits 1280x720.");
        // Every field (scroll speed, accelerate, JudgeLevel, seed, probability) holds a number and draws the
        // game's number face at the field's own size.
        for (std::size_t i = 0; i < 5; ++i)
        {
            Check(Field(canvas, i).Style().text.fonts.base == fonts.NumberMedium(), "Play option fields use the Barlow number face.");
            Check(Field(canvas, i).Style().text.size == 15.0F, "A play option field uses the number size (15).");
        }
        {
            auto bareOwner = std::make_unique<Visual2DCanvas>(Size{1280, 720}, CanvasScaleMode::Fixed);
            PlayOptionsPanel bare{*bareOwner, texts, skin, theme}; bare.SetViewport(720);
            PlayOptions shown;
            shown.random.enabled = true;
            shown.judgeLevel = JudgeLevel(75);
            bare.Open(shown, TaikoOptionDefinitions());
            const auto font = [&](std::string_view field) {
                return ui_modal::FieldInput(Find(bareOwner->Root(), field)).Style().text.fonts.base;
            };
            for (const auto *field : {"PlayOptions.scrollSpeed.Field", "PlayOptions.accelerate.Field",
                                      "PlayOptions.judgeLevel.Field", "PlayOptions.seed.Field", "PlayOptions.probability.Field"})
                Check(font(field) == fonts.NumberMedium(), "A number field keeps the number face with its value.");
        }
        for (std::size_t i = 0; i < 5; ++i)
            Field(canvas, i).SetText(std::array{L"240", L"1.5", L"60.00", L"18446744073709551615", L"35"}[i]);
        Check(!panel.TakeApplied(), "Editing never publishes before the panel closes.");
        panel.ProcessInput({}, {});
        Check(panel.ProcessAction(ActionFor(canvas, "PlayOptions.Apply")) && !panel.IsVisible(), "Done applies immediately.");
        auto applied = panel.TakeApplied();
        Check(applied && applied->scrollUnit == PlayOptions::ScrollUnit::Bpm && applied->scrollSpeed == 240,
              "Done preserves every independent existing option and uint64 precision.");
        Check(applied->random.enabled && applied->mirror && applied->metronome,
              "Done preserves every independent existing option and uint64 precision.");
        Check(applied->ignoreScrollEffects && applied->random.seed == UINT64_MAX &&
              applied->random.attemptProbability == .35,
              "Done preserves every independent existing option and uint64 precision.");
        Check(applied->accelerate == 1.5 && applied->preserveMusicPitch && applied->preserveHitSoundPitch,
              "Done preserves every independent existing option and uint64 precision.");
        Check(applied->judgeLevel == JudgeLevel{60} && applied->hpGauge == HpGaugeKind::Default,
              "Done preserves every independent existing option and uint64 precision.");
        Check(TaikoMaxStrokes(*applied) == 3, "Done applies the chosen max strokes.");
        Check(ChangedPlayOptionCount(*applied, TaikoOptionDefinitions()) == 9 &&
                  ChangedPlayOptionCount({}, TaikoOptionDefinitions()) == 0 && ChangedPlayOptionCount(*applied, {}) == 8,
              "The Play options badge counts changed option groups; a plain play shows none.");
        Check(!panel.TakeApplied(), "A successful close publishes once.");
        const auto open = [&] { panel.Open(*applied, TaikoOptionDefinitions()); };
        open();
        for (const auto &value : {L"0", L"nan", L"inf", L"garbage"})
        {
            Field(canvas, 0).SetText(value); panel.Close();
            Check(panel.IsVisible() && !panel.TakeApplied(), "Invalid speed keeps the panel open without publishing.");
        }
        Field(canvas, 0).SetText(L"240"); Field(canvas, 1).SetText(L"2.01"); panel.Close();
        Check(panel.IsVisible(), "Accelerate keeps the original 0.5..2 range.");
        Field(canvas, 1).SetText(L"0.5"); Field(canvas, 2).SetText(L"60.001"); panel.Close();
        Check(panel.IsVisible(), "JudgeLevel still requires exact hundredths.");
        Field(canvas, 2).SetText(L"60.00"); Field(canvas, 3).SetText(L"-1");
        click("PlayOptions.random"); panel.Close();
        Check(panel.IsVisible() && !panel.TakeApplied() && FieldShown(canvas, 3),
              "Invalid hidden Random input is repairable without silently enabling Random.");
        Check(!SwitchOn(canvas, "PlayOptions.random"),
              "Invalid hidden Random input is repairable without silently enabling Random.");
        Field(canvas, 3).SetText(L"18446744073709551616"); panel.Close();
        Check(panel.IsVisible(), "Seed overflow is rejected.");
        Field(canvas, 3).SetText(L"0"); Field(canvas, 4).SetText(L"101"); panel.Close();
        Check(panel.IsVisible(), "Probability range remains 0..100 percent.");
        Check(Find(canvas.Root(), "PlayOptions.StatusText").GetComponent<TextVisualComponent>()->Text().find(L"確認") !=
                  std::wstring::npos,
              "Error guidance uses the chosen explanation language.");
        Check(panel.ProcessAction(ActionFor(canvas, "PlayOptions.Reset")) && panel.IsVisible() && !panel.TakeApplied(),
              "Reset restores the draft; it is applied on close.");
        // Escape in a field (outside a composition) closes and applies like Done.
        Check(panel.ProcessAction(Action{Field(canvas, 0).Owner().Id(), Action::TextCanceled{}, 0}), "A field's Escape reaches the panel.");
        const auto defaults = panel.TakeApplied();
        Check(defaults && defaults->scrollUnit == PlayOptions::ScrollUnit::Multiplier && defaults->scrollSpeed == 1,
              "Esc applies every existing default, including hidden fields and chart JudgeLevel.");
        Check(defaults->accelerate == 1 && !defaults->random.enabled && !defaults->mirror,
              "Esc applies every existing default, including hidden fields and chart JudgeLevel.");
        Check(!defaults->metronome && !defaults->ignoreScrollEffects && defaults->random.seed == 0,
              "Esc applies every existing default, including hidden fields and chart JudgeLevel.");
        Check(defaults->random.attemptProbability == 1 && !defaults->preserveMusicPitch &&
              defaults->preserveHitSoundPitch,
              "Esc applies every existing default, including hidden fields and chart JudgeLevel.");
        Check(!defaults->judgeLevel && TaikoMaxStrokes(*defaults) == 2,
              "Esc applies every existing default, including hidden fields and chart JudgeLevel.");
        open();
        Check(!panel.ProcessAction(ActionFor(canvas, "PlayOptions.hitPitch")), "Hidden pitch controls reject stale actions.");
        click("PlayOptions.accelerate.More");
        // The 960 wide modal fits a 4:3 canvas whole; only a canvas it does not fit scales it down.
        canvas.SetFixedLogicalSize({960, 720}); panel.SetViewport(720);
        const auto fitting = Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas();
        Check(std::abs(fitting.width - 960) < .5F && fitting.x >= -480.5F && fitting.x + fitting.width <= 480.5F,
              "A 4:3 screen keeps the modal whole.");
        canvas.SetFixedLogicalSize({800, 720}); panel.SetViewport(720);
        const auto narrow = Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas();
        Check(std::abs(narrow.width - 800) < .5F && narrow.x >= -400.5F && narrow.x + narrow.width <= 400.5F,
              "A screen narrower than the modal scales it down to fit.");
        panel.Dismiss(); Check(!panel.TakeApplied(), "Scene/lifetime dismissal never publishes unfinished values.");
        panelOwner.reset(); // Before the Canvas it draws on.
        canvasOwner.reset();
    }

    struct Report { bool tested{}, rendered{}, cleaned{}; };
    class NativeClient final : public IGameClient
    {
      public:
        explicit NativeClient(Report &report) : report_(report) {}
        EngineConfig GetEngineConfig() const override
        {
            EngineConfig config; config.windowTitle = L"YOUMU.PlayOptions.Test"; config.showWindow = false;
            config.audio.preferredBackend = AudioOutputBackend::NoSound; return config;
        }
        void Initialize(const EngineServices &services) override try
        {
            visuals_.Initialize(services.visual2DRendering, {1280, 720});
            SongCatalogEntry song; song.music.names = {"Alpha"}; song.patterns.resize(1);
            song.patterns[0].noteCount = 10; song.patterns[0].pattern.mode = "Taiko";
            EditCatalog(selection_, [&](auto &catalog) { catalog.songs.push_back(song); }); selection_.SetSearchText(L"Alpha");
            view_ = std::make_unique<MusicSelectView>(visuals_, selection_, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts_, options_, skin_,
                theme_, "build/play-options-panel-20261105/native-records.sqlite3");
            view_->Initialize(services); canvas_ = visuals_.FindCanvas(1);
            Check(canvas_ != nullptr, "Native play options share the song selection Canvas.");
            parent_ = FindWindowW(nullptr, L"YOUMU.PlayOptions.Test");
            Click("PlayOptions");
            Check(Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(), "Footer opens the new in-game panel.");
            Check(!view_->Update({}, .2), "Opening does not launch a chart.");
            Check(!Find(canvas_->Root(), "PlayOptions.Badge").IsVisible(), "Plain play options show no badge.");
            auto &speed = Field(*canvas_, 0);
            speed.SetText(L"2.75");
            Press("PlayOptions.scrollSpeed.Field");
            Check(speed.HasKeyboardFocus() && speed.Text() == L"2.75", "A press on a field focuses it through the view.");
            InputState controls; InputStateTestAccess::Key(controls, VK_LCONTROL, true); InputStateTestAccess::Key(controls, 'O', true);
            Check(!view_->Update(controls, 0) &&
                      !Find(canvas_->Root(), "Options.Panel").IsVisible(), "Play panel isolates Ctrl+O from global options.");
            Click("Go");
            Check(Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible() && selection_.CurrentPlayOptions().scrollSpeed == 1,
                  "Backdrop blocks underlying launch and edits remain unpublished.");
            InputState escape; InputStateTestAccess::Key(escape, VK_ESCAPE, true);
            InputStateTestAccess::Text(escape, {TextInputEvent::EditKey{VK_ESCAPE, false, false, false}});
            Check(!view_->Update(escape, 0) && selection_.CurrentPlayOptions().scrollSpeed == 2.75 &&
                      !Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(),
                  "Esc in a field closes/applies once without also going Back.");
            Check(selection_.SearchText() == L"Alpha" && selection_.FocusedPosition() == 0 && selection_.PatternIndex() == 0,
                  "Closing preserves search and selected song/chart.");
            Click("PlayOptions"); static_cast<void>(view_->Update({}, .2));
            Check(Field(*canvas_, 0).Text().size() == 4, "Reopening shows the applied value.");
            Check(Find(canvas_->Root(), "PlayOptions.Badge").IsVisible() &&
                      Find(Find(canvas_->Root(), "PlayOptions.Badge"), "Count").GetComponent<TextVisualComponent>()->Text() == L"1",
                  "A changed scroll speed shows a badge of one.");
            Click("PlayOptions.Reset"); Click("PlayOptions.Apply");
            Check(selection_.CurrentPlayOptions().scrollSpeed == 1 && !Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(),
                  "Actual pointer Reset then Close applies the default.");
            // F1 opens the panel straight from song selection; inside it F2 resets and F1 closes and applies.
            EditPlayOptions(selection_, [&](auto &options) { options.mirror = true; });
            EditPlayOptions(selection_, [&](auto &options) { options.scrollSpeed = 2; });
            InputState f1; InputStateTestAccess::Key(f1, VK_F1, true);
            Check(!view_->Update(f1, 0) && Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(),
                  "F1 opens Play options directly.");
            Check(Field(*canvas_, 0).Text().size() == 1 && selection_.CurrentPlayOptions().mirror,
                  "F1 opens the current options without applying anything.");
            InputState f2; InputStateTestAccess::Key(f2, VK_F2, true);
            Check(!view_->Update(f2, 0) && Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible() &&
                      selection_.CurrentPlayOptions().mirror,
                  "F2 resets the edit inside the open panel without closing or applying it.");
            InputState close; InputStateTestAccess::Key(close, VK_F1, true);
            Check(!view_->Update(close, 0) &&
                      !Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(),
                  "F1 closes the open panel.");
            Check(!selection_.CurrentPlayOptions().mirror && selection_.CurrentPlayOptions().scrollSpeed == 1,
                  "Closing after F2 applies the defaults to the play options only.");
            Click("PlayOptions"); static_cast<void>(view_->Update({}, .2));
            report_.tested = true;
        }
        catch (const std::exception &error) { std::cerr << "Native Play options: " << error.what() << '\n'; throw; }
        bool Update(const UpdateContext &context) override
        {
            if (context.totalSeconds > 10) throw std::runtime_error("Native play option render timed out.");
            return !report_.rendered;
        }
        void Render(const RenderContext &context) override { visuals_.Render(context); report_.rendered = true; }
        void OnResize(std::uint32_t width, std::uint32_t height) override
        { visuals_.OnResize(width, height); if (view_) view_->OnResize(width, height); }
        void Shutdown() noexcept override
        {
            if (view_) view_->Shutdown();
            view_.reset(); report_.cleaned = visuals_.CanvasCount() == 0;
            visuals_.Shutdown();
        }
      private:
        void Click(std::string_view name)
        {
            const auto b = Find(canvas_->Root(), name).BoundsInCanvas();
            Visual2DInputRouter router; PointerInput p;
            p.available = true; p.position = {b.x + b.width / 2, b.y + b.height / 2};
            p.leftButtonDown = p.leftButtonPressed = true; router.Process(*canvas_, p);
            p.leftButtonDown = p.leftButtonPressed = false; p.leftButtonReleased = true; router.Process(*canvas_, p);
            Check(!view_->Update({}, 0), "Panel clicks never launch or leave selection.");
        }
        // A press and a release through the view, so its keyboard router sees them.
        void Press(std::string_view name)
        {
            const auto b = Find(canvas_->Root(), name).BoundsInCanvas();
            const auto pixel = canvas_->MapToScreen({b.x + b.width / 2, b.y + b.height / 2});
            InputState press; InputStateTestAccess::Pixel(press, pixel); InputStateTestAccess::Button(press, true);
            Check(!view_->Update(press, 0), "Panel presses never launch or leave selection.");
            InputState release; InputStateTestAccess::Pixel(release, pixel); InputStateTestAccess::Button(release, false);
            Check(!view_->Update(release, 0), "Panel presses never launch or leave selection.");
        }
        Report &report_; HWND parent_{}; Visual2DCanvas *canvas_{};
        ScreenVisual2DManager visuals_; SongSelectionState selection_; TextCatalog texts_{"Client/Texts/Languages"};
        // The fixture's own assets, fonts and skin selection, lent to the options and the view; declared before them.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        const UiTheme theme_{fonts_};
        OptionSettings options_{"build/play-options-panel-20261105/unused-options.ini", assets_};
        SkinSetSelection skin_{assets_};
        std::unique_ptr<MusicSelectView> view_;
    };
}

void TestPlayOptionsPanel()
{
    TestFlagRowPress();
    TestDraftValidationAndReset();
    TestFunctionKeysWhileTyping();
    Report report;
    // The preceding native-search Run destroys its window and posts WM_QUIT.
    MSG message{};
    while (PeekMessageW(&message, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE)) {}
    const auto result = Run(std::make_unique<NativeClient>(report));
    const bool nativeChecksPassed = report.tested && report.rendered && report.cleaned;
    if (result != 0 || !nativeChecksPassed)
        std::cerr << "Native Play options result/tested/rendered/cleaned: " << result << '/' << report.tested
                  << '/' << report.rendered << '/' << report.cleaned << '\n';
    Check(result == 0 && report.tested && report.rendered,
          "Native play option editing, rendering and cleanup must pass.");
    Check(report.cleaned, "Native play option editing, rendering and cleanup must pass.");
    std::cout << "Play options Done/apply, Reset, validation, expansion, HP gauge, scaling and native isolation passed.\n";
}
