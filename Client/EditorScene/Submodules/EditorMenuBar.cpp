#include "EditorMenuBar.h"
#include "EditorLayout.h"
#include "EditorNodes.h"
#include "EditorSupport.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <array>
#include <span>
#include <string_view>
#include <vector>

using namespace PhantomCore;

std::optional<EditorMenuAction> EditorShortcut(const InputState &input, const bool typing)
{
    const bool control = input.IsKeyDown(VK_LCONTROL) || input.IsKeyDown(VK_RCONTROL);
    const bool shift = input.IsKeyDown(VK_LSHIFT) || input.IsKeyDown(VK_RSHIFT);
    if (!control)
        return std::nullopt;
    if (input.WasKeyPressed('S'))
        return EditorMenuAction::Save;
    if (typing)
        return std::nullopt;
    if (input.WasKeyPressed('Z'))
        return shift ? EditorMenuAction::Redo : EditorMenuAction::Undo;
    if (input.WasKeyPressed('Y'))
        return EditorMenuAction::Redo;
    if (input.WasKeyPressed('C'))
        return EditorMenuAction::Copy;
    if (input.WasKeyPressed('V'))
        return shift ? EditorMenuAction::PasteWithBlanks : EditorMenuAction::Paste;
    if (input.WasKeyPressed('F'))
        return EditorMenuAction::FindReplace;
    if (input.WasKeyPressed('L'))
        return EditorMenuAction::Reload;
    return std::nullopt;
}

namespace
{
    struct MenuItem
    {
        EditorMenuAction action;
        std::string_view label;
        std::string_view shortcut; // The shortcut's text key ([Keys]); empty without one.
    };
    constexpr std::array FileItems{
        MenuItem{EditorMenuAction::Save, "Editor.menuSave", "Keys.save"},
        MenuItem{EditorMenuAction::Reload, "Editor.menuReload", "Keys.reload"},
        MenuItem{EditorMenuAction::OpenYmmFolder, "Editor.openYmmFolder", ""},
        MenuItem{EditorMenuAction::OpenYmpFolder, "Editor.openYmpFolder", ""},
        MenuItem{EditorMenuAction::OpenYmeFolder, "Editor.openYmeFolder", ""}};
    constexpr std::array EditItems{
        MenuItem{EditorMenuAction::Undo, "Editor.menuUndo", "Keys.undo"},
        MenuItem{EditorMenuAction::Redo, "Editor.menuRedo", "Keys.redo"},
        MenuItem{EditorMenuAction::Copy, "Editor.menuCopy", "Keys.copy"},
        MenuItem{EditorMenuAction::Paste, "Editor.menuPaste", "Keys.paste"},
        MenuItem{EditorMenuAction::PasteWithBlanks, "Editor.menuPasteWithBlanks", "Keys.pasteWithBlanks"},
        MenuItem{EditorMenuAction::FindReplace, "Editor.menuFindReplace", "Keys.findReplace"}};
    constexpr std::array ViewItems{MenuItem{EditorMenuAction::ResetLayout, "Editor.menuResetLayout", ""}};
    // The bar's parts from its left end: File, Edit, View, the tabs, then the document; the mode badge at the right
    // end.
    constexpr float FileWidth = 56, EditWidth = 58, ViewWidth = 60, NameGap = 8, EdgeGap = 16;
    constexpr float TabsLeft = FileWidth + EditWidth + ViewWidth + editor_layout::TabsGap;
    constexpr float BadgeWidth = 93, BadgeHeight = 24, BadgeTop = 6, NewWidth = 40, NewHeight = 18, DotSize = 8;
    constexpr float LineShare = 1.36F;
    // With the shell's other bars: under the dialog scrim, so an open dialog takes the presses on the tabs.
    constexpr std::int32_t BarZ = 3;
    constexpr float DotRadius = 4;

