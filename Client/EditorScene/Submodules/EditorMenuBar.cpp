#include "EditorMenuBar.h"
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
    return std::nullopt;
}

namespace
{
    struct MenuItem
    {
        EditorMenuAction action;
        std::string_view label;
        std::wstring_view shortcut;
    };
    constexpr std::array FileItems{
        MenuItem{EditorMenuAction::Save, "Editor.menuSave", L"Ctrl+S"},
        MenuItem{EditorMenuAction::OpenYmmFolder, "Editor.openYmmFolder", L""},
        MenuItem{EditorMenuAction::OpenYmpFolder, "Editor.openYmpFolder", L""},
        MenuItem{EditorMenuAction::OpenYmeFolder, "Editor.openYmeFolder", L""}};
    constexpr std::array EditItems{
        MenuItem{EditorMenuAction::Undo, "Editor.menuUndo", L"Ctrl+Z"},
        MenuItem{EditorMenuAction::Redo, "Editor.menuRedo", L"Ctrl+Y"},
        MenuItem{EditorMenuAction::Copy, "Editor.menuCopy", L"Ctrl+C"},
        MenuItem{EditorMenuAction::Paste, "Editor.menuPaste", L"Ctrl+V"},
        MenuItem{EditorMenuAction::PasteWithBlanks, "Editor.menuPasteWithBlanks", L"Ctrl+Shift+V"},
        MenuItem{EditorMenuAction::FindReplace, "Editor.menuFindReplace", L"Ctrl+F"}};
    // The bar's parts from its left end: File, Edit, then the document; the mode badge at the right end.
    constexpr float FileWidth = 56, EditWidth = 58, DocumentLeft = 130, DocumentGap = 8, EdgeGap = 16;
    constexpr float BadgeWidth = 93, BadgeHeight = 24, BadgeTop = 6, NewWidth = 40, NewHeight = 18, DotSize = 8;
    constexpr float LineShare = 1.36F;
    // The cover over the bar's controls stands above them.
    constexpr std::int32_t BarZ = 100, CoverZ = 10;
    constexpr float DotRadius = 4;

