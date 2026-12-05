#pragma once
#include "EditorAction.h"
#include <optional>
#include <string>
#include <string_view>

// The rules every editor text field keeps, in one place (the build-declared fields and EditorForm's): the document's
// value is shown unless the user is typing in the field; typed text commits when Enter or leaving the field ends the
// typing; a rejected commit keeps the text for correction; Escape brings the document's value back.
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
    // Commits the typed text when it was changed: why the commit refused it (the text stays for correction), or
    // nothing. A real failure behind the commit is reported like a refusal.
    [[nodiscard]] std::optional<std::string> Commit(const EditorFieldCommit &commit, const EditorActionContext &context);
    // Escape: the document's value to put back in the field.
    [[nodiscard]] const std::wstring &Cancel() noexcept;
    [[nodiscard]] const std::wstring &Typed() const noexcept { return typed_; }

  private:
    std::wstring shown_, typed_;
    bool edited_{}, focused_{};
};
