#pragma once
#include "EditorLayout.h"
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "Texts/TextCatalog.h"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

enum class EditorMenuAction
{
    Save, Reload, OpenYmmFolder, OpenYmpFolder, OpenYmeFolder,
    Undo, Redo, Copy, Paste, PasteWithBlanks, FindReplace,
    ResetLayout
};

enum class EditorMenu : std::uint8_t
{
    File,
    Edit,
    View
};

// The menu action a Ctrl shortcut pressed in this Update names. While a text field holds the keys (typing), only
// Ctrl+S (Save) is the editor's: the field edits with Ctrl+A/C/V/X itself, and Ctrl+Z/Y, Ctrl+F and Ctrl+L would act
// on the chart behind it.
[[nodiscard]] std::optional<EditorMenuAction> EditorShortcut(const PhantomCore::InputState &input, bool typing);

// The document the menu bar names: representative title, artist and [difficulty].
struct EditorMenuDocument
{
    std::wstring title, artist, pattern, mode;
    // False for a new difficulty that Create has not written yet.
    bool created{true};
    [[nodiscard]] friend bool operator==(const EditorMenuDocument &, const EditorMenuDocument &) = default;
};

// The navy bar at the top: File, Edit and View (engine buttons that open engine popup menus in the Canvas's overlays,
// each item with its key at the right end), the editor's tabs, and the document's names, mode and unsaved dot. It only
// names the chosen action or tab; the editor runs it.
class EditorMenuBar final
{
  public:
    static constexpr float Height = 36.0F;
    // theme: the game client's (through the editor view) or a test's; it outlives the bar.
    explicit EditorMenuBar(const UiTheme &theme) noexcept : theme_(theme) {}
    EditorMenuBar(const EditorMenuBar &) = delete;
    EditorMenuBar &operator=(const EditorMenuBar &) = delete;
    // The bar spans the top of the editor frame under parent (the frame's centred node) of canvas; both and texts
    // outlive the bar until Shutdown.
    void Initialize(PhantomCore::Visual2DCanvas &canvas, PhantomCore::Visual2DNode &parent, TextCatalog &texts);
    // The frame's width and scale (a menu opens at the frame's scale).
    void Resize(float frameWidth, float scale);
    // The document, the unsaved dot and the captions in the current language.
    void Show(const EditorMenuDocument &document, bool dirty);
    // The editor's tabs (each as wide as it says, off ones locked) and the chosen one; the document's names follow.
    void ShowTabs(std::vector<PhantomCore::Tab> tabs, std::size_t chosen);
    // Opens menu under its button, or closes it when it is the open one; another open menu closes. From the keyboard
    // the first item is pointed at, so Enter runs it.
    void Toggle(EditorMenu menu, bool keyboard);
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept;
    // The theme's looks again (the skin changed).
    void Restyle();
    // The open menu's list (its rows, for a test that presses them); null while none is open.
    [[nodiscard]] PhantomCore::Visual2DNode *OpenList() noexcept;
    // The tabs' node, for a test that reads and presses them; null outside Initialize and Shutdown.
    [[nodiscard]] PhantomCore::Visual2DNode *Tabs() const noexcept { return tabs_.Get(); }
    // An action of the bar's nodes: a click on File, Edit or View opens its menu, a menu's choice names its action, a
    // press on another tab its index.
    struct Answer
    {
        bool handled{};
        std::optional<EditorMenuAction> action;
        std::optional<std::size_t> tab;
    };
    [[nodiscard]] Answer Handle(const PhantomCore::Action &action);
    // Whether node is the bar or one of its parts (its controls take the pointer from the editor below).
    [[nodiscard]] bool Contains(const PhantomCore::Visual2DNode &node) const noexcept;
    void Shutdown() noexcept;

  private:
    void LayoutDocument();
    [[nodiscard]] Answer HandleMenu(EditorMenu menu, const PhantomCore::Action &action);
    [[nodiscard]] PhantomCore::Visual2DNode &ButtonOf(EditorMenu menu) const noexcept;

    PhantomCore::Borrowed<const UiTheme> theme_;
    // Between Initialize and Shutdown: the editor's Canvas and frame node, and the game's texts, which outlive every
    // scene. Shutdown clears every node pointer before the view resets the Canvas.
    PhantomCore::Borrowed<PhantomCore::Visual2DCanvas> canvas_;
    PhantomCore::Borrowed<TextCatalog> texts_;
    // Nodes created under the frame node, owned by the Canvas.
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> bar_, file_, edit_, view_, tabs_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> title_, artist_, pattern_, dirtyDot_, modeBadge_, modeLabel_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> newBadge_, newLabel_;
    EditorMenuDocument document_;
    float width_{editor_layout::BaseWidth}, scale_{1};
    // The tabs' right end; the document's names start after it.
    float tabsRight_{};
    // The open menu and its overlay.
    std::optional<EditorMenu> open_;
    PhantomCore::OverlayId overlay_{};
};
