#include "EditorTextFields.h"
#include "EditorSupport.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiTextField.h"

using namespace PhantomCore;

namespace
{
    constexpr float FieldFontSize = 15;
    constexpr std::uint16_t FieldWeight = 600;
    // What a number field takes besides digits, and how long it may be.
    constexpr std::u32string_view NumberExtras = U".-/";
    constexpr std::size_t NumberLength = 24;
} // namespace

void EditorTextFields::Initialize(Visual2DNode &parent, ITextInputHost *host) noexcept
{
    parent_ = &parent;
    host_ = host;
}

void EditorTextFields::Begin() noexcept
{
    for (auto &[key, field] : fields_)
        field.declared = false;
}

TextFieldComponent &EditorTextFields::Input(const Field &field)
{
    return *field.node->GetComponent<TextFieldComponent>();
}

void EditorTextFields::Declare(std::string_view key, const Rect bounds, const std::wstring &text, Commit commit,
                               const bool number, Typing typing)
{
    if (!host_ || !parent_)
        return;
    // A field declared again in every build is found without building its key.
    auto entry = fields_.find(key);
    if (entry == fields_.end())
    {
        entry = fields_.emplace(std::string(key), Field{}).first;
        auto style = number ? ui_text_field::Number(fonts_, FieldFontSize, ui_colors::theme::Ink)
                            : ui_text_field::Text(fonts_, FieldFontSize, FieldWeight, ui_colors::theme::Ink);
        const auto rules = number ? ui_text_field::NumberRules(std::u32string(NumberExtras), NumberLength)
                                  : TextFieldRules{};
        entry->second.node = &CreateTextField(*parent_, bounds, std::move(style), rules, std::string(key));
    }
    auto &field = entry->second;
    field.declared = true;
    field.commit = std::move(commit);
    field.typing = std::move(typing);
    field.node->SetBounds(bounds);
    field.node->SetVisible(true);
    auto &input = Input(field);
    // The document's value replaces the field's text unless the user is typing in it.
    if (field.shown != text && !input.HasKeyboardFocus())
    {
        input.SetText(text);
        field.typed = text;
        field.edited = false;
    }
    field.shown = text;
}

// A hidden field loses the keyboard focus in the next routing (the router drops a hidden node's focus).
void EditorTextFields::End()
{
    for (auto &[key, field] : fields_)
        if (!field.declared)
        {
            field.node->SetVisible(false);
            field.focused = false;
        }
}

std::optional<std::string> EditorTextFields::CommitField(Field &field, const EditorActionContext &context)
{
    if (!field.edited || field.typed == field.shown)
        return std::nullopt;
    field.edited = false;
    // Keep rejected text in the field so it can be corrected.
    try
    {
        auto rejected = field.commit(context, editor_ui::Utf8(field.typed));
        field.edited = rejected.has_value();
        return rejected;
    }
    catch (const std::exception &error)
    {
        // A real failure behind the commit (exhausted note IDs, a form a commit cannot parse) still throws.
        field.edited = true;
        return error.what();
    }
}

std::optional<std::string> EditorTextFields::Update(const EditorActionContext &context)
{
    std::optional<std::string> error;
    for (auto &[key, field] : fields_)
    {
        if (!field.declared)
            continue;
        const auto &input = Input(field);
        if (input.Text() != field.typed)
        {
            field.typed = input.Text();
            field.edited = true;
            if (field.typing)
                field.typing(context, editor_ui::Utf8(field.typed));
        }
        const bool focused = input.HasKeyboardFocus();
        const bool left = field.focused && !focused;
        field.focused = focused;
        if (left)
            if (auto failed = CommitField(field, context))
                error = std::move(failed);
    }
    return error;
}

std::optional<std::string> EditorTextFields::ProcessAction(const Action &action, const EditorActionContext &context)
{
    for (auto &[key, field] : fields_)
    {
        if (field.node->Id() != action.source)
            continue;
        auto &input = Input(field);
        if (action.Type() == ActionType::TextCanceled)
        {
            // Escape: the document's value comes back and the router already took the focus.
            input.SetText(field.shown);
            field.typed = field.shown;
            field.edited = false;
            field.focused = false;
            return std::nullopt;
        }
        if (action.Type() != ActionType::TextSubmitted)
            return std::nullopt;
        if (input.Text() != field.typed)
        {
            field.typed = input.Text();
            field.edited = true;
        }
        return CommitField(field, context);
    }
    return std::nullopt;
}

bool EditorTextFields::Editing() const
{
    for (const auto &[key, field] : fields_)
        if (field.declared && Input(field).HasKeyboardFocus())
            return true;
    return false;
}

std::optional<std::string> EditorTextFields::BlurAll(const EditorActionContext &context)
{
    std::optional<std::string> error;
    for (auto &[key, field] : fields_)
    {
        if (field.focused)
        {
            if (Input(field).Text() != field.typed)
            {
                field.typed = Input(field).Text();
                field.edited = true;
            }
            if (auto failed = CommitField(field, context))
                error = std::move(failed);
        }
        field.focused = false;
    }
    return error;
}

void EditorTextFields::Shutdown() noexcept
{
    // The Canvas owns the nodes and goes with the view.
    fields_.clear();
    parent_ = nullptr;
    host_ = nullptr;
}
