#pragma once
#include "EditorAction.h"
#include "EditorFieldEdit.h"
#include "Modes/IEditorModeForm.h"
#include "PhantomCore.h"
#include "Presentation/UiTheme.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// A group of engine controls the editor declares (a panel's form, a mode's metadata, a dialog's body): it makes them
// (UiKit), knows which node runs which command, and keeps the field rules (EditorFieldEdit). Rectangles are in the
// parent's own area from its top-left, the editor's layout direction. The Canvas owns the nodes; the form borrows
// them, and a command captures values or the workspace's drafts and reaches the rest through the context it is lent
// when it runs (EditorAction.h).
class EditorForm final
{
  public:
    // A control of the form (EditorFormId: an id from before a Reset names nothing).
    using Id = EditorFormId;
    using Toggle = std::function<void(const EditorActionContext &, bool on)>;
    using Choose = std::function<void(const EditorActionContext &, std::size_t index)>;
    using Step = IEditorModeForm::Step;
    // What an action of the form meant: whether it was one of its nodes', and why a field's commit refused its text.
    struct Answer
    {
        bool handled{};
        std::optional<EditorMessage> refused;
    };

    // theme: the game client's or a test's. parent: a node of the editor's Canvas, which outlives the form's use of it
    // (Reset before the Canvas goes).
    EditorForm(const UiTheme &theme, PhantomCore::Visual2DNode &parent) noexcept : theme_(theme), parent_(parent) {}
    EditorForm(const EditorForm &) = delete;
    EditorForm &operator=(const EditorForm &) = delete;

    Id Label(PhantomCore::Rect rect, std::wstring text, const PhantomCore::ControlTextStyle &look,
             PhantomCore::TextAlignment alignment = PhantomCore::TextAlignment::Leading);
    // A text field in its white box over an underline, with its caption above it (none when empty); commit decides
    // whether to take what is typed. rect is the box; the text sits inset in it.
    Id Field(PhantomCore::Rect rect, std::wstring caption, bool number, EditorFieldCommit commit);
    // A value that is only read, in a field's place: its caption, the box without an underline and the text, which ends
    // in an ellipsis where it does not fit (SetText gives a new one).
    Id Value(PhantomCore::Rect rect, std::wstring caption, const std::wstring &text);
    // Runs action when it is released over it.
    Id Button(PhantomCore::Rect rect, std::wstring text, const PhantomCore::ButtonStyle &look, EditorAction action);
    // A switch over the whole row: its caption, then the track at the right end. A press anywhere on the row turns it.
    Id Switch(PhantomCore::Rect row, std::wstring caption, Toggle toggle);
    // The same in a look of its own.
    Id Switch(PhantomCore::Rect row, std::wstring caption, const PhantomCore::SwitchStyle &look, Toggle toggle);
    // One of options (a segmented row of equal tabs).
    Id Choice(PhantomCore::Rect row, std::vector<std::wstring> options, const PhantomCore::TabStyle &look, Choose choose);
    // One of tabs, each as wide as it says, gap apart from the row's left end (SetTabs gives new captions).
    Id Tabs(PhantomCore::Rect row, std::vector<PhantomCore::Tab> tabs, const PhantomCore::TabStyle &look, float gap,
            Choose choose);
    // A plain filled rect (a mark, a rule); it takes no press.
    Id Box(PhantomCore::Rect rect, PhantomCore::Color color);

    // A label's text (in the faces it was declared with), a button's or a switch's caption, or a field's value: the
    // document's, which the field shows unless it is being typed in. A choice keeps its options.
    void SetText(Id id, const std::wstring &text);
    void SetChosen(Id id, std::size_t index);
    void SetTabs(Id id, std::vector<PhantomCore::Tab> tabs);
    void SetOn(Id id, bool on);
    // A field hidden while typed in is left: what was typed commits at the next Update.
    void SetVisible(Id id, bool visible);
    void SetEnabled(Id id, bool enabled);
    // What an empty field shows while it is not typed in, and what ↑ and ↓ make of its text (StepTyped).
    void SetPlaceholder(Id id, const std::wstring &text);
    void SetStep(Id id, Step step);
    // A field's text as it stands, committed or not; empty for another control.
    [[nodiscard]] std::wstring Typed(Id id) const;
    // Until the next Reset: typed runs after the user changed a field's text (typing, a step, Escape), submitted when
    // Enter ended the typing in a field and its commit took the text.
    void OnTyped(EditorAction typed) { typed_ = std::move(typed); }
    void OnSubmitted(EditorAction submitted) { submitted_ = std::move(submitted); }
    // ↑ (by 1) or ↓ (by -1) in the field being typed in; nothing when that field has no step.
    void StepTyped(int by);
    // A button's look (play and pause, a value that marks a change).
    void SetLook(Id id, const PhantomCore::ButtonStyle &look);
    void Place(Id id, PhantomCore::Rect rect);
    // Removes every control (a section whose rows changed is declared again). A field removed while typed in is left
    // like a hidden one: its text commits at the next Update.
    void Reset();