    // Each menu's items and caption key, in EditorMenu order.
    struct MenuOf
    {
        std::span<const MenuItem> items;
        std::string_view caption;
    };
    constexpr std::array Menus{MenuOf{FileItems, "Editor.fileMenu"}, MenuOf{EditItems, "Editor.editMenu"},
                               MenuOf{ViewItems, "Editor.viewMenu"}};
    constexpr std::array AllMenus{EditorMenu::File, EditorMenu::Edit, EditorMenu::View};

    [[nodiscard]] std::span<const MenuItem> Items(const EditorMenu menu) noexcept
    {
        return Menus.at(static_cast<std::size_t>(menu)).items;
    }

    void Tint(Visual2DNode &node, const Color color)
    {
        node.GetComponent<SpriteVisualComponent>()->SetTint(color);
    }

    void Caption(Visual2DNode &button, std::wstring text)
    {
        auto &label = *button.GetComponent<TextVisualComponent>();
        if (label.Text() != text)
            label.SetText(std::move(text));
    }
} // namespace

void EditorMenuBar::Initialize(Visual2DCanvas &canvas, Visual2DNode &parent, TextCatalog &texts)
{
    canvas_ = canvas;
    texts_ = texts;
    bar_ = CreatePanel(parent, {}, "Editor.MenuBar");
    bar_->SetZIndex(BarZ);
    const auto &look = theme_->Editor().menuButton;
    file_ = ui_kit::Button(look, *bar_, {0, 0, FileWidth, Height}, L"File", "Editor.Menu.File");
    edit_ = ui_kit::Button(look, *bar_, {FileWidth, 0, EditWidth, Height}, L"Edit", "Editor.Menu.Edit");
    view_ = ui_kit::Button(look, *bar_, {FileWidth + EditWidth, 0, ViewWidth, Height}, L"View", "Editor.Menu.View");
    tabs_ = ui_kit::Tabs(theme_->Editor().tabs, *bar_, editor_layout::TabGap, "Editor.Tabs");
    tabsRight_ = TabsLeft;
    title_ = CreateLabel(*bar_, {}, L"", "Editor.Document.Title");
    artist_ = CreateLabel(*bar_, {}, L"", "Editor.Document.Artist");
    pattern_ = CreateLabel(*bar_, {}, L"", "Editor.Document.Pattern");
    dirtyDot_ = CreatePanel(*bar_, {}, "Editor.Document.Unsaved");
    dirtyDot_->GetComponent<SpriteVisualComponent>()->SetCornerRadius(DotRadius);
    newBadge_ = CreatePanel(*bar_, {}, "Editor.Document.New");
    newLabel_ = CreateLabel(*newBadge_, {}, L"", "Editor.Document.NewLabel");
    modeBadge_ = CreatePanel(*bar_, {}, "Editor.Document.Mode");
    modeLabel_ = CreateLabel(*modeBadge_, {}, L"", "Editor.Document.ModeLabel");
    Restyle();
    Resize(width_, scale_);
}

void EditorMenuBar::Restyle()
{
    if (bar_ == nullptr)
        return;
    const auto &looks = theme_->Editor();
    Tint(*bar_, looks.menuBar);
    Tint(*dirtyDot_, looks.unsaved);
    Tint(*newBadge_, looks.newBadge);
    Tint(*modeBadge_, looks.modeBadge);
    for (const EditorMenu menu : AllMenus)
        ButtonOf(menu).GetComponent<ButtonStyleComponent>()->SetStyle(looks.menuButton);
    TabStyle tabs = looks.tabs;
    tabs.gap = editor_layout::TabGap;
    ui_kit::TabsOf(*tabs_).SetStyle(std::move(tabs));
}

void EditorMenuBar::Resize(const float frameWidth, const float scale)
{
    width_ = frameWidth;
    scale_ = scale;
    if (bar_ == nullptr)
        return;
    bar_->SetBounds({-frameWidth * .5F, 360.0F - Height, frameWidth, Height});
    // A menu stays where it opened; the next one opens at the new size.
    Close();
    LayoutDocument();
}

