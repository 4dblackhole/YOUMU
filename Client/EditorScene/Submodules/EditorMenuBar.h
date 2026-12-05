#pragma once
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include "Texts/TextCatalog.h"
#include <array>
#include <cstdint>
#include <optional>

enum class EditorMenuAction
{
    Save, OpenYmmFolder, OpenYmpFolder, OpenYmeFolder,
    Undo, Redo, Copy, Paste, PasteWithBlanks, FindReplace
};

struct EditorMenuInput
{
    std::optional<PhantomCore::Point> pointer;
    bool leftPressed{}, rightPressed{};
    bool toggle{}, toggleEdit{}, accept{}, dismiss{};
    int selectStep{}, switchStep{};
    std::optional<EditorMenuAction> shortcutAction;
};

// The menu action a Ctrl shortcut pressed in this Update names. While a text field holds the keys (typing), only
// Ctrl+S (Save) is the editor's: the field edits with Ctrl+A/C/V/X itself, and Ctrl+Z/Y and Ctrl+F would act on
// the chart behind it.
[[nodiscard]] std::optional<EditorMenuAction> EditorShortcut(const PhantomCore::InputState &input, bool typing);

struct EditorMenuInputResult
{
    std::optional<EditorMenuAction> action;
    bool consumeKeyboard{}, consumePointer{};
};

// The document the menu bar names: representative title, artist and [difficulty].
struct EditorMenuDocument
{
    std::wstring title, artist, pattern, mode;
    // False for a new difficulty that Create has not written yet.
    bool created{true};
};

// Owns the navy menu bar, its menus and Canvas observers; the editor executes returned actions.
class EditorMenuBar final
{
  public:
    static constexpr float Height = 36.0F;
    // fonts: the game client's (through the editor view) or a test's; it outlives the bar.
    explicit EditorMenuBar(const UiFonts &fonts) noexcept : fonts_(fonts) {}
    EditorMenuBar(const EditorMenuBar &) = delete;
    EditorMenuBar &operator=(const EditorMenuBar &) = delete;
    // The bar spans the top of the editor frame under `parent` (the frame's centred node).
    void Initialize(PhantomCore::Visual2DNode &parent, TextCatalog &);
    void Resize(float frameWidth);
    void SetDocument(EditorMenuDocument);
    void Refresh(bool dirty);
    EditorMenuInputResult Update(const EditorMenuInput &, bool dirty);
    void Shutdown() noexcept;

  private:
    enum class Menu { None, File, Edit };
    struct Row
    {
        PhantomCore::Visual2DNode *node{}, *caption{}, *shortcut{};
    };
    bool UpdateKeyboard(const EditorMenuInput &, EditorMenuInputResult &);
    void UpdatePointer(const EditorMenuInput &, EditorMenuInputResult &);
    void SetOpen(Menu, bool keyboardSelection);
    void RefreshHighlight();
    void LayoutDocument();

    const UiFonts &fonts_;
    // Between Initialize and Shutdown: the editor node of EditorView's canvas, and the game's texts, which
    // outlive every scene. Shutdown clears every node pointer before the view resets the canvas.
    PhantomCore::Visual2DNode *parent_{};
    TextCatalog *texts_{};
    // Nodes created under parent_, owned by the canvas.
    PhantomCore::Visual2DNode *bar_{}, *file_{}, *edit_{}, *popup_{};
    PhantomCore::Visual2DNode *title_{}, *artist_{}, *pattern_{}, *dirtyDot_{}, *modeBadge_{}, *modeLabel_{};
    PhantomCore::Visual2DNode *newBadge_{}, *newLabel_{};
    // One row node per item of the longer menu (Edit).
    static constexpr std::size_t MaximumItems = 6;
    std::array<Row, MaximumItems> rows_{};
    EditorMenuDocument document_;
    float width_{1280};
    Menu open_{Menu::None};
    // The row keyboard selection and the pointer mark in the open menu; none while nothing is marked.
    std::optional<std::size_t> selected_, hovered_;
    bool hoverFile_{}, hoverEdit_{}, labelsInitialized_{}, dirty_{};
    std::uint64_t textRevision_{};
};