    // An action of one of the form's nodes runs its command: a click, a switch, a choice, Enter in a field (its
    // commit) or Escape (its value back). A command may declare the form again.
    [[nodiscard]] Answer Handle(const PhantomCore::Action &action, const EditorActionContext &context);
    // Commits what was typed in removed fields, then reads the fields after the keys of this Update: a field the focus
    // left commits. Returns why a commit refused.
    [[nodiscard]] std::optional<EditorMessage> Update(const EditorActionContext &context);
    // Whether a field of the form is being typed in.
    [[nodiscard]] bool Editing() const;
    [[nodiscard]] std::size_t Count() const noexcept { return items_.size(); }
    // The node of a control (a test reads and presses it); null for an id from before a Reset.
    [[nodiscard]] PhantomCore::Visual2DNode *Node(Id id) const noexcept;

  private:
    struct FieldCommand
    {
        EditorFieldCommit commit;
        EditorFieldEdit edit;
        Step step;
    };
    using Command = std::variant<std::monostate, FieldCommand, EditorAction, Toggle, Choose>;
    struct Item
    {
        // Under parent_ (a field under its box), owned by the Canvas; the form removes them (Reset), as
        // EditorTextFields does its fields.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> node;
        // A field's caption above it.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> caption;
        // A field's box (the field and the underline are inside it): what places and hides the field.
        PhantomCore::Borrowed<PhantomCore::Visual2DNode> frame;
        Command command;
        // A label's faces: its look's, or none for the theme's choice by text.
        PhantomCore::TextFontSet fonts;
        // A value's text is shortened to the label's width.
        bool shortened{};
    };
    // What was typed in a field removed while typed in, committed at the next Update.
    struct Pending
    {
        std::string typed;
        EditorFieldCommit commit;
    };

    [[nodiscard]] Item *Find(Id id) noexcept;
    [[nodiscard]] const Item *Find(Id id) const noexcept;
    // rect from the parent's top-left to the parent's own (Y-up) coordinates.
    [[nodiscard]] PhantomCore::Rect Local(PhantomCore::Rect rect) const noexcept;
    Id Add(PhantomCore::Visual2DNode &node, Command command, PhantomCore::Visual2DNode *caption = nullptr);
    [[nodiscard]] PhantomCore::Visual2DNode &Caption(PhantomCore::Rect rect, std::wstring text);
    // A field's box at rect, with its underline and its text inset.
    void PlaceField(const Item &item, PhantomCore::Rect rect);
    // Each kind of control shows a text (SetText) and runs its command for one of its actions (Handle) its own way: a new
    // kind adds its overloads.
    void Show(const Item &item, std::monostate, const std::wstring &text) const;
    void Show(const Item &item, FieldCommand &field, const std::wstring &text) const;
    void Show(const Item &item, const EditorAction &, const std::wstring &text) const;
    void Show(const Item &item, const Toggle &, const std::wstring &text) const;
    void Show(const Item &item, const Choose &, const std::wstring &text) const;
    [[nodiscard]] Answer Run(std::size_t index, std::monostate, const PhantomCore::Action &action,
                             const EditorActionContext &context);
    [[nodiscard]] Answer Run(std::size_t index, FieldCommand &field, const PhantomCore::Action &action,
                             const EditorActionContext &context);
    [[nodiscard]] Answer Run(std::size_t index, const EditorAction &click, const PhantomCore::Action &action,
                             const EditorActionContext &context);
    [[nodiscard]] Answer Run(std::size_t index, const Toggle &toggle, const PhantomCore::Action &action,
                             const EditorActionContext &context);
    [[nodiscard]] Answer Run(std::size_t index, const Choose &choose, const PhantomCore::Action &action,
                             const EditorActionContext &context);
    [[nodiscard]] PhantomCore::TextFont LabelFont(const PhantomCore::TextFontSet &fonts, std::wstring_view text) const;
    static void Notify(const EditorAction &listener, const EditorActionContext &context);
    // Commits a field's typed text; the commit may declare the form again, so the field is found again by id after it.
    [[nodiscard]] std::optional<EditorMessage> CommitField(Id id, const EditorActionContext &context);

    PhantomCore::Borrowed<const UiTheme> theme_;
    PhantomCore::Borrowed<PhantomCore::Visual2DNode> parent_; // Owned by the Canvas (see the constructor).
    std::vector<Item> items_;
    std::vector<Pending> pending_;
    EditorAction typed_, submitted_;
    std::uint64_t generation_{};

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor: last member, so it is checked first when this object goes.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};
