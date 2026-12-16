#include "EditorTextFields.h"
#include "EditorSupport.h"
#include "Presentation/UiKit.h"
#include "Utf8/Utf8.h"

using namespace PhantomCore;

void EditorTextFields::Initialize(Visual2DNode &parent, ITextInputHost *host) noexcept
{
    parent_ = parent;
    host_ = Borrowed<ITextInputHost>(host);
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
        entry->second.node = ui_kit::EditorField(*theme_, *parent_, bounds, number, std::string(key));
    }
    auto &field = entry->second;
    field.declared = true;
    field.commit = std::move(commit);
    field.typing = std::move(typing);
    field.node->SetBounds(bounds);
    field.node->SetVisible(true);
    auto &input = Input(field);
    if (const auto shown = field.edit.Show(text, input.HasKeyboardFocus()))
        input.SetText(*shown);
}

// A hidden field loses the keyboard focus in the next routing (the router drops a hidden node's focus); the next
// Update then commits what was typed in it, as leaving it would.
void EditorTextFields::End()
{
    for (auto &[key, field] : fields_)
        if (!field.declared)
            field.node->SetVisible(false);
}

std::optional<EditorMessage> EditorTextFields::CommitField(const std::string &key, const EditorActionContext &context)
{
    const auto entry = fields_.find(key);
    if (entry == fields_.end())
        return std::nullopt;
    const auto typed = entry->second.edit.Take();
    if (!typed.has_value())
        return std::nullopt;
    // A copy: a build the commit runs declares the field again and replaces its commit.
    const Commit commit = entry->second.commit;
    return CommitTaken(*typed, commit, context, [this, &key]() -> EditorFieldEdit * {
        const auto found = fields_.find(key);
        return found != fields_.end() ? &found->second.edit : nullptr;
    });
}

std::optional<EditorMessage> EditorTextFields::Update(const EditorActionContext &context)
{
    std::optional<EditorMessage> error;
    // Entries stay (only Shutdown clears the map), so a commit that declares fields keeps this walk valid.
    for (auto &[key, field] : fields_)
    {
        const auto &input = Input(field);
        if (field.edit.Read(input.Text()) && field.declared && field.typing)
            field.typing(context, utf8::ToUtf8Lossy(field.edit.Typed()));
        if (!field.edit.FocusLeft(input.HasKeyboardFocus()))
            continue;
        if (auto failed = CommitField(key, context))
            error = std::move(failed);
    }
    return error;
}

std::optional<EditorMessage> EditorTextFields::ProcessAction(const Action &action, const EditorActionContext &context)
{
    for (auto &[key, field] : fields_)
    {
        if (field.node->Id() != action.source)
            continue;
        auto &input = Input(field);
        if (action.Type() == ActionType::TextCanceled)
        {
            // Escape: the document's value comes back and the router already took the focus.
            input.SetText(field.edit.Cancel());
            return std::nullopt;
        }
        if (action.Type() != ActionType::TextSubmitted)
            return std::nullopt;
        static_cast<void>(field.edit.Read(input.Text()));
        return CommitField(key, context);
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

std::optional<EditorMessage> EditorTextFields::BlurAll(const EditorActionContext &context)
{
    std::optional<EditorMessage> error;
    for (auto &[key, field] : fields_)
    {
        if (!field.edit.FocusLeft(false))
            continue;
        static_cast<void>(field.edit.Read(Input(field).Text()));
        if (auto failed = CommitField(key, context))
            error = std::move(failed);
    }
    return error;
}

std::optional<EditorMessage> EditorTextFields::EndEditing(const EditorActionContext &context,
                                                          Visual2DKeyboardRouter &keyboard)
{
    keyboard.Blur();
    return BlurAll(context);
}

void EditorTextFields::Shutdown() noexcept
{
    // The Canvas owns the nodes and goes with the view.
    fields_.clear();
    parent_.Reset();
    host_.Reset();
}
