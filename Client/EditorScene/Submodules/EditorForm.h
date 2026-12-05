#pragma once
#include "EditorAction.h"
#include "EditorFieldEdit.h"
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// A group of engine controls the editor declares (a panel's form, a mode's metadata, a dialog's body): it makes them
// (UiKit), knows which node runs which command, and keeps the field rules (EditorFieldEdit). Rectangles are in the
// parent's own area from its top-left, the editor's layout direction. The Canvas owns the nodes; the form keeps their
// ids, and a command captures values or the workspace's drafts and reaches the rest through the context it is lent
// when it runs (EditorAction.h).
class EditorForm final
{
  public:
    using Id = std::size_t;
    using Toggle = std::function<void(const EditorActionContext &, bool on)>;
    using Choose = std::function<void(const EditorActionContext &, std::size_t index)>;
    // What an action of the form meant: whether it was one of its nodes', and why a field's commit refused its text.
    struct Answer
    {
        bool handled{};
        std::optional<std::string> refused;
    };

    // theme: the game client's or a test's. parent: a node of the editor's Canvas, which outlives the form's use of it
    // (Reset before the Canvas goes).
    EditorForm(const UiTheme &theme, PhantomCore::Visual2DNode &parent) noexcept : theme_(theme), parent_(parent) {}
    EditorForm(const EditorForm &) = delete;
    EditorForm &operator=(const EditorForm &) = delete;

    Id Label(PhantomCore::Rect rect, std::wstring text, const PhantomCore::ControlTextStyle &look,
             PhantomCore::TextAlignment alignment = PhantomCore::TextAlignment::Leading);
    // A text field with its caption above it (none when empty); commit decides whether to take what is typed.
    Id Field(PhantomCore::Rect rect, std::wstring caption, bool number, EditorFieldCommit commit);
    // Runs action when it is released over it.
    Id Button(PhantomCore::Rect rect, std::wstring text, const PhantomCore::ButtonStyle &look, EditorAction action);
    // A switch at the row's right end and its caption before it.
    Id Switch(PhantomCore::Rect row, std::wstring caption, Toggle toggle);
    // One of options (a segmented row of equal tabs).
    Id Choice(PhantomCore::Rect row, std::vector<std::wstring> options, const PhantomCore::TabStyle &look, Choose choose);

    // A label's or a button's text, or a field's value: the document's, which the field shows unless it is being
    // typed in.
    void SetText(Id id, const std::wstring &text);
    void SetChosen(Id id, std::size_t index);
    void SetOn(Id id, bool on);
    void SetVisible(Id id, bool visible);
    void SetEnabled(Id id, bool enabled);
    void Place(Id id, PhantomCore::Rect rect);
    // Removes every control (a section whose rows changed is declared again).
    void Reset() noexcept;

    // An action of one of the form's nodes runs its command: a click, a switch, a choice, Enter in a field (its
    // commit) or Escape (its value back).
    [[nodiscard]] Answer Handle(const PhantomCore::Action &action, const EditorActionContext &context);
    // Reads the fields after the keys of this Update; a field the focus left commits. Returns why a commit refused.
    [[nodiscard]] std::optional<std::string> Update(const EditorActionContext &context);
    // Whether a field of the form is being typed in.
    [[nodiscard]] bool Editing() const;
    [[nodiscard]] std::size_t Count() const noexcept { return items_.size(); }
    // The node of a control (a test reads and presses it).
    [[nodiscard]] PhantomCore::Visual2DNode *Node(Id id) const noexcept;

  private:
    struct FieldCommand
    {
        EditorFieldCommit commit;
        EditorFieldEdit edit;
    };
    using Command = std::variant<std::monostate, FieldCommand, EditorAction, Toggle, Choose>;
    struct Item
    {
        PhantomCore::NodeId node{};
        // A field's or a switch's caption beside it.
        std::optional<PhantomCore::NodeId> caption;
        Command command;
    };

    [[nodiscard]] PhantomCore::Visual2DNode *Child(std::optional<PhantomCore::NodeId> id) const noexcept;
    // rect from the parent's top-left to the parent's own (Y-up) coordinates.
    [[nodiscard]] PhantomCore::Rect Local(PhantomCore::Rect rect) const noexcept;
    Id Add(PhantomCore::Visual2DNode &node, Command command, PhantomCore::Visual2DNode *caption = nullptr);
    [[nodiscard]] PhantomCore::Visual2DNode &Caption(PhantomCore::Rect rect, std::wstring text);
    void PlaceItem(const Item &item, PhantomCore::Rect rect);

    const UiTheme &theme_;
    PhantomCore::Visual2DNode &parent_; // Owned by the Canvas (see the constructor).
    std::vector<Item> items_;
};
