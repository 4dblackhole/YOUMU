#include "EditorMenuTests.h"
#include "QuietTextHost.h"
#include "EditorScene/Submodules/EditorLayout.h"
#include "EditorScene/Submodules/EditorMenuBar.h"
#include "TestAssets.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>
#include <Windows.h>

using namespace PhantomCore;

namespace
{
    void Check(bool value, const char *message)
    {
        if (!value)
            throw std::runtime_error(message);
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

    // The editor's Canvas with its routers and the menu bar, driven one Update at a time. Each Update hands the
    // Canvas's actions to the bar, as the editor does, and keeps the actions the bar named.
    struct MenuScreen
    {
        Visual2DCanvas canvas{{1280, 720}};
        Visual2DInputRouter pointer;
        Visual2DKeyboardRouter keyboard;
        QuietTextHost host;
        EditorMenuBar *bar{};
        std::vector<EditorMenuAction> chosen;
        std::vector<std::size_t> tabs;
        std::size_t foreign{};
        NodeId probe{};

        void Take()
        {
            canvas.Update(0.0);
            for (const Action &action : canvas.TakeActions())
            {
                const auto answer = bar->Handle(action);
                if (answer.action)
                    chosen.push_back(*answer.action);
                if (answer.tab)
                    tabs.push_back(*answer.tab);
                foreign += action.source == probe ? 1 : 0;
            }
        }
        void Pointer(const Point at, const bool down, const bool pressed, const bool released)
        {
            PointerInput input;
            input.available = true;
            input.position = at;
            input.leftButtonDown = down;
            input.leftButtonPressed = pressed;
            input.leftButtonReleased = released;
            pointer.Process(canvas, input);
            const KeyboardCanvas entry{&canvas, &pointer, {}};
            static_cast<void>(keyboard.Process({&entry, 1}, {{}, &host}));
            Take();
        }
        void Click(const Point at)
        {
            Pointer(at, true, true, false);
            Pointer(at, false, false, true);
        }
        void Key(const std::uint16_t virtualKey)
        {
            const std::vector<TextInputEvent> events{TextInputEvent{TextInputEvent::EditKey{virtualKey, false, false, false}}};
            const KeyboardCanvas entry{&canvas, &pointer, {}};
            static_cast<void>(keyboard.Process({&entry, 1}, {events, &host}));
            Take();
        }
        void Idle()
        {
            const KeyboardCanvas entry{&canvas, &pointer, {}};
            static_cast<void>(keyboard.Process({&entry, 1}, {{}, &host}));
            Take();
        }
    };

    [[nodiscard]] Point CenterOf(const Visual2DNode &node)
    {
        const Rect bounds = node.BoundsInCanvas();
        return {bounds.x + bounds.width * .5F, bounds.y + bounds.height * .5F};
    }

    // The visible row of the open menu whose caption is text (a pooled row shows one item).
    [[nodiscard]] const Visual2DNode *RowOf(Visual2DNode &list, const std::wstring_view text)
    {
        const Visual2DNode *found = nullptr;
        for (std::vector<const Visual2DNode *> stack{&list}; !stack.empty();)
        {
            const Visual2DNode *node = stack.back();
            stack.pop_back();
            if (!node->IsVisible())
                continue;
            const auto *label = node->Name() == "Label" ? node->GetComponent<TextVisualComponent>() : nullptr;
            if (label != nullptr && label->Text() == text)
                found = node->Parent();
            for (const auto &child : node->Children())
                stack.push_back(child.get());
        }
        return found;
    }

    [[nodiscard]] std::vector<std::wstring> Details(Visual2DNode &list)
    {
        std::vector<std::wstring> keys;
        for (std::vector<const Visual2DNode *> stack{&list}; !stack.empty();)
        {
            const Visual2DNode *node = stack.back();
            stack.pop_back();
            if (!node->IsVisible())
                continue;
            if (node->Name() == "Detail")
                keys.emplace_back(node->GetComponent<TextVisualComponent>()->Text());
            for (const auto &child : node->Children())
                stack.push_back(child.get());
        }
        return keys;
    }
} // namespace

void TestEditorMenu()
{
    const BuiltInAssets assets = InstallTestAssets();
    const UiFonts fonts{assets};
    const auto themeOwner = std::make_unique<const UiTheme>(fonts); // On the heap: tests keep their stack small.
    const UiTheme &theme = *themeOwner;
    TextCatalog texts(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "Client/Texts/Languages");
    const auto screenOwner = std::make_unique<MenuScreen>();
    MenuScreen &screen = *screenOwner;
    // The editor's frame node: centred, scaled down on screens narrower than 16:9.
    auto &frameNode = screen.canvas.CreateNode(Anchor::Center, "Editor");
    EditorMenuBar menu{theme};
    screen.bar = &menu;
    menu.Initialize(screen.canvas, frameNode, texts);
    const EditorMenuDocument document{L"Feathered Horizon", L"Aoi Sorano", L"Easy", L"TAIKO"};
    menu.Show(document, false);
    auto *bar = Find(screen.canvas.Root(), "Editor.MenuBar");
    auto *file = Find(screen.canvas.Root(), "Editor.Menu.File");
    auto *edit = Find(screen.canvas.Root(), "Editor.Menu.Edit");
    auto *viewMenu = Find(screen.canvas.Root(), "Editor.Menu.View");
    auto *title = Find(screen.canvas.Root(), "Editor.Document.Title");
    auto *pattern = Find(screen.canvas.Root(), "Editor.Document.Pattern");
    auto *unsaved = Find(screen.canvas.Root(), "Editor.Document.Unsaved");
    if (!bar || !file || !edit)
        throw std::runtime_error("Editor menu nodes are missing.");
    if (viewMenu == nullptr)
        throw std::runtime_error("Editor menu nodes are missing.");
    if (!title || !pattern || !unsaved)
        throw std::runtime_error("Editor document nodes are missing.");
    const auto text = [](const Visual2DNode *node) { return std::wstring(node->GetComponent<TextVisualComponent>()->Text()); };
    Check(!menu.IsOpen() && screen.canvas.Overlays().OpenCount() == 0, "Menus must start closed.");
    Check(text(file) == L"File" && text(edit) == L"Edit" && text(viewMenu) == L"View",
          "Menu captions remain English when explanations use Korean.");
    Check(!unsaved->IsVisible() && text(title) == L"Feathered Horizon" && text(pattern) == L"[Easy]",
          "The bar names the document and its difficulty apart.");
    menu.Show(document, true);
    Check(unsaved->IsVisible(), "The gold dot marks unsaved changes.");
    texts.SetLanguage(Language::English);
    menu.Show(document, false);
    Check(text(file) == L"File" && text(edit) == L"Edit" && !unsaved->IsVisible(),
          "The bar shows the language and the saved state again.");

    // The tabs stand between View and the document's names; a press on another tab names it, a locked one nothing.
    const auto tab = [](const wchar_t *caption, const bool enabled) { return Tab{caption, 60, enabled}; };
    menu.ShowTabs({tab(L"Compose", true), tab(L"Audio", true), tab(L"Metadata", false)}, 0);
    screen.canvas.Update(0.0);
    auto &tabs = *menu.Tabs();
    const Rect tabsBounds = tabs.BoundsInCanvas(), editBounds = edit->BoundsInCanvas();
    const Rect viewBounds = viewMenu->BoundsInCanvas();
    Check(std::abs(viewBounds.x - editBounds.x - editBounds.width) < .01F, "View stands right after Edit.");
    Check(tabsBounds.x > viewBounds.x + viewBounds.width && title->BoundsInCanvas().x > tabsBounds.x + tabsBounds.width,
          "The tabs stand between View and the title.");
    auto &group = *tabs.GetComponent<TabGroupComponent>();
    screen.Click(CenterOf(*group.TabNode(1)));
    Check(screen.tabs == std::vector<std::size_t>{1} && screen.chosen.empty(), "A press on a tab names it once.");
    screen.Click(CenterOf(*group.TabNode(2)));
    Check(screen.tabs.size() == 1, "A locked tab takes no press.");
    // The names stand at the right: the dot's place (kept while hidden) ends one edge gap before the mode badge, the
    // order stays title · artist [difficulty], and a short title leaves room after the tabs.
    const Rect mode = Find(screen.canvas.Root(), "Editor.Document.Mode")->BoundsInCanvas();
    const Rect artistBounds = Find(screen.canvas.Root(), "Editor.Document.Artist")->BoundsInCanvas();
    const Rect dot = unsaved->BoundsInCanvas(), patternBounds = pattern->BoundsInCanvas();
    const float gapToBadge = mode.x - (dot.x + dot.width);
    Check(gapToBadge > 0 && gapToBadge < 17, "The names end at the mode badge.");
    Check(title->BoundsInCanvas().x < artistBounds.x && artistBounds.x < patternBounds.x && patternBounds.x < dot.x,
          "Title, artist, difficulty and the dot keep their order.");
    Check(title->BoundsInCanvas().x > tabsBounds.x + tabsBounds.width + 100, "A short title stands well off the tabs.");
    const std::wstring longTitle(200, L'W');
    menu.Show({longTitle, longTitle, longTitle, L"TAIKO"}, true);
    const Rect names = title->BoundsInCanvas();
    Check(names.x > tabsBounds.x + tabsBounds.width && names.x < tabsBounds.x + tabsBounds.width + 25 &&
              names.x + names.width <= mode.x,
          "A long title starts after the tabs and stays before the mode badge.");
    menu.Show(document, false);

    const std::array fileActions{EditorMenuAction::Save, EditorMenuAction::Reload, EditorMenuAction::OpenYmmFolder,
                                 EditorMenuAction::OpenYmpFolder, EditorMenuAction::OpenYmeFolder};
    const std::array fileKeys{"Editor.menuSave", "Editor.menuReload", "Editor.openYmmFolder", "Editor.openYmpFolder",
                              "Editor.openYmeFolder"};
    const std::array editKeys{"Editor.menuUndo", "Editor.menuRedo", "Editor.menuCopy", "Editor.menuPaste",
                              "Editor.menuPasteWithBlanks", "Editor.menuFindReplace"};
    const std::array editActions{EditorMenuAction::Undo, EditorMenuAction::Redo, EditorMenuAction::Copy,
                                 EditorMenuAction::Paste, EditorMenuAction::PasteWithBlanks,
                                 EditorMenuAction::FindReplace};
    struct MenuRows
    {
        EditorMenu menu;
        Visual2DNode *button;
        std::span<const char *const> keys;
        std::span<const EditorMenuAction> actions;
    };
    const std::array viewKeys{"Editor.menuResetLayout"};
    const std::array viewActions{EditorMenuAction::ResetLayout};
    const std::array menus{MenuRows{EditorMenu::File, file, fileKeys, fileActions},
                           MenuRows{EditorMenu::Edit, edit, editKeys, editActions},
                           MenuRows{EditorMenu::View, viewMenu, viewKeys, viewActions}};
    for (const Size viewport : {Size{1920, 1080}, {1280, 720}, {900, 720}, {2560, 1080}, {3840, 1080}})
    {
        screen.canvas.SetViewportSize(viewport);
        const auto frame = editor_layout::CalculateFrame(screen.canvas.LogicalSize().width);
        frameNode.Transform().SetScale(frame.scale, frame.scale, 1);
        menu.Resize(frame.width, frame.scale);
        screen.canvas.Update(0.0);
        const auto bounds = bar->BoundsInCanvas();
        Check(std::abs(bounds.width - frame.width * frame.scale) < .01F &&
                  std::abs(bounds.y + bounds.height - 360 * frame.scale) < .01F,
              "Menu must span the top edge of the editor frame.");
        Check(std::abs(bounds.height - EditorMenuBar::Height * frame.scale) < .01F, "The bar is Height high.");
        for (const MenuRows &which : menus)
        {
            for (std::size_t i = 0; i < which.actions.size(); ++i)
            {
                screen.Click(CenterOf(*which.button));
                Check(menu.IsOpen() && screen.chosen.empty(),
                      "A click on a menu's caption opens it without an action.");
                screen.Idle();
                Check(menu.IsOpen(), "An open menu stays open between events.");
                Visual2DNode *list = menu.OpenList();
                Check(list != nullptr, "The open menu has its list.");
                // The rows in order; the menu's own captions in the current language.
                const std::wstring caption(texts.Get(which.keys[i]));
                const Visual2DNode *row = list != nullptr ? RowOf(*list, caption) : nullptr;
                Check(row != nullptr, "Each item has its row.");
                if (row == nullptr)
                    continue;
                screen.Click(CenterOf(*row));
                Check(screen.chosen.size() == 1 && screen.chosen.front() == which.actions[i],
                      "Each row names its own action.");
                Check(!menu.IsOpen(), "A chosen row closes the menu.");
                screen.Idle();
                Check(screen.chosen.size() == 1, "A menu action does not repeat.");
                screen.chosen.clear();
            }
        }
    }

    // Keys at the right end of the items.
    menu.Toggle(EditorMenu::Edit, false);
    screen.Idle();
    auto keys = menu.OpenList() != nullptr ? Details(*menu.OpenList()) : std::vector<std::wstring>{};
    std::ranges::sort(keys);
    Check(keys == std::vector<std::wstring>{L"Ctrl+C", L"Ctrl+F", L"Ctrl+Shift+V", L"Ctrl+V", L"Ctrl+Y", L"Ctrl+Z"},
          "Each Edit item shows its key at its right end.");
    menu.Toggle(EditorMenu::Edit, false);
    Check(!menu.IsOpen(), "Toggling the open menu closes it.");

    // The keyboard: a menu opened from the keys points at its first item.
    menu.Toggle(EditorMenu::File, true);
    screen.Idle();
    screen.Key(VK_ESCAPE);
    Check(!menu.IsOpen() && screen.chosen.empty(), "Escape closes the menu with no action.");
    menu.Toggle(EditorMenu::File, true);
    screen.Idle();
    screen.Key(VK_RETURN);
    Check(screen.chosen == std::vector{EditorMenuAction::Save} && !menu.IsOpen(), "Enter runs the first item at once.");
    screen.chosen.clear();
    screen.Key(VK_RETURN);
    Check(screen.chosen.empty(), "A closed menu takes no Enter.");
    menu.Toggle(EditorMenu::File, true);
    screen.Idle();
    screen.Key(VK_DOWN);
    screen.Key(VK_RETURN);
    Check(screen.chosen == std::vector{EditorMenuAction::Reload}, "Down moves to the next item.");
    screen.chosen.clear();
    menu.Toggle(EditorMenu::File, true);
    screen.Idle();
    screen.Key(VK_UP);
    screen.Key(VK_RETURN);
    Check(screen.chosen == std::vector{EditorMenuAction::Save}, "Up from the first item stays there (engine menus).");
    screen.chosen.clear();

    // A press outside closes the menu and reaches nothing below it.
    Visual2DNode &probe = CreateButton(screen.canvas.Root(), {500, -300, 120, 40}, L"Probe", ButtonStyle{}, "Probe");
    screen.probe = probe.Id();
    menu.Toggle(EditorMenu::Edit, false);
    screen.Idle();
    screen.Click(CenterOf(probe));
    Check(!menu.IsOpen() && screen.chosen.empty() && screen.foreign == 0,
          "A press outside closes the menu and clicks nothing below it.");
    screen.Click(CenterOf(probe));
    Check(screen.foreign == 1, "With the menu closed the next press reaches the editor again.");

    // Short stress: two hundred menus opened and closed leave no overlay and no node behind.
    const auto nodes = [&screen] {
        std::size_t count = 0;
        for (std::vector<const Visual2DNode *> stack{&screen.canvas.Root()}; !stack.empty();)
        {
            const Visual2DNode *node = stack.back();
            stack.pop_back();
            ++count;
            for (const auto &child : node->Children())
                stack.push_back(child.get());
        }
        return count;
    };
    const std::size_t before = nodes();
    const auto began = std::chrono::steady_clock::now();
    for (int round = 0; round < 200; ++round)
    {
        menu.Toggle(menus.at(static_cast<std::size_t>(round % 3)).menu, round % 4 < 2);
        screen.Idle();
        menu.Close();
        screen.Idle();
    }
    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    Check(screen.canvas.Overlays().OpenCount() == 0 && nodes() == before, "Menus opened and closed leave nothing behind.");
    std::cout << "Editor menu stress: 200 menus opened and closed in " << elapsed << " ms." << std::endl;

    menu.Toggle(EditorMenu::File, false);
    menu.Shutdown();
    Check(!bar->IsVisible() && !menu.IsOpen() && screen.canvas.Overlays().OpenCount() == 0,
          "Shutdown hides the bar and closes its menu.");
    std::cout << "Editor menu: captions, rows, keys, keyboard, outside press and stress passed." << std::endl;
}
