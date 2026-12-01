#pragma once
#include "EditorAction.h"
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

// Inline single-line editors for the chart editor's fields. The view declares each
// visible field while it builds; one native Windows editor per field is placed over
// it, and fields not declared in a build are hidden. Enter or leaving a field
// commits its text; Escape restores the document's value. Without a window
// (offscreen tests) no editor exists and fields are drawn only.
class EditorTextFields final
{
  public:
    // A field keeps its callbacks until the next build declares it again, so they run in a later Update, which
    // lends them the view's context. What they capture must outlive that: the workspace's forms, the mode, the
    // texts; never the view or its tabs (EditorActionContext).
    // A commit returns why it rejects the text (a typo, a value out of range), or nothing when it takes it.
    using Commit = EditorFieldCommit;
    using Typing = EditorFieldTyping;
    // fonts: the game client's (through the editor view) or a test's; number fields register its number face.
    explicit EditorTextFields(const UiFonts &fonts) noexcept : fonts_(fonts) {}
    EditorTextFields(const EditorTextFields &) = delete;
    EditorTextFields &operator=(const EditorTextFields &) = delete;
    void Initialize(PhantomCore::IWindowControl *window) noexcept { window_ = window; }
    void Begin() noexcept;
    // `screen` is in window pixels; `text` is the document's current value. `typing`, when given,
    // receives the text after every change, before the commit.
    void Declare(std::string_view key, PhantomCore::TextInputBounds screen, std::uint32_t fontPixels,
                 const std::wstring &text, Commit commit, bool number, Typing typing = {});
    void End() noexcept;
    // Polls the editors; a rejected commit leaves the field's text for correction.
    // Returns the error of a rejected commit, if any.
    [[nodiscard]] std::optional<std::string> Update(const EditorActionContext &context);
    [[nodiscard]] bool Editing() const noexcept;
    // A click outside every field ends editing. The typed text is committed first, so the click
    // acts on the committed value; returns the error of a rejected commit, if any.
    [[nodiscard]] std::optional<std::string> BlurAll(const EditorActionContext &context);
    void Shutdown() noexcept;
    [[nodiscard]] bool Available() const noexcept { return window_ != nullptr; }

  private:
    struct Field
    {
        std::unique_ptr<PhantomCore::ITextInput> input;
        std::wstring shown, typed;
        Commit commit;
        Typing typing;
        bool declared{}, focused{}, edited{};
    };
    static std::optional<std::string> CommitField(Field &, const EditorActionContext &);
    const UiFonts &fonts_;
    // The engine's window, which outlives the scene; Shutdown clears it with the fields.
    PhantomCore::IWindowControl *window_{};
    std::map<std::string, Field, std::less<>> fields_;
};
