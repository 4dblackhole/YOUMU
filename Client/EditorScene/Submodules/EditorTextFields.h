#pragma once
#include "EditorAction.h"
#include "PhantomCore.h"
#include "Presentation/UiFonts.h"
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

// Inline single-line fields of the chart editor. The view declares each visible field while it builds; one engine
// text field per field key lives under the view's fields node and is reused, and fields not declared in a build are
// hidden. Enter or leaving a field commits its text; Escape restores the document's value. Without a text input
// host (offscreen tests) no field exists and the view draws values only.
class EditorTextFields final
{
  public:
    // A field keeps its callbacks until the next build declares it again, so they run in a later Update, which
    // lends them the view's context. What they capture must outlive that: the workspace's forms, the mode, the
    // texts; never the view or its tabs (EditorActionContext).
    // A commit returns why it rejects the text (a typo, a value out of range), or nothing when it takes it.
    using Commit = EditorFieldCommit;
    using Typing = EditorFieldTyping;
    // fonts: the game client's (through the editor view) or a test's.
    explicit EditorTextFields(const UiFonts &fonts) noexcept : fonts_(fonts) {}
    EditorTextFields(const EditorTextFields &) = delete;
    EditorTextFields &operator=(const EditorTextFields &) = delete;
    // parent: the view's node for fields, owned by its Canvas until Shutdown. host: EngineServices::textInput.
    void Initialize(PhantomCore::Visual2DNode &parent, PhantomCore::ITextInputHost *host) noexcept;
    void Begin() noexcept;
    // `bounds` is in the parent node's coordinates; `text` is the document's current value. `typing`, when given,
    // receives the text after every change, before the commit.
    void Declare(std::string_view key, PhantomCore::Rect bounds, const std::wstring &text, Commit commit, bool number,
                 Typing typing = {});
    void End();
    // Reads the fields' text; a field the focus left commits. A rejected commit leaves the text for correction.
    // Returns the error of a rejected commit, if any.
    [[nodiscard]] std::optional<std::string> Update(const EditorActionContext &context);
    // Enter in a field commits it; Escape restores the document's value. Other actions are not the fields'.
    [[nodiscard]] std::optional<std::string> ProcessAction(const PhantomCore::Action &action,
                                                           const EditorActionContext &context);
    [[nodiscard]] bool Editing() const;
    // A click outside every field ends editing. The typed text is committed first, so the click acts on the
    // committed value; returns the error of a rejected commit, if any. The view then blurs its keyboard router.
    [[nodiscard]] std::optional<std::string> BlurAll(const EditorActionContext &context);
    // Ends typing for an alert, a click elsewhere or a save: the router gives up the focus first, which commits the
    // focused field's composition into its text, and then that text is committed. Returns a rejected commit's error.
    [[nodiscard]] std::optional<std::string> EndEditing(const EditorActionContext &context,
                                                        PhantomCore::Visual2DKeyboardRouter &keyboard);
    void Shutdown() noexcept;
    [[nodiscard]] bool Available() const noexcept { return host_ != nullptr; }

  private:
    struct Field
    {
        // The field's node under parent_, which the Canvas owns.
        PhantomCore::Visual2DNode *node{};
        std::wstring shown, typed;
        Commit commit;
        Typing typing;
        bool declared{}, focused{}, edited{};
    };
    [[nodiscard]] static PhantomCore::TextFieldComponent &Input(const Field &field);
    static std::optional<std::string> CommitField(Field &, const EditorActionContext &);
    const UiFonts &fonts_;
    // The view's fields node and the host, from Initialize until Shutdown (the view keeps both alive).
    PhantomCore::Visual2DNode *parent_{};
    PhantomCore::ITextInputHost *host_{}; // Borrowed like parent_; null without a window.
    std::map<std::string, Field, std::less<>> fields_;
};
