#pragma once
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include "Texts/TextCatalog.h"
#include <cstdint>
#include <optional>
#include <string>

enum class EditorMenuAction
{
    Save, OpenYmmFolder, OpenYmpFolder, OpenYmeFolder,
    Undo, Redo, Copy, Paste, PasteWithBlanks, FindReplace
};

enum class EditorMenu : std::uint8_t
{
    File,
    Edit
};

// The menu action a Ctrl shortcut pressed in this Update names. While a text field holds the keys (typing), only
// Ctrl+S (Save) is the editor's: the field edits with Ctrl+A/C/V/X itself, and Ctrl+Z/Y and Ctrl+F would act on
// the chart behind it.
[[nodiscard]] std::optional<EditorMenuAction> EditorShortcut(const PhantomCore::InputState &input, bool typing);

// The document the menu bar names: representative title, artist and [difficulty].
struct EditorMenuDocument
{
    std::wstring title, artist, pattern, mode;
    // False for a new difficulty that Create has not written yet.
    bool created{true};
    [[nodiscard]] friend bool operator==(const EditorMenuDocument &, const EditorMenuDocument &) = default;
};

// The navy menu bar: File and Edit (engine buttons that open engine popup menus in the Canvas's overlays, each item
// with its key at the right end) and the document's names, mode and unsaved dot. It only names the chosen action; the
// editor runs it.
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
    // Opens menu under its button, or closes it when it is the open one; another open menu closes. From the keyboard
    // the first item is pointed at, so Enter runs it.
    void Toggle(EditorMenu menu, bool keyboard);
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept;
    // Under a dialog the bar is dimmed and takes no press (its menus close).
    void SetCovered(bool covered);
    // The theme's looks again (the skin changed).
    void Restyle();
    // The open menu's list (its rows, for a test that presses them); null while none is open.
    [[nodiscard]] PhantomCore::Visual2DNode *OpenList() noexcept;
    // An action of the bar's nodes: a click on File or Edit opens its menu, a menu's choice names its action.
    struct Answer
    {
        bool handled{};
        std::optional<EditorMenuAction> action;
    };
    [[nodiscard]] Answer Handle(const PhantomCore::Action &action);
    // Whether node is the bar or one of its parts (its controls take the pointer from the editor below).
    [[nodiscard]] bool Contains(const PhantomCore::Visual2DNode &node) const noexcept;
    void Shutdown() noexcept;

  private:
    void LayoutDocument();
    [[nodiscard]] PhantomCore::Visual2DNode &ButtonOf(EditorMenu menu) const noexcept;

    const UiTheme &theme_;
    // Between Initialize and Shutdown: the editor's Canvas and frame node, and the game's texts, which outlive every
    // scene. Shutdown clears every node pointer before the view resets the Canvas.
    PhantomCore::Visual2DCanvas *canvas_{};
    TextCatalog *texts_{};
    // Nodes created under the frame node, owned by the Canvas.
    PhantomCore::Visual2DNode *bar_{}, *file_{}, *edit_{}, *cover_{};
    PhantomCore::Visual2DNode *title_{}, *artist_{}, *pattern_{}, *dirtyDot_{}, *modeBadge_{}, *modeLabel_{};
    PhantomCore::Visual2DNode *newBadge_{}, *newLabel_{};
    EditorMenuDocument document_;
    float width_{1280}, scale_{1};
    // The open menu and its overlay.
    std::optional<EditorMenu> open_;
    PhantomCore::OverlayId overlay_{};
};