void EditorMenuBar::LayoutDocument()
{
    using editor_ui::EstimateTextWidth;
    // Title · artist [difficulty], New and the unsaved dot read left to right and end at the mode badge (the dot's
    // place is kept while it is hidden, so the names do not move when the document is saved). When they do not fit,
    // they start after the tabs and the last ones narrow, as far as nothing.
    const float right = width_ - EdgeGap - BadgeWidth - EdgeGap;
    const auto &looks = theme_->Editor();
    const std::wstring artist = document_.artist.empty() ? std::wstring{} : L"· " + document_.artist;
    const std::wstring pattern = document_.pattern.empty() ? std::wstring{} : L"[" + document_.pattern + L"]";
    const auto width = [](const std::wstring &text, const float size) { return EstimateTextWidth(text, size) + 4; };
    float names = width(document_.title, looks.title.size) + width(artist, looks.artist.size) +
                  width(pattern, looks.pattern.size) + NameGap * 3 + DotSize;
    if (!document_.created)
        names += NewWidth + NameGap;
    float x = std::max(tabsRight_ + editor_layout::DocumentGap, right - names);
    const auto place = [&](Visual2DNode &node, const std::wstring &text, const float size) {
        const float line = size * LineShare;
        const float w = std::min(width(text, size), std::max(0.0F, right - x));
        node.SetBounds({x, (Height - line) * .5F, w, line});
        x += w + NameGap;
    };
    place(*title_, document_.title, looks.title.size);
    place(*artist_, artist, looks.artist.size);
    place(*pattern_, pattern, looks.pattern.size);
    newBadge_->SetVisible(!document_.created);
    if (!document_.created)
    {
        newBadge_->SetBounds({x, (Height - NewHeight) * .5F, NewWidth, NewHeight});
        newLabel_->SetBounds({0, 1, NewWidth, NewHeight - 2});
        x += NewWidth + NameGap;
    }
    dirtyDot_->SetBounds({x, (Height - DotSize) * .5F, DotSize, DotSize});
    modeBadge_->SetBounds({width_ - EdgeGap - BadgeWidth, BadgeTop, BadgeWidth, BadgeHeight});
    modeLabel_->SetBounds({0, 3, BadgeWidth, BadgeHeight - 6});
}

void EditorMenuBar::Show(const EditorMenuDocument &document, const bool dirty)
{
    if (bar_ == nullptr)
        return;
    document_ = document;
    const UiFonts &fonts = theme_->Fonts();
    const auto &looks = theme_->Editor();
    using editor_nodes::ShowText;
    for (const EditorMenu menu : AllMenus)
        Caption(ButtonOf(menu), std::wstring(texts_->Get(Menus.at(static_cast<std::size_t>(menu)).caption)));
    ShowText(fonts, *title_, document_.title, looks.title, TextAlignment::Leading);
    ShowText(fonts, *artist_, document_.artist.empty() ? std::wstring{} : L"· " + document_.artist, looks.artist,
             TextAlignment::Leading);
    ShowText(fonts, *pattern_, document_.pattern.empty() ? std::wstring{} : L"[" + document_.pattern + L"]",
             looks.pattern, TextAlignment::Leading);
    ShowText(fonts, *modeLabel_, document_.mode, looks.mode, TextAlignment::Center);
    ShowText(fonts, *newLabel_, std::wstring(texts_->Get("Editor.newBadge")), looks.newLabel, TextAlignment::Center);
    dirtyDot_->SetVisible(dirty);
    LayoutDocument();
}

void EditorMenuBar::ShowTabs(std::vector<Tab> tabs, const std::size_t chosen)
{
    if (bar_ == nullptr)
        return;
    const float width = editor_nodes::TabsWidth(tabs, editor_layout::TabGap);
    tabs_->SetBounds({TabsLeft, 0, width, Height});
    auto &group = ui_kit::TabsOf(*tabs_);
    group.SetTabs(std::move(tabs));
    group.SetChosen(chosen);
    tabsRight_ = TabsLeft + width;
    LayoutDocument();
}

