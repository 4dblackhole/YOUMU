#include "ValueDialog.h"
#include <Windows.h>
#include <array>
#include <stdexcept>

namespace
{
    struct DialogState
    {
        const std::wstring &title, &ok, &cancel;
        std::vector<DialogValue> &fields;
        const DialogValidator &validate;
        std::vector<HWND> controls;
        bool accepted{};
    };
    HWND Control(HWND dialog, const wchar_t *type, const std::wstring &text, DWORD style, int x, int y, int width,
                 int height, int id)
    {
        HWND control = CreateWindowExW(0, type, text.c_str(), WS_CHILD | WS_VISIBLE | style, x, y, width, height,
                                       dialog, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
        if (control)
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
        return control;
    }
    // The choice field holds the selected index as decimal digits. This runs inside the dialog procedure, where an
    // exception would end the process, so anything else selects the first choice instead of throwing.
    WPARAM ChoiceIndex(const std::wstring &value) noexcept
    {
        constexpr WPARAM limit = 100000;
        WPARAM index = 0;
        for (const wchar_t digit : value)
        {
            if (digit < L'0' || digit > L'9')
                return 0;
            index = index * 10 + static_cast<WPARAM>(digit - L'0');
            if (index > limit)
                return 0;
        }
        return index;
    }

    // Each kind of field: the control that shows its value on a row, and how the value is read back on OK.
    struct FieldControl
    {
        HWND (*create)(HWND dialog, const DialogValue &field, int width, int y, int id);
        void (*read)(HWND control, std::wstring &value);
    };
    // The label left of a text or choice control.
    void Label(HWND dialog, const DialogValue &field, const int width, const int y)
    {
        Control(dialog, L"STATIC", field.label, 0, 12, y + 4, width / 2 - 20, 24, 0);
    }
    HWND CreateText(HWND dialog, const DialogValue &field, const int width, const int y, const int id)
    {
        Label(dialog, field, width, y);
        return Control(dialog, L"EDIT", field.value, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, width / 2, y,
                       width / 2 - 12, 25, id);
    }
    void ReadText(HWND control, std::wstring &value)
    {
        const int size = GetWindowTextLengthW(control);
        value.resize(static_cast<std::size_t>(size) + 1);
        GetWindowTextW(control, value.data(), size + 1);
        value.resize(static_cast<std::size_t>(size));
    }
    HWND CreateCheck(HWND dialog, const DialogValue &field, const int width, const int y, const int id)
    {
        HWND control = Control(dialog, L"BUTTON", field.label, WS_TABSTOP | BS_AUTOCHECKBOX, 12, y, width - 24, 25, id);
        SendMessageW(control, BM_SETCHECK, field.value == L"1" ? BST_CHECKED : BST_UNCHECKED, 0);
        return control;
    }
    void ReadCheck(HWND control, std::wstring &value)
    {
        value = SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED ? L"1" : L"0";
    }
    HWND CreateChoice(HWND dialog, const DialogValue &field, const int width, const int y, const int id)
    {
        Label(dialog, field, width, y);
        HWND control = Control(dialog, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, width / 2, y,
                               width / 2 - 12, 160, id);
        for (const auto &choice : field.choices)
            SendMessageW(control, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice.c_str()));
        SendMessageW(control, CB_SETCURSEL, ChoiceIndex(field.value), 0);
        return control;
    }
    void ReadChoice(HWND control, std::wstring &value)
    {
        value = std::to_wstring(SendMessageW(control, CB_GETCURSEL, 0, 0));
    }
    // Indexed by DialogValue::Kind.
    constexpr std::array<FieldControl, 3> FieldControls{
        FieldControl{CreateText, ReadText}, FieldControl{CreateCheck, ReadCheck}, FieldControl{CreateChoice, ReadChoice}};
    static_assert(static_cast<std::size_t>(DialogValue::Kind::Text) == 0 &&
                  static_cast<std::size_t>(DialogValue::Kind::Check) == 1 &&
                  static_cast<std::size_t>(DialogValue::Kind::Choice) == 2);
    [[nodiscard]] const FieldControl &ControlFor(const DialogValue::Kind kind) noexcept
    {
        return FieldControls[static_cast<std::size_t>(kind)];
    }
    INT_PTR CALLBACK Procedure(HWND dialog, UINT message, WPARAM w, LPARAM l)
    {
        auto *state = reinterpret_cast<DialogState *>(GetWindowLongPtrW(dialog, DWLP_USER));
        if (message == WM_INITDIALOG)
        {
            state = reinterpret_cast<DialogState *>(l);
            SetWindowLongPtrW(dialog, DWLP_USER, l);
            SetWindowTextW(dialog, state->title.c_str());
            RECT bounds{};
            GetClientRect(dialog, &bounds);
            const int width = bounds.right;
            for (std::size_t i = 0; i < state->fields.size(); ++i)
            {
                const auto &field = state->fields[i];
                const int y = 12 + static_cast<int>(i) * 30;
                const int id = 100 + static_cast<int>(i);
                HWND control = ControlFor(field.kind).create(dialog, field, width, y, id);
                if (!control)
                {
                    EndDialog(dialog, -1);
                    return TRUE;
                }
                SendMessageW(control, EM_SETLIMITTEXT, 4096, 0);
                state->controls.push_back(control);
            }
            const int y = 18 + static_cast<int>(state->fields.size()) * 30;
            Control(dialog, L"BUTTON", state->ok, WS_TABSTOP | BS_DEFPUSHBUTTON, width - 194, y, 85, 30, IDOK);
            Control(dialog, L"BUTTON", state->cancel, WS_TABSTOP, width - 99, y, 85, 30, IDCANCEL);
            return TRUE;
        }
        if (message == WM_COMMAND && state && LOWORD(w) == IDOK)
        {
            const auto refuse = [&](const std::string &text) {
                const std::wstring wide(text.begin(), text.end());
                MessageBoxW(dialog, wide.c_str(), state->title.c_str(), MB_OK | MB_ICONERROR);
            };
            // An exception would end the process here, so a real error (out of memory) is shown like a refusal.
            try
            {
                for (std::size_t i = 0; i < state->fields.size(); ++i)
                {
                    auto &field = state->fields[i];
                    ControlFor(field.kind).read(state->controls[i], field.value);
                }
                if (const auto problem = state->validate())
                {
                    refuse(*problem);
                    return TRUE;
                }
                state->accepted = true;
                EndDialog(dialog, IDOK);
            }
            catch (const std::exception &error)
            {
                refuse(error.what());
            }
            return TRUE;
        }
        if (message == WM_COMMAND && LOWORD(w) == IDCANCEL)
        {
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        }
        return FALSE;
    }
} // namespace
bool ShowValueDialog(const std::wstring &title, std::vector<DialogValue> &fields, const std::wstring &ok,
                     const std::wstring &cancel, const DialogValidator &validate)
{
    if (fields.empty() || fields.size() > 18)
        throw std::invalid_argument("Invalid dialog field count.");
    struct Template
    {
        DLGTEMPLATE dialog;
        WORD menu{}, windowClass{}, title{};
    } layout{};
    layout.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER;
    layout.dialog.cx = 360;
    layout.dialog.cy = static_cast<short>(35 + fields.size() * 19);
    DialogState state{title, ok, cancel, fields, validate};
    if (DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &layout.dialog, GetActiveWindow(), Procedure,
                                reinterpret_cast<LPARAM>(&state)) == -1)
        throw std::runtime_error("Could not open the value input dialog.");
    return state.accepted;
}
