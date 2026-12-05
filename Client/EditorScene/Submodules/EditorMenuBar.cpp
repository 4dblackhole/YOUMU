#include "EditorMenuBar.h"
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
    namespace theme = ui_colors::theme;
    using ui_colors::White;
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
    constexpr float TitleSize = 15, NameSize = 14, BadgeTextSize = 12, LineShare = 1.36F;
    constexpr std::uint16_t TitleWeight = 800, NameWeight = 600, BadgeWeight = 800;
    constexpr Color ArtistColour{1, 1, 1, .72F}, BadgeFill{1, 1, 1, .12F};
    constexpr std::int32_t BarZ = 100;
    constexpr float DotRadius = 4;

    [[nodiscard]] std::span<const MenuItem> Items(const EditorMenu menu) noexcept
    {
        return menu == EditorMenu::Edit ? std::span<const MenuItem>{EditItems} : std::span<const MenuItem>{FileItems};
    }

    void SetText(const UiFonts &fonts, Visual2DNode &node, std::wstring value, const float size,
                 const std::uint16_t weight, const Color color, const bool number = false)
    {
        auto &label = *node.GetComponent<TextVisualComponent>();
        if (number)
        {
            auto face = fonts.Number(weight);
            label.SetFont(std::move(face.font));
            label.SetFontWeight(face.weight);
        }
        else
        {
            label.SetFont(fonts.Text(value));
            label.SetFontWeight(weight);
        }
        label.SetFontSize(size);
        label.SetTextColor(color);
        if (label.Text() != value)
            label.SetText(std::move(value));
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
    Tint(*bar_, theme::BrandDeep);
    const auto &look = theme_.Editor().menuButton;
    file_ = &ui_kit::Button(look, *bar_, {0, 0, FileWidth, Height}, L"File", "Editor.Menu.File");
    edit_ = &ui_kit::Button(look, *bar_, {FileWidth, 0, EditWidth, Height}, L"Edit", "Editor.Menu.Edit");
    title_ = &CreateLabel(*bar_, {}, L"", "Editor.Document.Title");
    artist_ = &CreateLabel(*bar_, {}, L"", "Editor.Document.Artist");
    pattern_ = &CreateLabel(*bar_, {}, L"", "Editor.Document.Pattern");
    dirtyDot_ = &CreatePanel(*bar_, {}, "Editor.Document.Unsaved");
    Tint(*dirtyDot_, theme::Sun);
    dirtyDot_->GetComponent<SpriteVisualComponent>()->SetCornerRadius(DotRadius);
    newBadge_ = &CreatePanel(*bar_, {}, "Editor.Document.New");
    Tint(*newBadge_, theme::Sun);
    newLabel_ = &CreateLabel(*newBadge_, {}, L"", "Editor.Document.NewLabel");
    newLabel_->GetComponent<TextVisualComponent>()->SetHorizontalAlignment(TextAlignment::Center);
    modeBadge_ = &CreatePanel(*bar_, {}, "Editor.Document.Mode");
    Tint(*modeBadge_, BadgeFill);
    modeLabel_ = &CreateLabel(*modeBadge_, {}, L"", "Editor.Document.ModeLabel");
    modeLabel_->GetComponent<TextVisualComponent>()->SetHorizontalAlignment(TextAlignment::Center);
    Resize(width_, scale_);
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
    // Title · artist [difficulty] and the unsaved dot read left to right after the menus.
    const float right = width_ - EdgeGap - BadgeWidth - EdgeGap;
    float x = DocumentLeft;
    const auto place = [&](Visual2DNode &node, const std::wstring &text, const float size) {
        const float line = size * LineShare;
        const float w = std::min(EstimateTextWidth(text, size) + 4, std::max(0.0F, right - x));
        node.SetBounds({x, (Height - line) * .5F, w, line});
        x += w + DocumentGap;
    };
    place(*title_, document_.title, TitleSize);
    place(*artist_, document_.artist.empty() ? std::wstring{} : L"· " + document_.artist, NameSize);
    place(*pattern_, document_.pattern.empty() ? std::wstring{} : L"[" + document_.pattern + L"]", NameSize);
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
    Caption(*file_, std::wstring(texts_->Get("Editor.fileMenu")));
    Caption(*edit_, std::wstring(texts_->Get("Editor.editMenu")));
    SetText(fonts, *title_, document_.title, TitleSize, TitleWeight, White);
    SetText(fonts, *artist_, document_.artist.empty() ? std::wstring{} : L"· " + document_.artist, NameSize, NameWeight,
            ArtistColour);
    SetText(fonts, *pattern_, document_.pattern.empty() ? std::wstring{} : L"[" + document_.pattern + L"]", NameSize,
            TitleWeight, theme::Sun);
    SetText(fonts, *modeLabel_, document_.mode, BadgeTextSize, BadgeWeight, White, true);
    SetText(fonts, *newLabel_, std::wstring(texts_->Get("Editor.newBadge")), BadgeTextSize, BadgeWeight,
            theme::BrandDeep, true);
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
    for (const Visual2DNode *at = &node; at != nullptr; at = at->Parent())
    {
        if (at == bar_)
            return true;
    }
    return false;
}

void EditorMenuBar::Shutdown() noexcept
{
    Close();
    if (bar_ != nullptr)
        bar_->SetVisible(false);
    canvas_ = nullptr;
    texts_ = nullptr;
    bar_ = file_ = edit_ = nullptr;
    title_ = artist_ = pattern_ = dirtyDot_ = modeBadge_ = modeLabel_ = newBadge_ = newLabel_ = nullptr;
}
