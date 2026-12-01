#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

struct DialogValue
{
    enum class Kind
    {
        Text,
        Check,
        Choice
    };
    std::wstring label, value;
    Kind kind{Kind::Text};
    std::vector<std::wstring> choices;
};
// Runs on OK with the edited fields: why they cannot be accepted (shown in a message box, the dialog and
// its edits stay open), or nothing to close the dialog. It may tidy the fields it accepts.
using DialogValidator = std::function<std::optional<std::string>()>;
bool ShowValueDialog(const std::wstring &title, std::vector<DialogValue> &fields, const std::wstring &ok,
                     const std::wstring &cancel, const DialogValidator &validate);