    [[nodiscard]] std::span<const MenuItem> Items(const EditorMenu menu) noexcept
    {
        return menu == EditorMenu::Edit ? std::span<const MenuItem>{EditItems} : std::span<const MenuItem>{FileItems};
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
    canvas_ = &canvas;
    texts_ = &texts;
    bar_ = &CreatePanel(parent, {}, "Editor.MenuBar");
    bar_->SetZIndex(BarZ);
    const auto &look = theme_.Editor().menuButton;
    file_ = &ui_kit::Button(look, *bar_, {0, 0, FileWidth, Height}, L"File", "Editor.Menu.File");
    edit_ = &ui_kit::Button(look, *bar_, {FileWidth, 0, EditWidth, Height}, L"Edit", "Editor.Menu.Edit");
    title_ = &CreateLabel(*bar_, {}, L"", "Editor.Document.Title");
    artist_ = &CreateLabel(*bar_, {}, L"", "Editor.Document.Artist");
    pattern_ = &CreateLabel(*bar_, {}, L"", "Editor.Document.Pattern");
    dirtyDot_ = &CreatePanel(*bar_, {}, "Editor.Document.Unsaved");
    dirtyDot_->GetComponent<SpriteVisualComponent>()->SetCornerRadius(DotRadius);
    newBadge_ = &CreatePanel(*bar_, {}, "Editor.Document.New");
    newLabel_ = &CreateLabel(*newBadge_, {}, L"", "Editor.Document.NewLabel");
    modeBadge_ = &CreatePanel(*bar_, {}, "Editor.Document.Mode");
    modeLabel_ = &CreateLabel(*modeBadge_, {}, L"", "Editor.Document.ModeLabel");
    // Under a dialog the cover dims the bar and takes its presses.
    cover_ = &CreatePanel(*bar_, {}, "Editor.MenuBar.Cover");
    cover_->AddComponent<RectangleCollider2DComponent>();
    cover_->AddComponent<PointerReceiverComponent>();
    cover_->SetZIndex(CoverZ);
    cover_->SetVisible(false);
    Restyle();
    Resize(width_, scale_);
}

void EditorMenuBar::Restyle()
{
    if (bar_ == nullptr)
        return;
    const auto &looks = theme_.Editor();
    Tint(*bar_, looks.menuBar);
    Tint(*dirtyDot_, looks.unsaved);
    Tint(*newBadge_, looks.newBadge);
    Tint(*modeBadge_, looks.modeBadge);
    Tint(*cover_, looks.cover);
    for (Visual2DNode *button : {file_, edit_})
        button->GetComponent<ButtonStyleComponent>()->SetStyle(looks.menuButton);
}

void EditorMenuBar::SetCovered(const bool covered)
{
    if (cover_ == nullptr)
        return;
    if (covered)
        Close();
    cover_->SetVisible(covered);
}

void EditorMenuBar::Resize(const float frameWidth, const float scale)
{
    width_ = frameWidth;
    scale_ = scale;
    if (bar_ == nullptr)
        return;
    bar_->SetBounds({-frameWidth * .5F, 360.0F - Height, frameWidth, Height});
    cover_->SetBounds({0, 0, frameWidth, Height});
    // A menu stays where it opened; the next one opens at the new size.
    Close();
    LayoutDocument();
}

void EditorMenuBar::LayoutDocument()
{
    using editor_ui::EstimateTextWidth;
    // Title · artist [difficulty] and the unsaved dot read left to right after the menus.
    const float right = width_ - EdgeGap - BadgeWidth - EdgeGap;
    float x = DocumentLeft;
    const auto place = [&](Visual2DNode &node, const std::wstring &text, const float size) {
        const float line = size * LineShare;
        const float w = std::min(EstimateTextWidth(text, size) + 4, std::max(0.0F, right - x));
        node.SetBounds({x, (Height - line) * .5F, w, line});
        x += w + DocumentGap;
    };
    const auto &looks = theme_.Editor();
    place(*title_, document_.title, looks.title.size);
    place(*artist_, document_.artist.empty() ? std::wstring{} : L"· " + document_.artist, looks.artist.size);
    place(*pattern_, document_.pattern.empty() ? std::wstring{} : L"[" + document_.pattern + L"]", looks.pattern.size);
    newBadge_->SetVisible(!document_.created);
    if (!document_.created)
    {
        newBadge_->SetBounds({x, (Height - NewHeight) * .5F, NewWidth, NewHeight});
        newLabel_->SetBounds({0, 1, NewWidth, NewHeight - 2});
        x += NewWidth + DocumentGap;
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
    const UiFonts &fonts = theme_.Fonts();
    const auto &looks = theme_.Editor();
    using editor_nodes::ShowText;
    Caption(*file_, std::wstring(texts_->Get("Editor.fileMenu")));
    Caption(*edit_, std::wstring(texts_->Get("Editor.editMenu")));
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

Visual2DNode &EditorMenuBar::ButtonOf(const EditorMenu menu) const noexcept
{
    return menu == EditorMenu::Edit ? *edit_ : *file_;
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
        items.push_back({std::wstring(texts_->Get(item.label)), false, std::wstring(item.shortcut)});
    PopupMenuStyle style = theme_.Editor().menu;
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
    for (const EditorMenu menu : {EditorMenu::File, EditorMenu::Edit})
    {
        if (action.source != ButtonOf(menu).Id())
            continue;
        if (action.Type() == ActionType::Clicked)
            Toggle(menu, false);
        const auto chosen = action.SelectedIndex();
        const auto items = Items(menu);
        if (chosen.has_value() && *chosen < items.size())
        {
            open_.reset();
            return {true, items[*chosen].action};
        }
        if (action.Type() == ActionType::Dismissed)
            open_.reset();
        return {true, std::nullopt};
    }
    return {};
}

bool EditorMenuBar::Contains(const Visual2DNode &node) const noexcept
{
    return editor_nodes::IsWithin(node, bar_);
}

void EditorMenuBar::Shutdown() noexcept
{
    Close();
    if (bar_ != nullptr)
        bar_->SetVisible(false);
    canvas_ = nullptr;
    texts_ = nullptr;
    bar_ = file_ = edit_ = cover_ = nullptr;
    title_ = artist_ = pattern_ = dirtyDot_ = modeBadge_ = modeLabel_ = newBadge_ = newLabel_ = nullptr;
}
