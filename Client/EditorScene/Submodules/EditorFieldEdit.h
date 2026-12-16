#pragma once
#include "EditorAction.h"
#include "EditorScene/Submodules/EditorMessage.h"
#include <functional>
#include <optional>
#include <string>
#include <string_view>

// The rules every editor text field keeps, in one place (the build-declared fields and EditorForm's): the document's
// value is shown unless the user is typing in the field; typed text commits when Enter or leaving the field ends the
// typing (a field hidden or removed while typed in is left too); a rejected commit keeps the text for correction;
// Escape brings the document's value back.
class EditorFieldEdit final
{
  public:
    // The document's value now. Returns the text to put in the field: none while it has the focus (the typed text
    // stays) or when the value is what the field already shows.
    [[nodiscard]] std::optional<std::wstring> Show(const std::wstring &value, bool focused);
    // The field's text read after the keys of this Update; true when the user changed it.
    bool Read(std::wstring_view text);
    // Whether the focus left the field since the last call (the field then commits).
    [[nodiscard]] bool FocusLeft(bool focused) noexcept;
    // The typed text to commit (UTF-8) when the user changed it from the document's value; the field then counts as
    // committed until Refused.
    [[nodiscard]] std::optional<std::string> Take();
    // The commit refused the taken text: it stays for correction and commits again at the next Enter or leave.
    void Refused() noexcept { edited_ = true; }
    // Escape: the document's value to put back in the field.
    [[nodiscard]] const std::wstring &Cancel() noexcept;
    [[nodiscard]] const std::wstring &Typed() const noexcept { return typed_; }

  private:
    std::wstring shown_, typed_;
    bool edited_{}, focused_{};
};

// Runs a field's commit on the text EditorFieldEdit::Take gave and returns why it refused it. commit is the owner's
// copy, so the commit may declare the owner's fields again and replace or remove the field; find then gives the
// field's edit if it still exists (null otherwise), and a refused text stays in it for correction.
[[nodiscard]] std::optional<EditorMessage> CommitTaken(const std::string &typed, const EditorFieldCommit &commit,
                                                       const EditorActionContext &context,
                                                       const std::function<EditorFieldEdit *()> &find);

// A number field's commit: the typed text read as a number (other text is refused with ParseNumber's reason) and
// handed to apply, a workspace change whose refusal keeps the text with its message. apply is a plain function (a
// lambda without captures), so the commit holds one pointer and makes no allocation.
using EditorNumberApply = std::optional<EditorMessage> (*)(EditorWorkspace &, double);
[[nodiscard]] EditorFieldCommit NumberCommit(EditorNumberApply apply);
