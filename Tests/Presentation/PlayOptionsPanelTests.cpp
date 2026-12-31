#include "MusicSelectTestInput.h"
#include "Presentation/PlayOptionsPanel.h"
#include "GameScene/MusicSelectScene/Submodules/MusicSelectView.h"
#include "Presentation/UiKit.h"
#include "Presentation/UiModal.h"
#include "Presentation/UiTheme.h"
#include "TestAssets.h"
#include "Taiko/TaikoModeOptions.h"
#include "Texts/PlayOptionMarks.h"
#include "../SongSelectionEdits.h"
#include "../CommandChecks.h"
#include <algorithm>
#include <memory>
#include <Windows.h>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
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
    // The number boxes in their order: Overall Speed, Accelerate, JudgeLevel, the attempt probability.
    NumberBoxComponent &Box(Visual2DCanvas &canvas, std::size_t index)
    {
        static constexpr std::array names{"PlayOptions.scrollSpeed.Box", "PlayOptions.accelerate.Box",
                                          "PlayOptions.judgeLevel.Box", "PlayOptions.probability.Box"};
        return *Find(canvas.Root(), names[index]).GetComponent<NumberBoxComponent>();
    }
    // A box's value as a drag or a step leaves it: the box takes it and reports it to the panel.
    void Commit(PlayOptionsPanel &panel, Visual2DCanvas &canvas, std::size_t index, double value)
    {
        static constexpr std::array names{"PlayOptions.scrollSpeed.Box", "PlayOptions.accelerate.Box",
                                          "PlayOptions.judgeLevel.Box", "PlayOptions.probability.Box"};
        Box(canvas, index).SetValue(value);
        static_cast<void>(panel.ProcessAction(ActionFor(canvas, names[index], Action::ValueCommitted{value})));
    }
    TextFieldComponent &Seed(Visual2DCanvas &canvas)
    {
        return ui_modal::FieldInput(Find(canvas.Root(), "PlayOptions.seed.Field"));
    }
    // Shown: the node and every ancestor are visible.
    bool Shown(const Visual2DNode &node)
    {
        for (const Visual2DNode *at = &node; at; at = at->Parent())
            if (!at->IsVisible()) return false;
        return true;
    }
    bool Shown(Visual2DCanvas &canvas, std::string_view name) { return Shown(Find(canvas.Root(), name)); }
    bool SwitchOn(Visual2DCanvas &canvas, std::string_view row)
    {
        return ui_kit::SwitchOf(Find(Find(canvas.Root(), row), "Switch")).IsOn();
    }
    std::wstring TextOf(Visual2DCanvas &canvas, std::string_view name)
    {
        return std::wstring(Find(canvas.Root(), name).GetComponent<TextVisualComponent>()->Text());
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
    // The song selection's subject: Taiko with its options, and a chart of base BPM 130.
    PlayOptionsSubject Taiko(std::optional<double> baseBpm = 130.0)
    {
        return {"Taiko", TaikoOptionDefinitions(), baseBpm, true};
    }
    // A panel on its own Canvas, with the fixture's texts, assets, theme and skin; the panel goes before the Canvas.
    struct Fixture
    {
        std::unique_ptr<Visual2DCanvas> canvas = std::make_unique<Visual2DCanvas>(Size{1280, 720}, CanvasScaleMode::Fixed);
        TextCatalog texts{"Client/Texts/Languages"};
        const BuiltInAssets assets = InstallTestAssets();
        const UiFonts fonts{assets};
        // On the heap: tests keep their stack small.
        std::unique_ptr<const UiTheme> theme = std::make_unique<const UiTheme>(fonts);
        SkinSetSelection skin{assets};
        std::optional<PlayOptionsPanel> panel;
        Fixture()
        {
            panel.emplace(*canvas, texts, skin, *theme);
            panel->SetViewport(720);
        }
        ~Fixture()
        {
            panel.reset();
            canvas.reset();
        }
        Fixture(const Fixture &) = delete;
        Fixture &operator=(const Fixture &) = delete;
        void Click(std::string_view name) { Check(panel->ProcessAction(ActionFor(*canvas, name)), "A visible control can be used."); }
    };

    // F1 and F2 are the panel's even while a box or the seed has the focus; Escape and Enter are theirs then.
    void TestFunctionKeysWhileTyping()
    {
        Fixture f;
        ChosenPlayOptions options;
        options.scrollSpeed = 2;
        f.panel->Open(options, Taiko());
        const KeyboardResult typing{true};
        for (const auto key : {VK_ESCAPE, VK_RETURN})
        {
            InputState input;
            InputStateTestAccess::Key(input, static_cast<std::uint16_t>(key), true);
            f.panel->ProcessInput(input, typing);
            Check(f.panel->IsVisible(), "Escape and Enter taken by a focused box leave the panel open.");
        }
        InputState f2;
        InputStateTestAccess::Key(f2, VK_F2, true);
        f.panel->ProcessInput(f2, typing);
        InputState f1;
        InputStateTestAccess::Key(f1, VK_F1, true);
        f.panel->ProcessInput(f1, typing);
        const auto applied = f.panel->TakeApplied();
        Check(!f.panel->IsVisible() && applied && applied->scrollSpeed == 1,
              "F2 resets and F1 closes the panel while a box has the focus.");
        // Without a box or field typing, Escape closes and applies like Done (the panel has no cancel).
        f.panel->Open(options, Taiko());
        InputState escape;
        InputStateTestAccess::Key(escape, VK_ESCAPE, true);
        f.panel->ProcessInput(escape, {});
        const auto closed = f.panel->TakeApplied();
        Check(!f.panel->IsVisible() && closed && closed->scrollSpeed == 2, "Escape outside typing closes and applies.");
    }

    // The General tab holds every mode's options; the mode's tab, named after it, holds its own and the note layout.
    // Both panes have one height, so changing the tab never resizes the panel, and each opening starts on General.
    void TestPanes()
    {
        Fixture f;
        auto &canvas = *f.canvas;
        f.panel->Open({}, Taiko());
        const auto bounds = Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas();
        Check(std::abs(bounds.width - 760) < .5F && bounds.height <= 720, "The flat modal is 760 wide and fits 720 tall.");
        Check(bounds.x > -640 && bounds.x + bounds.width < 640, "The flat modal is centred within 1280.");
        Check(f.panel->ShownPane() == PlayOptionsPanel::Pane::General, "Play options open on the General tab.");
        const auto &modeLabel = Find(Find(canvas.Root(), "PlayOptions.Tab.Mode"), "Label");
        Check(modeLabel.GetComponent<TextVisualComponent>()->Text() == f.texts.Get("Modes.Taiko"),
              "The second tab is named after the selected mode, from the texts.");
        for (const auto *general : {"PlayOptions.scrollSpeed.Box", "PlayOptions.accelerate.Box", "PlayOptions.judgeLevel.Box",
                                    "PlayOptions.HpGauge", "PlayOptions.metronome", "PlayOptions.ignoreScroll",
                                    "PlayOptions.musicPitch", "PlayOptions.hitPitch", "PlayOptions.autoPlay"})
            Check(Shown(canvas, general), "General shows the speed, Accelerate, JudgeLevel, HP, Metronome and Auto cards.");
        for (const auto *mode : {"PlayOptions.mirror", "PlayOptions.random", "PlayOptions.probability.Box",
                                 "PlayOptions.seed.Field", "PlayOptions.MaxStrokes.Tabs"})
            Check(!Shown(canvas, mode), "General hides the mode's options.");
        f.Click("PlayOptions.Tab.Mode");
        Check(f.panel->ShownPane() == PlayOptionsPanel::Pane::Mode, "The mode's tab shows its pane.");
        for (const auto *mode : {"PlayOptions.mirror", "PlayOptions.random", "PlayOptions.probability.Box",
                                 "PlayOptions.seed.Field", "PlayOptions.MaxStrokes.Tabs"})
            Check(Shown(canvas, mode), "The mode's tab shows Max Stroke, Mirror and Random.");
        Check(!Shown(canvas, "PlayOptions.scrollSpeed.Box") && !Shown(canvas, "PlayOptions.HpGauge"),
              "The mode's tab hides the General options.");
        const auto modeBounds = Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas();
        Check(std::abs(modeBounds.height - bounds.height) < .5F, "Both tabs have the same panel height.");
        // Random's details stay shown while it is off, dim and out of reach, so turning it on moves nothing.
        Check(!Find(canvas.Root(), "PlayOptions.probability.Box").IsEnabled(), "Random's probability waits while Random is off.");
        f.Click("PlayOptions.random");
        Check(Find(canvas.Root(), "PlayOptions.probability.Box").IsEnabled(), "Turning Random on enables its probability.");
        Check(std::abs(Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas().height - bounds.height) < .5F,
              "Turning an option on never changes the panel height.");
        f.panel->Close();
        f.panel->Open({}, Taiko());
        Check(f.panel->ShownPane() == PlayOptionsPanel::Pane::General, "A new opening starts on General again.");
        // Short stress: the tabs flipped 2,000 times keep the pane state consistent.
        for (int round = 0; round < 1000; ++round)
        {
            f.Click("PlayOptions.Tab.Mode");
            f.Click("PlayOptions.Tab.General");
        }
        Check(Shown(canvas, "PlayOptions.scrollSpeed.Box") && !Shown(canvas, "PlayOptions.mirror"),
              "After 2,000 tab changes General shows its own cards only.");
        std::cout << "Play options panes: tabs, fixed height, dim Random details passed." << std::endl;
    }

    // A press on a switch's name turns it, as a press on the switch itself does: the whole line is the control.
    void TestSwitchRowPress()
    {
        Fixture f;
        auto &canvas = *f.canvas;
        auto &panel = *f.panel;
        panel.Open({}, Taiko());
        f.Click("PlayOptions.Tab.Mode");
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
        Check(SwitchOn(canvas, "PlayOptions.mirror") != before, "A press on a switch's name turns it.");
        press(Find(row, "Switch"));
        Check(SwitchOn(canvas, "PlayOptions.mirror") == before, "A press on the switch turns it back.");
        // Short stress: the mode option cards replaced 300 times (none, then the Taiko ones again). Each replacement
        // ends the cards' borrows before it removes their nodes, and the Canvas keeps one set of cards.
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
            panel.Open({}, {"Taiko", {}, std::nullopt});
            panel.Open({}, Taiko());
        }
        canvas.Update(0.0);
        Check(countNodes(canvas.Root()) == nodesBefore, "Replacing the mode option cards 300 times keeps one set.");
        std::cout << "Play options switch rows: name and switch presses passed." << std::endl;
    }

    // Each switch keeps its value in its own option: one press changes that option and none of the others, and a
    // second press puts it back. The opening after the first press shows the switch turned (a pitch switch shows its
    // option inverted).
    void TestEachSwitchKeepsItsOwnOption()
    {
        constexpr std::size_t ModePaneSwitches = 2;
        const auto values = [](const PlayOptionValues &options) {
            return std::array<bool, 7>{options.mirror,          options.random.enabled,       options.ignoreScrollEffects,
                                       options.metronome,       options.preserveMusicPitch,   options.preserveHitSoundPitch,
                                       options.autoPlay};
        };
        const std::array<const char *, 7> names{"PlayOptions.mirror",     "PlayOptions.random",   "PlayOptions.ignoreScroll",
                                                "PlayOptions.metronome",  "PlayOptions.musicPitch", "PlayOptions.hitPitch",
                                                "PlayOptions.autoPlay"};
        for (std::size_t slot = 0; slot < names.size(); ++slot)
        {
            Fixture f;
            auto &panel = *f.panel;
            const auto applied = [&panel] {
                panel.Close();
                return panel.TakeApplied().value();
            };
            // Mirror and Random are on the Mode tab, the others on General, where each opening starts.
            const auto press = [&] {
                if (slot < ModePaneSwitches)
                    f.Click("PlayOptions.Tab.Mode");
                f.canvas->Update(0.0);
                f.Click(names[slot]);
            };
            panel.Open({}, Taiko());
            f.canvas->Update(0.0);
            const auto before = values(PlayOptions{});
            const bool shownBefore = SwitchOn(*f.canvas, names[slot]);
            press();
            const ChosenPlayOptions pressed = applied();
            const auto after = values(pressed);
            for (std::size_t other = 0; other < after.size(); ++other)
                Check((after[other] != before[other]) == (other == slot), "A switch changes its own option and no other.");
            panel.Open(pressed, Taiko());
            f.canvas->Update(0.0);
            Check(SwitchOn(*f.canvas, names[slot]) != shownBefore, "The next opening shows the pressed switch turned.");
            press();
            Check(values(applied()) == before, "A second press puts the option back.");
        }
        std::cout << "Play options switches: each keeps its own option." << std::endl;
    }

    // Auto: the last card of General's right column. It stays on from opening to opening, counts as one on the badge,
    // Reset turns it off, and in a mode that cannot play itself it shows off, takes no click and keeps its value.
    void TestAutoPlaySwitch()
    {
        Fixture f;
        auto &canvas = *f.canvas;
        auto &panel = *f.panel;
        const auto applied = [&panel] {
            panel.Close();
            return panel.TakeApplied().value();
        };
        panel.Open({}, Taiko());
        canvas.Update(0.0);
        Check(TextOf(canvas, "PlayOptions.autoPlay.Name").empty() &&
                  Find(Find(canvas.Root(), "PlayOptions.autoPlay"), "Label").GetComponent<TextVisualComponent>()->Text() ==
                      f.texts.Get("PlayOptions.autoPlay"),
              "The card's name is its switch's, from the texts.");
        // Cards of one column under each other at one distance, the last one ending inside the body.
        const auto boundsOf = [&canvas](const std::string_view name) { return Find(canvas.Root(), name).BoundsInCanvas(); };
        const auto judge = boundsOf("PlayOptions.overrideJudge.Card"), hp = boundsOf("PlayOptions.hpGauge.Card"),
                   metronome = boundsOf("PlayOptions.metronome.Card"), autoPlay = boundsOf("PlayOptions.autoPlay.Card");
        const float step = judge.y - hp.y;
        Check(std::abs(hp.y - metronome.y - step) < .01F && std::abs(metronome.y - autoPlay.y - step) < .01F &&
                  autoPlay.x == metronome.x,
              "Auto stands under Metronome at the column's distance.");
        Check(autoPlay.height == metronome.height && autoPlay.width == metronome.width && step > autoPlay.height,
              "The cards do not overlap.");
        const auto done = boundsOf("PlayOptions.Apply"), whole = boundsOf("PlayOptions.Panel");
        Check(autoPlay.y >= done.y + done.height && whole.height <= 720, "The last card ends above the buttons.");

        Check(!SwitchOn(canvas, "PlayOptions.autoPlay"), "Auto starts off.");
        f.Click("PlayOptions.autoPlay");
        const auto on = applied();
        Check(on.autoPlay && ChangedPlayOptionCount(on, TaikoOptionDefinitions()) == 1, "Auto alone is one on the badge.");
        panel.Open(on, Taiko());
        Check(SwitchOn(canvas, "PlayOptions.autoPlay"), "It is still on the next time.");
        Check(applied().autoPlay, "And closing again changes nothing.");

        // A mode that cannot play itself.
        panel.Open(on, {"Other", {}, 130.0, false});
        Check(!SwitchOn(canvas, "PlayOptions.autoPlay") && !Find(canvas.Root(), "PlayOptions.autoPlay").IsEnabled(),
              "Without auto play the switch is off and out of reach.");
        Check(!panel.ProcessAction(ActionFor(canvas, "PlayOptions.autoPlay")), "It takes no click there.");
        Check(applied().autoPlay, "What was chosen stays for the modes that can.");
        panel.Open(on, Taiko());
        Check(SwitchOn(canvas, "PlayOptions.autoPlay") && Find(canvas.Root(), "PlayOptions.autoPlay").IsEnabled(),
              "Back in such a mode it is on again.");
        f.Click("PlayOptions.Reset");
        Check(!SwitchOn(canvas, "PlayOptions.autoPlay") && !applied().autoPlay, "Reset turns it off.");
        // Short stress: turned 1,001 times, with its mode changing.
        for (int round = 0; round < 1001; ++round)
        {
            panel.Open(panel.TakeApplied().value_or(ChosenPlayOptions{}), {"Other", {}, 130.0, false});
            panel.Close();
            panel.Open(panel.TakeApplied().value(), Taiko());
            f.Click("PlayOptions.autoPlay");
            panel.Close();
        }
        Check(panel.TakeApplied().value().autoPlay, "Every turn counts once.");
        std::cout << "Play options Auto: place, badge, reset, a mode without it passed." << std::endl;
    }

    // The Auto card's export: beside the switch and above its row, with the options as they stand in the open panel.
    void TestAutoExport()
    {
        Fixture f;
        auto &canvas = *f.canvas;
        auto &panel = *f.panel;
        auto chosen = Taiko();
        chosen.canExportAuto = true;
        panel.Open({}, chosen);
        canvas.Update(0.0);
        const auto &button = Find(canvas.Root(), "PlayOptions.ExportAuto");
        const auto bounds = button.BoundsInCanvas(), card = Find(canvas.Root(), "PlayOptions.autoPlay.Card").BoundsInCanvas(),
                   knob = Find(Find(canvas.Root(), "PlayOptions.autoPlay"), "Switch").BoundsInCanvas();
        const auto name = Find(Find(canvas.Root(), "PlayOptions.autoPlay"), "Label").BoundsInCanvas();
        Check(bounds.y > card.y && bounds.y + bounds.height < card.y + card.height, "The button stands in the Auto card.");
        Check(bounds.x >= name.x + name.width && bounds.x + bounds.width <= knob.x, "It lies between the name and the switch.");
        const auto press = [&](const Visual2DNode &target) {
            const auto at = target.BoundsInCanvas();
            Visual2DInputRouter router;
            PointerInput pointer;
            pointer.available = true;
            pointer.position = {at.x + at.width * .5F, at.y + at.height * .5F};
            pointer.leftButtonDown = pointer.leftButtonPressed = true;
            router.Process(canvas, pointer);
            pointer.leftButtonDown = pointer.leftButtonPressed = false;
            pointer.leftButtonReleased = true;
            router.Process(canvas, pointer);
            for (const Action &action : canvas.TakeActions())
                static_cast<void>(panel.ProcessAction(action));
            canvas.Update(0.0);
        };
        Check(!panel.TakeExport(), "Nothing is asked before a press.");
        f.Click("PlayOptions.ignoreScroll");
        Commit(panel, canvas, 0, 1.5);
        press(button);
        const auto asked = panel.TakeExport();
        Check(asked && asked->ignoreScrollEffects && asked->scrollSpeed == 1.5, "It takes the options as edited now.");
        Check(!asked->autoPlay && !SwitchOn(canvas, "PlayOptions.autoPlay"), "It does not turn Auto.");
        Check(panel.IsVisible() && !panel.TakeApplied() && !panel.TakeExport(), "The panel stays open and asks once.");

        // The progress takes the button's place.
        panel.ShowExport(0.5);
        canvas.Update(0.0);
        Check(!Shown(button) && Shown(canvas, "PlayOptions.ExportProgress") &&
                  TextOf(canvas, "PlayOptions.ExportProgress.Percent") == L"50%",
              "The progress shows the percent in the button's place.");
        press(Find(canvas.Root(), "PlayOptions.ExportProgress.Percent"));
        Check(!panel.TakeExportCancel() && !SwitchOn(canvas, "PlayOptions.autoPlay"), "A press beside its x does nothing.");
        press(Find(canvas.Root(), "PlayOptions.ExportProgress.Cancel"));
        Check(panel.TakeExportCancel() && !panel.TakeExportCancel(), "Its x cancels once.");
        f.Click("PlayOptions.Tab.Mode");
        Check(!Shown(canvas, "PlayOptions.ExportProgress") && !Shown(button), "The mode's tab hides both.");
        f.Click("PlayOptions.Tab.General");
        panel.ShowExport(std::nullopt);
        Check(Shown(button) && !Shown(canvas, "PlayOptions.ExportProgress"), "The button is back without an export.");

        // A seed Done would refuse is refused here too.
        Seed(canvas).SetText(L"x");
        press(button);
        Check(!panel.TakeExport() && panel.ShownPane() == PlayOptionsPanel::Pane::Mode && panel.TakeFocusRequest(),
              "A seed that is no number is shown instead.");
        // Without a chart that can be played by itself.
        panel.Open({}, Taiko());
        canvas.Update(0.0);
        press(button);
        Check(!button.IsEnabled() && !panel.TakeExport() && !SwitchOn(canvas, "PlayOptions.autoPlay"),
              "Without such a chart the button takes no press, nor does the row under it.");
        std::cout << "Play options Auto export: place, options, progress, refusals passed." << std::endl;
    }

    // An empty seed field, the default, leaves the seed open; 0 is a seed like any other. The field shows what was chosen.
    void TestOpenSeed()
    {
        Fixture f;
        auto &canvas = *f.canvas;
        auto &panel = *f.panel;
        auto subject = Taiko();
        subject.canExportAuto = true;
        const auto applied = [&panel] {
            panel.Close();
            return panel.TakeApplied();
        };
        const auto open = [&](const ChosenPlayOptions &options) {
            panel.Open(options, subject);
            f.Click("PlayOptions.Tab.Mode");
            canvas.Update(0.0);
        };
        open({});
        Check(Seed(canvas).Text().empty(), "The seed starts empty.");
        f.Click("PlayOptions.random");
        const auto unseeded = applied();
        Check(unseeded && unseeded->random.enabled && !unseeded->randomSeed,
              "Done takes an empty seed: Random is on without one.");
        for (const auto &[text, seed] : {std::pair{L"0", std::uint64_t{0}}, std::pair{L"18446744073709551615", UINT64_MAX}})
        {
            open(*unseeded);
            Check(Seed(canvas).Text().empty(), "Opened again, a seed left open is still empty.");
            Seed(canvas).SetText(text);
            const auto chosen = applied();
            Check(chosen && chosen->randomSeed == seed, "A number, 0 too, is the seed.");
            open(*chosen);
            Check(Seed(canvas).Text() == text, "Opened again, the field shows the chosen seed.");
            // Random turned off and on again keeps it, within one edit and across two.
            f.Click("PlayOptions.random");
            Check(Seed(canvas).Text() == text, "With Random off the field keeps its seed.");
            const auto off = applied();
            Check(off && !off->random.enabled && off->randomSeed == seed, "The seed stays chosen with Random off.");
            open(*off);
            f.Click("PlayOptions.random");
            Check(Seed(canvas).Text() == text, "Random turned on again brings the seed back.");
            Seed(canvas).SetText(L"");
            const auto cleared = applied();
            Check(cleared && cleared->random.enabled && !cleared->randomSeed, "A cleared field leaves the seed open again.");
        }
        // A refused seed is repaired by clearing it.
        open(*unseeded);
        Seed(canvas).SetText(L"x");
        Check(!applied() && panel.IsVisible(), "A seed that is no number is refused.");
        Seed(canvas).SetText(L"");
        Check(applied() && !panel.IsVisible(), "Clearing the refused seed lets the panel close.");
        // Reset empties the field, and the export takes an open seed too.
        ChosenPlayOptions seeded = *unseeded;
        seeded.randomSeed = 7;
        open(seeded);
        Check(panel.ProcessAction(ActionFor(canvas, "PlayOptions.Reset")) && Seed(canvas).Text().empty(),
              "Reset empties the seed.");
        panel.Open(*unseeded, subject);
        canvas.Update(0.0);
        Check(panel.ProcessAction(ActionFor(canvas, "PlayOptions.ExportAuto")), "The export takes the press.");
        const auto exported = panel.TakeExport();
        Check(exported && exported->random.enabled && !exported->randomSeed, "The export asks with the seed left open.");
        std::cout << "Play options seed: empty, 0, greatest, refused, Random off and on passed." << std::endl;
    }

    // BPM and x turn into each other through the selected chart's base BPM (130 BPM at x1.20 is 156), and the value in
    // the other unit stands beside each box. Without a chart the number stays and nothing stands beside it.
    void TestUnits()
    {
        Fixture f;
        auto &canvas = *f.canvas;
        ChosenPlayOptions options;
        options.scrollSpeed = 1.2;
        options.accelerate = 1.1;
        f.panel->Open(options, Taiko());
        Check(ChosenTab(canvas, "PlayOptions.Unit") == L"x" && Box(canvas, 0).Value() == 1.2,
              "The speed opens as it was given.");
        Check(TextOf(canvas, "PlayOptions.scrollSpeed.Other") == L"156 BPM" &&
                  TextOf(canvas, "PlayOptions.accelerate.Other") == L"143 BPM",
              "Each multiplier shows its BPM for this chart.");
        Check(f.panel->ProcessAction(ChooseTab(canvas, "PlayOptions.Unit", L"BPM")) &&
                  ChosenTab(canvas, "PlayOptions.Unit") == L"BPM" && Box(canvas, 0).Value() == 156,
              "x1.20 at base BPM 130 becomes 156 BPM.");
        Check(TextOf(canvas, "PlayOptions.scrollSpeed.Other") == L"1.2x", "A BPM shows its multiplier.");
        Check(Box(canvas, 0).Range().decimals == 0 && Box(canvas, 0).Range().step == 1, "A BPM box counts whole BPM.");
        Check(f.panel->ProcessAction(ChooseTab(canvas, "PlayOptions.Unit", L"x")) && Box(canvas, 0).Value() == 1.2,
              "156 BPM at base BPM 130 is x1.20 again.");
        Check(f.panel->ProcessAction(ChooseTab(canvas, "PlayOptions.RateUnit", L"BPM")) && Box(canvas, 1).Value() == 143,
              "Accelerate x1.10 at base BPM 130 becomes 143 BPM.");
        // A dragged or stepped box reports its value: the other unit follows it.
        Box(canvas, 1).SetValue(195);
        Check(f.panel->ProcessAction(ActionFor(canvas, "PlayOptions.accelerate.Box", Action::ValueCommitted{195})) &&
                  TextOf(canvas, "PlayOptions.accelerate.Other") == L"1.5x",
              "The other unit follows a committed value.");
        // Accelerate keeps its 0.5..2 multiplier: a BPM past twice the base shows x2.00.
        Box(canvas, 1).SetValue(400);
        static_cast<void>(f.panel->ProcessAction(ActionFor(canvas, "PlayOptions.accelerate.Box", Action::ValueCommitted{400})));
        Check(TextOf(canvas, "PlayOptions.accelerate.Other") == L"2x", "Accelerate shows the multiplier it can play.");
        // Ranges: a box keeps its number within its unit's range.
        f.panel->ProcessAction(ChooseTab(canvas, "PlayOptions.RateUnit", L"x"));
        Check(Box(canvas, 1).Value() == 2.0, "400 BPM at base 130 is kept at x2.00 when Accelerate turns to x.");
        // Steps: a drag tick or a wheel notch moves Accelerate x by 0.01 and JudgeLevel by a whole level, from where
        // the value is (typing still takes two places).
        Check(Box(canvas, 1).Range().step == .01 && Box(canvas, 1).Range().decimals == 2,
              "Accelerate x steps by 0.01.");
        const NumberBoxRange judge = Box(canvas, 2).Range();
        Check(judge.step == 1 && judge.decimals == 2, "JudgeLevel steps by 1.00 and keeps two places.");
        Check(judge.minimum == 1 && judge.maximum == 100, "JudgeLevel stays within 1.00..100.00.");
        Box(canvas, 2).SetValue(72.34);
        Check(Box(canvas, 2).Value() == 72.34, "A JudgeLevel with two places still fits the box.");
        Box(canvas, 0).SetValue(20);
        Check(Box(canvas, 0).Value() == 10, "The speed multiplier stops at x10.");
        Box(canvas, 0).SetValue(0);
        Check(Box(canvas, 0).Value() == .05, "The speed multiplier starts at x0.05.");
        f.panel->Close();
        const auto applied = f.panel->TakeApplied();
        Check(applied && applied->accelerateUnit == PlayOptions::ScrollUnit::Multiplier, "Done takes Accelerate's unit.");
        Check(applied->accelerate == 2.0 && applied->scrollSpeed == .05, "Done takes the boxes' values in their units.");

        // Without a chart there is no base BPM to convert through: the unit tabs wait, the unit and its number stay,
        // and nothing stands beside the box.
        f.panel->Open(options, Taiko(std::nullopt));
        Check(TextOf(canvas, "PlayOptions.scrollSpeed.Other").empty(), "Without a chart nothing stands beside the box.");
        Check(!Find(canvas.Root(), "PlayOptions.Unit").IsEnabled() && !Find(canvas.Root(), "PlayOptions.RateUnit").IsEnabled(),
              "Without a chart the unit tabs wait.");
        Check(!f.panel->ProcessAction(ChooseTab(canvas, "PlayOptions.Unit", L"BPM")), "A waiting unit tab takes no click.");
        Check(ChosenTab(canvas, "PlayOptions.Unit") == L"x" && Box(canvas, 0).Value() == 1.2,
              "Without a chart x1.20 stays x1.20.");
        f.panel->Open(options, Taiko(0.0));
        Check(TextOf(canvas, "PlayOptions.scrollSpeed.Other").empty() && !Find(canvas.Root(), "PlayOptions.Unit").IsEnabled(),
              "A base BPM of 0 counts as none.");
        std::cout << "Play options units: BPM and x conversion, other-unit values and ranges passed." << std::endl;
    }

    // A box the player did not touch keeps the value it was opened with, even outside its range or with more places
    // than it shows; a touched one gives the box's value.
    void TestUntouchedValuesKept()
    {
        Fixture f;
        auto &canvas = *f.canvas;
        ChosenPlayOptions odd;
        odd.scrollSpeed = 0.03;
        odd.accelerate = 1.125;
        odd.random.attemptProbability = .125;
        odd.judgeLevel = JudgeLevel{72.5};
        f.panel->Open(odd, Taiko());
        f.panel->Close();
        const auto kept = f.panel->TakeApplied();
        Check(kept && kept->scrollSpeed == 0.03 && kept->accelerate == 1.125, "Untouched speeds keep their values.");
        Check(kept->random.attemptProbability == .125 && kept->judgeLevel == JudgeLevel{72.5},
              "Untouched Random and JudgeLevel keep their values.");
        ChosenPlayOptions fast;
        fast.scrollSpeed = 12;
        f.panel->Open(fast, Taiko());
        Check(Box(canvas, 0).Value() == 10, "The box shows the most it holds.");
        f.panel->Close();
        Check(f.panel->TakeApplied()->scrollSpeed == 12, "An untouched speed past the box's range stays.");
        // A touched box gives its value: a committed step, then Done.
        f.panel->Open(odd, Taiko());
        Box(canvas, 1).SetValue(1.5);
        static_cast<void>(f.panel->ProcessAction(ActionFor(canvas, "PlayOptions.accelerate.Box", Action::ValueCommitted{1.5})));
        f.panel->Close();
        const auto touched = f.panel->TakeApplied();
        Check(touched && touched->accelerate == 1.5 && touched->scrollSpeed == 0.03,
              "Only the touched box changes its value.");
    }

    // The Pitch switches read as "the pitch changes": on, the BGM or hit sounds follow Accelerate's pitch; off, they
    // keep theirs. The saved values keep their meaning (preserve...Pitch), so a switch shows the opposite of its value.
    void TestPitchSwitches()
    {
        Fixture f;
        auto &canvas = *f.canvas;
        ChosenPlayOptions defaults;
        f.panel->Open(defaults, Taiko());
        Check(SwitchOn(canvas, "PlayOptions.musicPitch") && !defaults.preserveMusicPitch,
              "By default the BGM follows Accelerate's pitch: its Pitch switch is on.");
        Check(!SwitchOn(canvas, "PlayOptions.hitPitch") && defaults.preserveHitSoundPitch,
              "By default the hit sounds keep their pitch: their Pitch switch is off.");
        f.Click("PlayOptions.musicPitch");
        f.Click("PlayOptions.hitPitch");
        Check(!SwitchOn(canvas, "PlayOptions.musicPitch") && SwitchOn(canvas, "PlayOptions.hitPitch"),
              "Clicking each row turns its switch.");
        f.panel->Close();
        const auto turned = f.panel->TakeApplied();
        Check(turned && turned->preserveMusicPitch && !turned->preserveHitSoundPitch,
              "BGM switched off keeps its pitch; hit sounds switched on follow Accelerate.");
        // A saved setting opens as it was: its preserve values show reversed and come back unchanged.
        f.panel->Open(*turned, Taiko());
        Check(!SwitchOn(canvas, "PlayOptions.musicPitch") && SwitchOn(canvas, "PlayOptions.hitPitch"),
              "Saved preserve values open as the opposite switches.");
        f.panel->Close();
        const auto kept = f.panel->TakeApplied();
        Check(kept && kept->preserveMusicPitch == turned->preserveMusicPitch &&
                  kept->preserveHitSoundPitch == turned->preserveHitSoundPitch,
              "Opening and closing keeps the saved pitch values.");
    }

    void TestDraftValidationAndReset()
    {
        Fixture f;
        auto &canvas = *f.canvas;
        auto &panel = *f.panel;
        f.texts.SetLanguage(Language::Japanese);
        panel.RefreshTexts();
        panel.Open({}, Taiko());
        Check(ui_kit::DropdownOf(Find(canvas.Root(), "PlayOptions.HpGauge")).Items() == std::vector<std::wstring>{L"Floating", L"Easy", L"Normal", L"Hard", L"Lunatic"},
              "HP offers Floating and the four gauges by name.");
        for (std::size_t i = 0; i < 4; ++i)
            Check(Box(canvas, i).Style().field.text.fonts.base == f.fonts.NumberMedium(),
                  "Play option boxes use the Barlow number face.");
        // JudgeLevel: its value waits, dim, until the switch takes the chart's JudgeLevel over.
        Check(!Find(canvas.Root(), "PlayOptions.judgeLevel.Box").IsEnabled(), "JudgeLevel's box waits while the chart's own is used.");
        Check(panel.ProcessAction(ChooseTab(canvas, "PlayOptions.Unit", L"BPM")), "The BPM unit tab chooses BPM.");
        f.Click("PlayOptions.ignoreScroll"); f.Click("PlayOptions.metronome");
        f.Click("PlayOptions.musicPitch"); f.Click("PlayOptions.overrideJudge");
        Check(Find(canvas.Root(), "PlayOptions.judgeLevel.Box").IsEnabled(), "Taking JudgeLevel over enables its box.");
        Commit(panel, canvas, 0, 240); Commit(panel, canvas, 1, 1.5); Commit(panel, canvas, 2, 60);
        f.Click("PlayOptions.Tab.Mode");
        f.Click("PlayOptions.random"); f.Click("PlayOptions.mirror");
        Check(ChosenTab(canvas, "PlayOptions.MaxStrokes.Tabs") == L"2", "Max Stroke starts on its default, 2.");
        Check(panel.ProcessAction(ChooseTab(canvas, "PlayOptions.MaxStrokes.Tabs", L"3")) &&
                  ChosenTab(canvas, "PlayOptions.MaxStrokes.Tabs") == L"3",
              "A Max Stroke tab selects itself.");
        Commit(panel, canvas, 3, 35);
        Seed(canvas).SetText(L"18446744073709551615");
        Check(!panel.TakeApplied(), "Editing never publishes before the panel closes.");
        panel.ProcessInput({}, {});
        Check(panel.ProcessAction(ActionFor(canvas, "PlayOptions.Apply")) && !panel.IsVisible(), "Done applies immediately.");
        auto applied = panel.TakeApplied();
        Check(applied && applied->scrollUnit == PlayOptions::ScrollUnit::Bpm && applied->scrollSpeed == 240,
              "Done applies the speed in BPM.");
        Check(applied->random.enabled && applied->mirror, "Done applies Random and Mirror.");
        Check(applied->metronome && applied->ignoreScrollEffects, "Done applies Metronome and NSV.");
        Check(applied->randomSeed == UINT64_MAX && applied->random.attemptProbability == .35,
              "Done applies the Random details with uint64 precision.");
        Check(applied->accelerate == 1.5 && applied->preserveMusicPitch && applied->preserveHitSoundPitch,
              "Done applies Accelerate and its pitch switches.");
        Check(applied->judgeLevel == JudgeLevel{60} && applied->hpGauge == HpGaugeKind::Floating,
              "Done applies the JudgeLevel override and the gauge.");
        Check(TaikoMaxStrokes(*applied) == 3, "Done applies the chosen Max Stroke.");
        Check(ChangedPlayOptionCount(*applied, TaikoOptionDefinitions()) == 9 &&
                  ChangedPlayOptionCount({}, TaikoOptionDefinitions()) == 0 && ChangedPlayOptionCount(*applied, {}) == 8,
              "The Play options badge counts changed option groups; a plain play shows none.");
        Check(!panel.TakeApplied(), "A successful close publishes once.");
        // The boxes keep their numbers in range; only the typed seed can be refused.
        panel.Open(*applied, Taiko());
        Seed(canvas).SetText(L"18446744073709551616"); panel.Close();
        Check(panel.IsVisible() && !panel.TakeApplied(), "Seed overflow keeps the panel open without publishing.");
        Check(panel.ShownPane() == PlayOptionsPanel::Pane::Mode && panel.TakeFocusRequest(),
              "A refused seed shows the mode's tab and asks for the seed's focus.");
        Check(TextOf(canvas, "PlayOptions.StatusText").find(L"確認") != std::wstring::npos,
              "Error guidance uses the chosen explanation language.");
        for (const auto *text : {L"-1", L"1.5", L"x"})
        {
            Seed(canvas).SetText(text); panel.Close();
            Check(panel.IsVisible() && !panel.TakeApplied(), "A seed that is no whole number is refused.");
        }
        // Turning Random off does not hide a refused seed: it stays in reach to be repaired.
        f.Click("PlayOptions.random");
        Check(Shown(canvas, "PlayOptions.seed.Field") && Find(canvas.Root(), "PlayOptions.seed.Field").IsEnabled(),
              "A refused seed stays in reach with Random off.");
        Check(panel.ProcessAction(ActionFor(canvas, "PlayOptions.Reset")) && panel.IsVisible() && !panel.TakeApplied(),
              "Reset restores the draft; it is applied on close.");
        Check(TextOf(canvas, "PlayOptions.StatusText").empty() || !Shown(canvas, "PlayOptions.StatusText"),
              "Reset clears the refusal.");
        // Without a refusal the seed waits with Random off; with Random on, Escape in it (outside a composition)
        // closes and applies like Done.
        Check(!Find(canvas.Root(), "PlayOptions.seed.Field").IsEnabled(), "The seed waits while Random is off.");
        Check(!panel.ProcessAction(Action{Seed(canvas).Owner().Id(), Action::TextCanceled{}, 0}),
              "A waiting seed takes no action.");
        f.Click("PlayOptions.random");
        panel.ProcessInput({}, {});
        Check(panel.ProcessAction(Action{Seed(canvas).Owner().Id(), Action::TextCanceled{}, 0}), "The seed's Escape reaches the panel.");
        const auto defaults = panel.TakeApplied();
        Check(defaults && defaults->scrollUnit == PlayOptions::ScrollUnit::Multiplier && defaults->scrollSpeed == 1,
              "Esc applies every default.");
        Check(defaults->accelerate == 1 && defaults->random.enabled, "Esc applies the default rate and the Random just turned on.");
        Check(!defaults->mirror && !defaults->metronome, "Esc applies the default switches.");
        Check(!defaults->ignoreScrollEffects && !defaults->randomSeed && defaults->random.attemptProbability == 1,
              "Esc applies every default.");
        Check(!defaults->preserveMusicPitch && defaults->preserveHitSoundPitch, "Esc applies the default pitch switches.");
        Check(!defaults->judgeLevel && TaikoMaxStrokes(*defaults) == 2, "Esc applies the chart's JudgeLevel and Max Stroke 2.");
        // A switch on the other tab takes no action: a stale click is refused.
        panel.Open({}, Taiko());
        Check(!panel.ProcessAction(ActionFor(canvas, "PlayOptions.mirror")), "Hidden controls reject stale actions.");
        // The 760 wide modal fits a 4:3 canvas whole; only a canvas it does not fit scales it down.
        canvas.SetFixedLogicalSize({960, 720}); panel.SetViewport(720);
        const auto fitting = Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas();
        Check(std::abs(fitting.width - 760) < .5F && fitting.x >= -480.5F && fitting.x + fitting.width <= 480.5F,
              "A 4:3 screen keeps the modal whole.");
        canvas.SetFixedLogicalSize({700, 720}); panel.SetViewport(720);
        const auto narrow = Find(canvas.Root(), "PlayOptions.Panel").BoundsInCanvas();
        Check(std::abs(narrow.width - 700) < .5F && narrow.x >= -350.5F && narrow.x + narrow.width <= 350.5F,
              "A screen narrower than the modal scales it down to fit.");
        panel.Dismiss(); Check(!panel.TakeApplied(), "Scene/lifetime dismissal never publishes unfinished values.");
    }

    // An option's letters come from one key of the [PlayOptions] table: a language file that renames NSV renames the
    // panel's switch and the record row's letters together.
    void TestOptionLetters()
    {
        const auto folder = std::filesystem::temp_directory_path() / L"youmu-play-option-letters";
        std::filesystem::create_directories(folder);
        std::ofstream(folder / L"en.ini") << "[Modes]\nTaiko=\"TK\"\n[PlayOptions]\nignoreScroll=\"XSV\"\nmirrorMark=\"MI\"\n";
        {
            auto canvas = std::make_unique<Visual2DCanvas>(Size{1280, 720}, CanvasScaleMode::Fixed);
            const TextCatalog renamed(folder);
            const BuiltInAssets assets = InstallTestAssets();
            const UiFonts fonts{assets};
            const auto theme = std::make_unique<const UiTheme>(fonts);
            SkinSetSelection skin{assets};
            std::optional<PlayOptionsPanel> panel(std::in_place, *canvas, renamed, skin, *theme);
            panel->SetViewport(720);
            panel->Open({}, Taiko());
            PlayOptions options;
            options.ignoreScrollEffects = options.mirror = true;
            const auto tokens = RecordOptionTokens(options, RecordOptionMarksOf(renamed), std::nullopt);
            const auto &label = Find(Find(canvas->Root(), "PlayOptions.ignoreScroll"), "Label");
            Check(label.GetComponent<TextVisualComponent>()->Text() == L"XSV" &&
                      tokens == std::vector<std::wstring>{L"MI", L"XSV"},
                  "A renamed option letter reaches the panel and the record row from one key.");
            const auto &modeLabel = Find(Find(canvas->Root(), "PlayOptions.Tab.Mode"), "Label");
            Check(modeLabel.GetComponent<TextVisualComponent>()->Text() == L"TK", "A renamed mode names the mode's tab.");
            panel->Open({}, {"Drums", {}, std::nullopt});
            Check(modeLabel.GetComponent<TextVisualComponent>()->Text() == L"Drums", "A mode the texts do not name shows its id.");
            panel.reset(); // Before the Canvas it draws on.
        }
        std::error_code error;
        std::filesystem::remove_all(folder, error);
        std::cout << "Play options letters: one text key per spelling passed." << std::endl;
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
            visuals_.Initialize(*services.visual2DRendering, {1280, 720});
            SongCatalogEntry song; song.music.names = {"Alpha"}; song.patterns.resize(1);
            song.patterns[0].noteCount = 10; song.patterns[0].pattern.mode = "Taiko";
            song.patterns[0].pattern.baseBpm = 130;
            EditCatalog(selection_, [&](auto &catalog) { catalog.songs.push_back(song); }); selection_.SetSearchText(L"Alpha");
            view_ = std::make_unique<MusicSelectView>(visuals_, selection_, CreateSongSelectRole(SongSelectPurpose::Gameplay)->Features(), texts_, options_, skin_,
                theme_, "build/play-options-panel-20261105/native-records.sqlite3");
            view_->Initialize(services); canvas_ = visuals_.FindCanvas(1);
            Check(canvas_ != nullptr, "Native play options share the song selection Canvas.");
            Click("PlayOptions");
            Check(Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(), "Footer opens the new in-game panel.");
            Check(!view_->Update({}, .2), "Opening does not launch a chart.");
            Check(!Find(canvas_->Root(), "PlayOptions.Badge").IsVisible(), "Plain play options show no badge.");
            Check(TextOf(*canvas_, "PlayOptions.scrollSpeed.Other") == L"130 BPM",
                  "The song selection lends the selected chart's base BPM.");
            // A press on a box opens it for typing through the view's keyboard router.
            Press("PlayOptions.scrollSpeed.Box");
            auto &speed = Box(*canvas_, 0);
            Check(speed.IsEditing(), "A press on a box opens it for typing.");
            // Typed and taken with Enter: the box reports the value, so Done applies it.
            InputState typing;
            InputStateTestAccess::Text(typing, {TextInputEvent::EditKey{'A', true, false, false}});
            for (const char32_t typed : {U'2', U'.', U'7', U'5'})
                InputStateTestAccess::Text(typing, {TextInputEvent::Character{typed}});
            Check(!view_->Update(typing, 0), "Typing in a box never leaves song selection.");
            InputState enter; InputStateTestAccess::Key(enter, VK_RETURN, true);
            InputStateTestAccess::Text(enter, {TextInputEvent::EditKey{VK_RETURN, false, false, false}});
            Check(!view_->Update(enter, 0) && speed.Value() == 2.75, "Enter takes the typed speed.");
            Check(Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(), "Enter in a box leaves the panel open.");
            InputState controls; InputStateTestAccess::Key(controls, VK_LCONTROL, true); InputStateTestAccess::Key(controls, 'O', true);
            Check(!view_->Update(controls, 0) &&
                      !Find(canvas_->Root(), "Options.Panel").IsVisible(), "Play panel isolates Ctrl+O from global options.");
            Click("Go");
            Check(Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible() && selection_.CurrentPlayOptions().scrollSpeed == 1,
                  "Backdrop blocks underlying launch and edits remain unpublished.");
            // Escape ends the typing first (the box's); the next Escape closes and applies the panel without going Back.
            InputState escape; InputStateTestAccess::Key(escape, VK_ESCAPE, true);
            InputStateTestAccess::Text(escape, {TextInputEvent::EditKey{VK_ESCAPE, false, false, false}});
            Check(!view_->Update(escape, 0), "Escape in a box never leaves song selection.");
            for (int frame = 0; frame < 3 && Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(); ++frame)
            {
                InputState again; InputStateTestAccess::Key(again, VK_ESCAPE, true);
                Check(!view_->Update(again, 0), "Escape never leaves song selection while the panel is open.");
            }
            Check(selection_.CurrentPlayOptions().scrollSpeed == 2.75 && !Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(),
                  "Escape closes and applies the panel once the box gave the keyboard up.");
            Check(selection_.SearchText() == L"Alpha" && selection_.FocusedPosition() == 0 && selection_.PatternIndex() == 0,
                  "Closing preserves search and selected song/chart.");
            Click("PlayOptions"); static_cast<void>(view_->Update({}, .2));
            Check(Box(*canvas_, 0).Value() == 2.75, "Reopening shows the applied value.");
            Check(Find(canvas_->Root(), "PlayOptions.Badge").IsVisible() &&
                      Find(Find(canvas_->Root(), "PlayOptions.Badge"), "Count").GetComponent<TextVisualComponent>()->Text() == L"1",
                  "A changed scroll speed shows a badge of one.");
            // Taiko can play itself, so song select's panel offers Auto; the badge counts it with the speed.
            // The middle of the Auto card is its export button's, so the switch itself is pressed.
            Click(Find(Find(canvas_->Root(), "PlayOptions.autoPlay"), "Switch")); Click("PlayOptions.Apply");
            Check(selection_.CurrentPlayOptions().autoPlay &&
                      Find(Find(canvas_->Root(), "PlayOptions.Badge"), "Count").GetComponent<TextVisualComponent>()->Text() == L"2",
                  "Auto is chosen in song select and counted on the badge.");
            Click("PlayOptions"); static_cast<void>(view_->Update({}, .2));
            Click("PlayOptions.Reset"); Click("PlayOptions.Apply");
            Check(!selection_.CurrentPlayOptions().autoPlay, "Reset turns Auto off there too.");
            Check(selection_.CurrentPlayOptions().scrollSpeed == 1 && !Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(),
                  "Actual pointer Reset then Close applies the default.");
            // F1 opens the panel straight from song selection; inside it F2 resets and F1 closes and applies.
            EditPlayOptions(selection_, [&](auto &options) { options.mirror = true; });
            EditPlayOptions(selection_, [&](auto &options) { options.scrollSpeed = 2; });
            InputState f1; InputStateTestAccess::Key(f1, VK_F1, true);
            Check(!view_->Update(f1, 0) && Find(canvas_->Root(), "PlayOptions.Overlay").IsVisible(),
                  "F1 opens Play options directly.");
            Check(Box(*canvas_, 0).Value() == 2 && selection_.CurrentPlayOptions().mirror,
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
            // Short stress: a panel with real images opened 600 times, its mode option cards replaced each time. The
            // cards' icon leases go with them, so the live leases stay where one opening left them.
            const std::size_t leasesBefore = visuals_.LiveLeases();
            {
                const auto extra = std::make_unique<PlayOptionsPanel>(*canvas_, texts_, skin_, theme_, &visuals_);
                extra->SetViewport(720);
                extra->Open({}, {"Taiko", TaikoOptionDefinitions(), 130.0});
                const std::size_t opened = visuals_.LiveLeases();
                for (int round = 0; round < 300; ++round)
                {
                    extra->Open({}, {"Taiko", {}, std::nullopt});
                    extra->Open({}, {"Taiko", TaikoOptionDefinitions(), 130.0});
                }
                Check(visuals_.LiveLeases() == opened, "Replacing the mode option cards 600 times keeps one set of icon leases.");
                extra->Dismiss();
            }
            Check(visuals_.LiveLeases() == leasesBefore, "A panel that goes releases every icon lease it took.");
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
        void Click(std::string_view name) { Click(Find(canvas_->Root(), name)); }
        void Click(const Visual2DNode &node)
        {
            const auto b = node.BoundsInCanvas();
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
        Report &report_; Visual2DCanvas *canvas_{};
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
    TestSwitchRowPress();
    TestPanes();
    TestAutoPlaySwitch();
    TestAutoExport();
    TestEachSwitchKeepsItsOwnOption();
    TestOpenSeed();
    TestUnits();
    TestUntouchedValuesKept();
    TestPitchSwitches();
    TestDraftValidationAndReset();
    TestFunctionKeysWhileTyping();
    TestOptionLetters();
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
    std::cout << "Play options panes, units, Done/apply, Reset, seed validation, HP gauge, scaling and native isolation passed.\n";
}
