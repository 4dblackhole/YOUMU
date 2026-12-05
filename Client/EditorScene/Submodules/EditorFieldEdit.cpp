#include "EditorFieldEdit.h"
#include "EditorSupport.h"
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

std::optional<std::string> EditorFieldEdit::Take()
{
    if (!edited_ || typed_ == shown_)
        return std::nullopt;
    edited_ = false;
    return editor_ui::Utf8(typed_);
}

const std::wstring &EditorFieldEdit::Cancel() noexcept
{
    typed_ = shown_;
    edited_ = false;
    focused_ = false;
    return shown_;
}

std::optional<std::string> CommitTaken(const std::string &typed, const EditorFieldCommit &commit,
                                       const EditorActionContext &context,
                                       const std::function<EditorFieldEdit *()> &find)
{
    auto refused = commit(context, typed);
    if (!refused.has_value())
        return std::nullopt;
    if (EditorFieldEdit *edit = find())
        edit->Refused();
    return refused;
}

EditorFieldCommit NumberCommit(EditorNumberApply apply)
{
    return [apply = std::move(apply)](const EditorActionContext &context,
                                      const std::string &typed) -> std::optional<std::string> {
        const auto number = ParseNumber(typed);
        if (const auto *rejected = std::get_if<std::string>(&number))
            return *rejected;
        if (auto refused = apply(context.state, std::get<double>(number)))
            return std::move(refused->message);
        return std::nullopt;
    };
}
