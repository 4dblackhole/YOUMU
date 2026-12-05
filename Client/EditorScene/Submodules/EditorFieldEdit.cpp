#include "EditorFieldEdit.h"
#include "EditorSupport.h"
#include <exception>
#include <utility>

std::optional<std::wstring> EditorFieldEdit::Show(const std::wstring &value, const bool focused)
{
    // The document's value replaces the field's text unless the user is typing in it.
    std::optional<std::wstring> shown;
    if (shown_ != value && !focused)
    {
        typed_ = value;
        edited_ = false;
        shown = value;
    }
    shown_ = value;
    return shown;
}

bool EditorFieldEdit::Read(const std::wstring_view text)
{
    if (text == typed_)
        return false;
    typed_ = text;
    edited_ = true;
    return true;
}

bool EditorFieldEdit::FocusLeft(const bool focused) noexcept
{
    const bool left = focused_ && !focused;
    focused_ = focused;
    return left;
}

std::optional<std::string> EditorFieldEdit::Commit(const EditorFieldCommit &commit, const EditorActionContext &context)
{
    if (!edited_ || typed_ == shown_)
        return std::nullopt;
    edited_ = false;
    // Keep rejected text in the field so it can be corrected.
    try
    {
        auto rejected = commit(context, editor_ui::Utf8(typed_));
        edited_ = rejected.has_value();
        return rejected;
    }
    catch (const std::exception &error) // style-allow(catch): a commit that throws (exhausted note IDs, an unparsable form) is shown as a refusal.
    {
        edited_ = true;
        return error.what();
    }
}

const std::wstring &EditorFieldEdit::Cancel() noexcept
{
    typed_ = shown_;
    edited_ = false;
    focused_ = false;
    return shown_;
}
