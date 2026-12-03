#include "MusicSelectTestInput.h"
#include "Presentation/PlayOptionsPanel.h"
#include "GameScene/MusicSelectScene/Submodules/MusicSelectView.h"
#include "Presentation/UiDropdown.h"
#include "Presentation/NativeInputFonts.h"
#include "Presentation/UiFonts.h"
#include "TestAssets.h"
#include "Taiko/TaikoModeOptions.h"
#include "../SongSelectionEdits.h"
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
    class Edit final : public ITextInput
    {
      public:
        std::wstring text, family; TextInputBounds bounds{}; std::uint32_t size{};
        bool visible{}, focused{}, dirty{}, cancel{}, submit{};
        void UserText(std::wstring value) { text = std::move(value); dirty = true; }
        void SetText(std::wstring_view value) override { text = value; dirty = false; }
        void SetPlaceholder(std::wstring_view) override {}
        void SetBounds(TextInputBounds value) override { bounds = value; }
        void SetFont(std::wstring_view value, std::uint32_t pixels) override { family = value; size = pixels; }
        void SetColors(std::uint32_t, std::uint32_t) override {}
        void SetVisible(bool value) noexcept override { visible = value; if (!value) focused = false; }
        void Focus(bool) noexcept override { focused = visible; }
        void Blur() noexcept override { focused = false; }
        bool HasFocus() const noexcept override { return focused; }
        std::optional<std::wstring> TakeText() override
        {
            if (!std::exchange(dirty, false)) return std::nullopt;
            return text;
        }
        bool TakeSubmit() noexcept override { return std::exchange(submit, false); }
        bool TakeCancel() noexcept override { return std::exchange(cancel, false); }
    };
    class Window final : public IWindowControl
    {
      public:
        std::vector<Edit *> edits;
        WindowResolution ClientSize() const noexcept override { return {1280, 720}; }
        std::vector<WindowResolution> DisplayResolutions() const override { return {}; }
        bool SetClientSize(WindowResolution, std::string &) override { return false; }
        std::unique_ptr<ITextInput> CreateTextInput() override
        {
            auto edit = std::make_unique<Edit>(); edits.push_back(edit.get()); return edit;
        }
    };
    // A switch row is on when its knob sits at the right end of the track.
    bool SwitchOn(Visual2DCanvas &canvas, std::string_view row)
    {
        return Find(Find(canvas.Root(), row), "Knob").Bounds().x > 10;
    }
    void TestDraftValidationAndReset()
    {
        auto canvasOwner = std::make_unique<Visual2DCanvas>(Size{1280, 720}, CanvasScaleMode::Fixed);
        auto &canvas = *canvasOwner;
        TextCatalog texts("Client/Texts/Languages"); texts.SetLanguage(Language::Japanese);
        Window window;
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        SkinSetSelection skin{assets};
        PlayOptionsPanel panel{fonts}; panel.Initialize(canvas, texts, skin, &window); panel.SetViewport(720);
        panel.Open({}, TaikoOptionDefinitions());
        Check(window.edits.size() == 5 && window.edits[0]->visible && window.edits[1]->visible,
              "Only active fields appear after opening.");
        Check(!window.edits[2]->visible && !window.edits[3]->visible, "Only active fields appear after opening.");
        const auto panelBounds = Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas();
        Check(std::abs(panelBounds.width - 960) < .5F && panelBounds.x > -640 && panelBounds.x + panelBounds.width < 640,
              "The flat modal is 960 wide and centred.");
        Check(Find(canvas.Root(), "PlayOptions.HpGauge.Clear").GetComponent<TextVisualComponent>()->Text() == L"Clear 60%" &&
                  RequireDropdown(Find(canvas.Root(), "PlayOptions.HpGauge")).Items() == std::vector<std::wstring>{L"Default"},
              "HP gauge offers the default gauge with its clear criterion.");
        const auto click = [&](std::string_view name) {
            Check(panel.ProcessAction(ActionFor(canvas, name)), "A visible control can be used.");
        };
        click("PlayOptions.Unit.1");
        click("PlayOptions.random"); click("PlayOptions.mirror");
        click("PlayOptions.ignoreScroll"); click("PlayOptions.metronome");
        click("PlayOptions.accelerate.More");
        click("PlayOptions.musicPitch"); click("PlayOptions.overrideJudge");
        const auto strokeTab = [&](std::string_view name) {
            return Find(Find(canvas.Root(), name), "Underline").IsVisible();
        };
        Check(strokeTab("PlayOptions.MaxStrokes.2") && !strokeTab("PlayOptions.MaxStrokes.3"),
              "Max strokes starts on its default tab, 2.");
        click("PlayOptions.MaxStrokes.3");
        Check(strokeTab("PlayOptions.MaxStrokes.3") && !strokeTab("PlayOptions.MaxStrokes.2"),
              "A max strokes tab selects itself.");
        Check(window.edits[2]->visible && window.edits[3]->visible && window.edits[4]->visible,
              "Judge and Random reveal their own editors.");
        Check(Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas().height <= 720, "All expanded content fits 1280x720.");
        // Every input (scroll speed, accelerate, JudgeLevel, seed, probability) holds a number and draws the
        // game's number face at the field's own size. The field text keeps the same face when no input covers it.
        for (const auto *edit : window.edits)
        {
            Check(edit->family == native_input_fonts::NumberFamily, "Play option inputs use the registered Barlow face.");
            Check(edit->size == 15U, "A play option input uses its field's number size (15).");
        }
        {
            auto bareOwner = std::make_unique<Visual2DCanvas>(Size{1280, 720}, CanvasScaleMode::Fixed);
            PlayOptionsPanel bare{fonts}; bare.Initialize(*bareOwner, texts, skin, nullptr); bare.SetViewport(720);
            PlayOptions shown;
            shown.random.enabled = true;
            shown.judgeLevel = JudgeLevel(75);
            bare.Open(shown, TaikoOptionDefinitions());
            const auto font = [&](std::string_view field) {
                return Find(bareOwner->Root(), field).GetComponent<TextVisualComponent>()->Font();
            };
            for (const auto *field : {"PlayOptions.scrollSpeed.Field", "PlayOptions.accelerate.Field",
                                      "PlayOptions.judgeLevel.Field", "PlayOptions.seed.Field", "PlayOptions.probability.Field"})
                Check(font(field) == fonts.NumberMedium(), "A number field keeps the number face with its value.");
            bare.Shutdown();
        }
        for (std::size_t i = 0; i < window.edits.size(); ++i)
            window.edits[i]->UserText(std::array{L"240", L"1.5", L"60.00", L"18446744073709551615", L"35"}[i]);
        Check(!panel.TakeApplied(), "Editing never publishes before the panel closes.");
        panel.ProcessInput({});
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
            window.edits[0]->UserText(value); panel.Close();
            Check(panel.IsVisible() && !panel.TakeApplied(), "Invalid speed keeps the panel open without publishing.");
        }
        window.edits[0]->UserText(L"240"); window.edits[1]->UserText(L"2.01"); panel.Close();
        Check(panel.IsVisible(), "Accelerate keeps the original 0.5..2 range.");
        window.edits[1]->UserText(L"0.5"); window.edits[2]->UserText(L"60.001"); panel.Close();
        Check(panel.IsVisible(), "JudgeLevel still requires exact hundredths.");
        window.edits[2]->UserText(L"60.00"); window.edits[3]->UserText(L"-1");
        click("PlayOptions.random"); panel.Close();
        Check(panel.IsVisible() && !panel.TakeApplied() && window.edits[3]->visible,
              "Invalid hidden Random input is repairable without silently enabling Random.");
        Check(!SwitchOn(canvas, "PlayOptions.random"),
              "Invalid hidden Random input is repairable without silently enabling Random.");
        window.edits[3]->UserText(L"18446744073709551616"); panel.Close();
        Check(panel.IsVisible(), "Seed overflow is rejected.");
        window.edits[3]->UserText(L"0"); window.edits[4]->UserText(L"101"); panel.Close();
        Check(panel.IsVisible(), "Probability range remains 0..100 percent.");
        Check(Find(canvas.Root(), "PlayOptions.StatusText").GetComponent<TextVisualComponent>()->Text().find(L"確認") !=
                  std::wstring::npos,
              "Error guidance uses the chosen explanation language.");
        Check(panel.ProcessAction(ActionFor(canvas, "PlayOptions.Reset")) && panel.IsVisible() && !panel.TakeApplied(),
              "Reset restores the draft; it is applied on close.");
        window.edits[0]->cancel = true; panel.ProcessInput({});
        const auto defaults = panel.TakeApplied();
        Check(defaults && defaults->scrollUnit == PlayOptions::ScrollUnit::Multiplier && defaults->scrollSpeed == 1,
              "Native Esc applies every existing default, including hidden fields and chart JudgeLevel.");
        Check(defaults->accelerate == 1 && !defaults->random.enabled && !defaults->mirror,
              "Native Esc applies every existing default, including hidden fields and chart JudgeLevel.");
        Check(!defaults->metronome && !defaults->ignoreScrollEffects && defaults->random.seed == 0,
              "Native Esc applies every existing default, including hidden fields and chart JudgeLevel.");
        Check(defaults->random.attemptProbability == 1 && !defaults->preserveMusicPitch &&
              defaults->preserveHitSoundPitch,
              "Native Esc applies every existing default, including hidden fields and chart JudgeLevel.");
        Check(!defaults->judgeLevel && TaikoMaxStrokes(*defaults) == 2,
              "Native Esc applies every existing default, including hidden fields and chart JudgeLevel.");
        open();
        Check(!panel.ProcessAction(ActionFor(canvas, "PlayOptions.hitPitch")), "Hidden pitch controls reject stale actions.");
        click("PlayOptions.accelerate.More");
        // A 4:3 canvas scales the whole modal like the song select board.
        canvas.SetFixedLogicalSize({960, 720}); panel.SetViewport(720);
        const auto narrow = Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas();
        Check(std::abs(narrow.width - 720) < .5F && narrow.x >= -480 && narrow.x + narrow.width <= 480,
              "Narrow screens scale the modal down to fit.");
        panel.Dismiss(); Check(!panel.TakeApplied(), "Scene/lifetime dismissal never publishes unfinished values.");
        panel.Shutdown();
        canvasOwner.reset();
        panel.Shutdown(); // Cleanup remains safe after the borrowed Canvas has gone away.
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
            view_ = std::make_unique<MusicSelectView>(visuals_, selection_, SongSelectPurpose::Gameplay, texts_, options_, skin_,
                fonts_, "build/play-options-panel-20261105/native-records.sqlite3");
            view_->Initialize(services); canvas_ = visuals_.FindCanvas(1);
            Check(canvas_ != nullptr, "Native play options share the song selection Canvas.");
            parent_ = FindWindowW(nullptr, L"YOUMU.PlayOptions.Test");
            Click("PlayOptions");
            Check(Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(), "Footer opens the new in-game panel.");
            Check(view_->Update({}, .2) == SongSelectCommand::None, "Opening does not launch a chart.");
            Check(!Find(canvas_->Root(), "PlayOptions.Badge").IsVisible(), "Plain play options show no badge.");
            const auto speed = Editor("PlayOptions.scrollSpeed.Field");
            if (!speed) throw std::runtime_error("Real native numeric editor is not visible.");
            firstEdit_ = speed;
            SetWindowTextW(speed, L"2.75");
            SetFocus(speed);
            SendMessageW(speed, EM_SETSEL, 1, 1);
            Click("PlayOptions.scrollSpeed.Field");
            DWORD begin{}, end{};
            SendMessageW(speed, EM_GETSEL, reinterpret_cast<WPARAM>(&begin), reinterpret_cast<LPARAM>(&end));
            Check(begin == 1 && end == 1, "Canvas field routing preserves the native caret and selection.");
            InputState controls; InputStateTestAccess::Key(controls, VK_LCONTROL, true); InputStateTestAccess::Key(controls, 'O', true);
            Check(view_->Update(controls, 0) == SongSelectCommand::None &&
                      !Find(canvas_->Root(), "Options.Panel").IsVisible(), "Play panel isolates Ctrl+O from global options.");
            Click("Go");
            Check(Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible() && selection_.CurrentPlayOptions().scrollSpeed == 1,
                  "Backdrop blocks underlying launch and edits remain unpublished.");
            SendMessageW(speed, WM_KEYDOWN, VK_ESCAPE, 0);
            InputState escape; InputStateTestAccess::Key(escape, VK_ESCAPE, true);
            Check(view_->Update(escape, 0) == SongSelectCommand::None && selection_.CurrentPlayOptions().scrollSpeed == 2.75 &&
                      !Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(),
                  "Actual native Esc closes/applies once without also going Back.");
            Check(selection_.SearchText() == L"Alpha" && selection_.FocusedPosition() == 0 && selection_.PatternIndex() == 0,
                  "Closing preserves search and selected song/chart.");
            Click("PlayOptions"); static_cast<void>(view_->Update({}, .2));
            Check(GetWindowTextLengthW(Editor("PlayOptions.scrollSpeed.Field")) == 4, "Reopening shows the applied value.");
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
            Check(view_->Update(f1, 0) == SongSelectCommand::None && Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(),
                  "F1 opens Play options directly.");
            Check(GetWindowTextLengthW(Editor("PlayOptions.scrollSpeed.Field")) == 1 && selection_.CurrentPlayOptions().mirror,
                  "F1 opens the current options without applying anything.");
            InputState f2; InputStateTestAccess::Key(f2, VK_F2, true);
            Check(view_->Update(f2, 0) == SongSelectCommand::None && Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible() &&
                      selection_.CurrentPlayOptions().mirror,
                  "F2 resets the edit inside the open panel without closing or applying it.");
            InputState close; InputStateTestAccess::Key(close, VK_F1, true);
            Check(view_->Update(close, 0) == SongSelectCommand::None &&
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
            view_.reset(); report_.cleaned = !IsWindow(firstEdit_) && visuals_.CanvasCount() == 0;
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
            Check(view_->Update({}, 0) == SongSelectCommand::None, "Panel clicks never launch or leave selection.");
        }
        HWND Editor(std::string_view name)
        {
            const auto bounds = Find(canvas_->Root(), name).BoundsInCanvas();
            HWND child = nullptr;
            while ((child = FindWindowExW(parent_, child, L"EDIT", nullptr)) != nullptr)
            {
                if (!(GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE)) continue;
                RECT rect{}; GetWindowRect(child, &rect);
                POINT center{(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2}; ScreenToClient(parent_, &center);
                const auto point = MapScreenPointer({static_cast<float>(center.x), static_cast<float>(center.y)}, {1280,720}, *canvas_);
                if (point && bounds.Contains(*point)) return child;
            }
            return nullptr;
        }
        Report &report_; HWND parent_{}, firstEdit_{}; Visual2DCanvas *canvas_{};
        ScreenVisual2DManager visuals_; SongSelectionState selection_; TextCatalog texts_{"Client/Texts/Languages"};
        // The fixture's own assets, fonts and skin selection, lent to the options and the view; declared before them.
        const BuiltInAssets assets_ = InstallTestAssets();
        const UiFonts fonts_{assets_};
        OptionSettings options_{"build/play-options-panel-20261105/unused-options.ini", assets_};
        SkinSetSelection skin_{assets_};
        std::unique_ptr<MusicSelectView> view_;
    };
}

void TestPlayOptionsPanel()
{
    TestDraftValidationAndReset();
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