Visual2DNode &EditorMenuBar::ButtonOf(const EditorMenu menu) const noexcept
{
    const std::array buttons{file_.Get(), edit_.Get(), view_.Get()};
    return *buttons.at(static_cast<std::size_t>(menu));
}

bool EditorMenuBar::IsOpen() const noexcept
{
    return canvas_ != nullptr && open_.has_value() && canvas_->Overlays().IsOpen(overlay_);
}

Visual2DNode *EditorMenuBar::OpenList() noexcept
{
    return IsOpen() ? canvas_->Overlays().Content(overlay_) : nullptr;
}

void EditorMenuBar::Close() noexcept
{
    if (IsOpen())
        static_cast<void>(canvas_->Overlays().Close(overlay_));
    open_.reset();
    overlay_ = 0;
}

void EditorMenuBar::Toggle(const EditorMenu menu, const bool keyboard)
{
    if (bar_ == nullptr)
        return;
    const bool same = IsOpen() && open_ == menu;
    Close();
    if (same)
        return;
    std::vector<PopupMenuItem> items;
    for (const MenuItem &item : Items(menu))
    {
        const auto shortcut = item.shortcut.empty() ? std::wstring{} : std::wstring(texts_->Get(item.shortcut));
        items.push_back({std::wstring(texts_->Get(item.label)), false, shortcut});
    }
    PopupMenuStyle style = theme_->Editor().menu;
    style.list = style.list.Scaled(scale_);
    style.width *= scale_;
    Visual2DNode &button = ButtonOf(menu);
    // Below the button's left end (Canvas coordinates, Y up).
    const Rect bounds = button.BoundsInCanvas();
    overlay_ = OpenPopupMenu(canvas_->Overlays(), button, {bounds.x, bounds.y}, items, style);
    open_ = menu;
    Visual2DNode *content = canvas_->Overlays().Content(overlay_);
    auto *list = content != nullptr ? content->GetComponent<PopupListComponent>() : nullptr;
    if (keyboard && list != nullptr)
        list->SetActive(0, true);
}

EditorMenuBar::Answer EditorMenuBar::Handle(const Action &action)
{
    if (bar_ == nullptr)
        return {};
    if (action.source == tabs_->Id())
        return {true, std::nullopt, action.SelectedIndex()};
    for (const EditorMenu menu : AllMenus)
    {
        if (action.source == ButtonOf(menu).Id())
            return HandleMenu(menu, action);
    }
    return {};
}

EditorMenuBar::Answer EditorMenuBar::HandleMenu(const EditorMenu menu, const Action &action)
{
    if (action.Type() == ActionType::Clicked)
        Toggle(menu, false);
    const auto chosen = action.SelectedIndex();
    const auto items = Items(menu);
    if (chosen.has_value() && *chosen < items.size())
    {
        open_.reset();
        return {true, items[*chosen].action, std::nullopt};
    }
    if (action.Type() == ActionType::Dismissed)
        open_.reset();
    return {true, std::nullopt, std::nullopt};
}

bool EditorMenuBar::Contains(const Visual2DNode &node) const noexcept
{
    return editor_nodes::IsWithin(node, bar_.Get());
}

void EditorMenuBar::Shutdown() noexcept
{
    Close();
    if (bar_ != nullptr)
        bar_->SetVisible(false);
    canvas_.Reset();
    texts_.Reset();
    bar_.Reset();
    file_.Reset();
    edit_.Reset();
    view_.Reset();
    tabs_.Reset();
    title_.Reset();
    artist_.Reset();
    pattern_.Reset();
    dirtyDot_.Reset();
    modeBadge_.Reset();
    modeLabel_.Reset();
    newBadge_.Reset();
    newLabel_.Reset();
}
