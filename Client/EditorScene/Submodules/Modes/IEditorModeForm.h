#pragma once
#include "EditorScene/Submodules/EditorMessage.h"
#include "PhantomCore.h"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

struct EditorModeAreas;

// A control a form declared: its place and the form's generation. An id from before a Reset names nothing, even
// when a new control stands at its place.
struct EditorFormId
{
    std::size_t index{};
    std::uint64_t generation{};
    [[nodiscard]] friend bool operator==(const EditorFormId &, const EditorFormId &) = default;
};

// How a form's label reads; what it leaves out is the editor theme's label look (its size, colour and weight).
struct EditorFormText
{
    std::optional<float> size;
    std::optional<PhantomCore::Color> color;
    std::optional<std::uint16_t> weight;
    PhantomCore::TextAlignment alignment{PhantomCore::TextAlignment::Leading};
    bool number{};
};

// The controls a mode lists for its forms (Metadata, the note panel). The mode says what and where; the editor
// makes engine controls of its look and keeps the field rules (enter or leave to commit, a refusal keeps the text,
// Escape restores, a field typed in keeps its text while the document's value changes). Rectangles are frame
// coordinates. Callbacks may capture the mode, the form, the context and the TextCatalog it was lent, which all stay
// while the form's controls do; never a value local to the call.
class IEditorModeForm
{
  public:
    using Id = EditorFormId;
    // Why the typed text (UTF-8) is refused, or nothing when it is taken.
    using Commit = std::function<std::optional<EditorMessage>(const std::string &)>;
    using Click = std::function<void()>;
    // The text a field has next when ↑ (by 1) or ↓ (by -1) is pressed in it, from the text as it stands.
    using Step = std::function<std::string(const std::string &typed, int by)>;

    virtual ~IEditorModeForm() = default;
    // The places of the editor's frame the mode lays its form out in.
    [[nodiscard]] virtual EditorModeAreas Areas() const = 0;
    // Whether id names a control of this form now (a form made again, or reset, holds none of the old ids).
    [[nodiscard]] virtual bool Holds(Id id) const = 0;
    virtual Id Label(PhantomCore::Rect rect, std::wstring text, const EditorFormText &look) = 0;
    // A single-line field with its caption above it (none when empty).
    virtual Id Field(PhantomCore::Rect rect, std::wstring caption, bool number, Commit commit) = 0;
    // A value that is only read, in a field's place (its caption above it); a long one ends in an ellipsis.
    virtual Id Value(PhantomCore::Rect rect, std::wstring caption, const std::wstring &text) = 0;
    // Runs click when released over it.
    virtual Id Button(PhantomCore::Rect rect, std::wstring text, Click click) = 0;
    // The Inspector's small button; primary: the panel's main action.
    virtual Id PanelButton(PhantomCore::Rect rect, std::wstring text, bool primary, Click click) = 0;
    virtual Id Switch(PhantomCore::Rect row, std::wstring caption, std::function<void(bool on)> toggle) = 0;
    virtual Id Choice(PhantomCore::Rect row, std::vector<std::wstring> options, std::function<void(std::size_t)> choose) = 0;

    // A label's or button's text, or a field's value (shown unless the field is being typed in).
    virtual void SetText(Id id, const std::wstring &text) = 0;
    virtual void SetChosen(Id id, std::size_t index) = 0;
    virtual void SetOn(Id id, bool on) = 0;
    // A panel button that stands for a state (Auto): lit while it holds.
    virtual void SetLit(Id id, bool lit) = 0;
    // What an empty field shows, pale, while it is not typed in.
    virtual void SetPlaceholder(Id id, const std::wstring &text) = 0;
    virtual void SetStep(Id id, Step step) = 0;
    // A field's text as it stands now (UTF-8), committed or not.
    [[nodiscard]] virtual std::string Typed(Id id) const = 0;
    // Runs after the user changed a field's text (typing, a step, Escape), before anything is committed.
    virtual void OnTyped(Click typed) = 0;
    // Runs when Enter ended the typing in a field, after its commit took the text.
    virtual void OnSubmitted(Click submitted) = 0;
    virtual void SetVisible(Id id, bool visible) = 0;
    virtual void SetEnabled(Id id, bool enabled) = 0;
    virtual void Place(Id id, PhantomCore::Rect rect) = 0;
    // Removes every control: the mode declares its form again when its rows changed.
    virtual void Reset() = 0;

  public:
    // Lends this object to PhantomCore::Borrowed; no Borrowed may still point at it when it goes.
    [[nodiscard]] const PhantomCore::BorrowAnchor &Borrows() const noexcept { return borrows_; }

  private:
    // The anchor, in the interface so every implementation lends itself. It is checked after the implementation's
    // members are gone.
    [[msvc::no_unique_address]] PhantomCore::BorrowAnchor borrows_;
};
