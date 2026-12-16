#include "EditorForm.h"
#include "EditorNodes.h"
#include "EditorSupport.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiKit.h"
#include "Utf8/Utf8.h"
#include <algorithm>
#include <utility>

using namespace PhantomCore;

namespace
{
    namespace theme = ui_colors::theme;
    // A field's caption sits this far above it.
    constexpr float CaptionRise = 18, CaptionHeight = 16, CaptionSize = 12;
    constexpr std::uint16_t CaptionWeight = 600;
    // The gap between a segmented row's tabs.
    constexpr float ChoiceGap = 4;
    // A field's underline along its box's bottom (the box's colours and the text's inset are the theme's).
    constexpr float UnderlineHeight = 2;

    [[nodiscard]] TextFieldComponent &Input(Visual2DNode &node)
    {
        return *node.GetComponent<TextFieldComponent>();
    }

    [[nodiscard]] Rect CaptionAbove(const Rect rect) noexcept
    {
        return {rect.x, rect.y - CaptionRise, rect.width, CaptionHeight};
    }
} // namespace

EditorForm::Item *EditorForm::Find(const Id id) noexcept
{
    const bool current = id.generation == generation_;
    return current && id.index < items_.size() ? &items_[id.index] : nullptr;
}

const EditorForm::Item *EditorForm::Find(const Id id) const noexcept
{
    const bool current = id.generation == generation_;
    return current && id.index < items_.size() ? &items_[id.index] : nullptr;
}

Visual2DNode *EditorForm::Node(const Id id) const noexcept
{
    const Item *item = Find(id);
    return item != nullptr ? item->node.Get() : nullptr;
}

Rect EditorForm::Local(const Rect rect) const noexcept
{
    return {rect.x, parent_->NodeSize().height - rect.y - rect.height, rect.width, rect.height};
}

TextFont EditorForm::LabelFont(const TextFontSet &fonts, const std::wstring_view text) const
{
    return fonts == TextFontSet{} ? theme_->Fonts().Text(text) : fonts.For(text);
}

EditorForm::Id EditorForm::Add(Visual2DNode &node, Command command, Visual2DNode *caption)
{
    items_.push_back({node, Borrowed<Visual2DNode>(caption), {}, std::move(command), {}, false});
    return {items_.size() - 1, generation_};
}

Visual2DNode &EditorForm::Caption(const Rect rect, std::wstring text)
{
    auto &caption = CreateLabel(*parent_, Local(rect), L"", "Caption");
    editor_nodes::ShowText(theme_->Fonts(), caption, std::move(text), {{}, CaptionSize, CaptionWeight, theme::Caption},
                           TextAlignment::Leading);
    return caption;
}

EditorForm::Id EditorForm::Label(const Rect rect, std::wstring text, const ControlTextStyle &look,
                                 const TextAlignment alignment)
{
    auto &node = CreateLabel(*parent_, Local(rect), L"", "Label");
    editor_nodes::ShowText(theme_->Fonts(), node, std::move(text), look, alignment);
    const Id id = Add(node, std::monostate{});
    items_.back().fonts = look.fonts;
    return id;
}

EditorForm::Id EditorForm::Field(const Rect rect, std::wstring caption, const bool number, EditorFieldCommit commit)
{
    auto &frame = CreatePanel(*parent_, Local(rect), "Field.Box");
    frame.GetComponent<SpriteVisualComponent>()->SetTint(theme_->Editor().fieldFill);
    auto &underline = CreatePanel(frame, {}, "Field.Underline");
    underline.GetComponent<SpriteVisualComponent>()->SetTint(theme_->Editor().fieldUnderline);
    auto &node = ui_kit::EditorField(*theme_, frame, {}, number, "Field");
    Visual2DNode *label = caption.empty() ? nullptr : &Caption(CaptionAbove(rect), std::move(caption));
    const Id id = Add(node, FieldCommand{std::move(commit), {}, {}}, label);
    items_.back().frame = frame;
    PlaceField(items_.back(), rect);
    return id;
}

void EditorForm::PlaceField(const Item &item, const Rect rect)
{
    item.frame->SetBounds(Local(rect));
    // Inside the box (its own Y-up coordinates): the underline along its bottom, the field over all of it, so a press
    // anywhere in the box puts the keyboard in the field (the text sits inset by the field's padding).
    item.frame->Children().front()->SetBounds({0, 0, rect.width, UnderlineHeight});
    item.node->SetBounds({0, 0, std::max(rect.width, 1.0F), std::max(rect.height, 1.0F)});
}

EditorForm::Id EditorForm::Value(const Rect rect, std::wstring caption, const std::wstring &text)
{
    static_cast<void>(Box(rect, theme_->Editor().fieldFill));
    if (!caption.empty())
        static_cast<void>(Add(Caption(CaptionAbove(rect), std::move(caption)), std::monostate{}));
    // The text reads like a field's, from the same inset.
    const TextFieldStyle &look = theme_->EditorField(false);
    const Rect inside{rect.x + look.horizontalPadding, rect.y,
                      std::max(rect.width - look.horizontalPadding * 2, 1.0F), rect.height};
    const Id id = Label(inside, {}, look.text);
    items_.back().node->SetBounds(editor_nodes::Line(inside, look.text.size, parent_->NodeSize().height));
    items_.back().shortened = true;
    SetText(id, text);
    return id;
}

EditorForm::Id EditorForm::Button(const Rect rect, std::wstring text, const ButtonStyle &look, EditorAction action)
{
    auto &node = ui_kit::Button(look, *parent_, Local(rect), std::move(text), "Button");
    return Add(node, std::move(action));
}

EditorForm::Id EditorForm::Switch(const Rect row, std::wstring caption, Toggle toggle)
{
    return Switch(row, std::move(caption), theme_->Editor().formSwitch, std::move(toggle));
}

EditorForm::Id EditorForm::Switch(const Rect row, std::wstring caption, const SwitchStyle &look, Toggle toggle)
{
    // The whole row is the switch: its caption and the track at the right end.
    auto &node = ui_kit::Switch(look, *parent_, Local(row), "Switch");
    ui_kit::SwitchOf(node).SetCaption(std::move(caption));
    return Add(node, std::move(toggle));
}

EditorForm::Id EditorForm::Choice(const Rect row, std::vector<std::wstring> options, const TabStyle &look, Choose choose)
{
    auto &node = ui_kit::Tabs(look, *parent_, ChoiceGap, "Choice");
    node.SetBounds(Local(row));
    const float count = static_cast<float>(std::max<std::size_t>(options.size(), 1));
    const float width = (row.width - ChoiceGap * (count - 1)) / count;
    std::vector<Tab> tabs;
    for (auto &option : options)
        tabs.push_back({std::move(option), width});
    ui_kit::TabsOf(node).SetTabs(std::move(tabs));
    return Add(node, std::move(choose));
}

EditorForm::Id EditorForm::Tabs(const Rect row, std::vector<Tab> tabs, const TabStyle &look, const float gap,
                                Choose choose)
{
    auto &node = ui_kit::Tabs(look, *parent_, gap, "Tabs");
    node.SetBounds(Local(row));
    ui_kit::TabsOf(node).SetTabs(std::move(tabs));
    return Add(node, std::move(choose));
}

EditorForm::Id EditorForm::Box(const Rect rect, const Color color)
{
    auto &node = CreatePanel(*parent_, Local(rect), "Box");
    node.GetComponent<SpriteVisualComponent>()->SetTint(color);
    return Add(node, std::monostate{});
}

void EditorForm::SetTabs(const Id id, std::vector<Tab> tabs)
{
    const Item *item = Find(id);
    if (item != nullptr && std::holds_alternative<Choose>(item->command))
        ui_kit::TabsOf(*item->node).SetTabs(std::move(tabs));
}

void EditorForm::SetText(const Id id, const std::wstring &text)
{
    Item *item = Find(id);
    if (item != nullptr)
        std::visit([&](auto &command) { Show(*item, command, text); }, item->command);
}

void EditorForm::Show(const Item &item, std::monostate, const std::wstring &text) const
{
    // A label keeps the faces it was declared with.
    auto *label = item.node->GetComponent<TextVisualComponent>();
    if (label == nullptr)
        return;
    const std::wstring shown =
        item.shortened ? ShortenText(text, label->FontSize(), item.node->NodeSize().width) : text;
    if (label->Text() == shown)
        return;
    label->SetText(shown);
    // The whole text chooses the face: an ellipsis alone would turn Latin text to the Korean one.
    label->SetFont(LabelFont(item.fonts, text));
}

void EditorForm::Show(const Item &item, FieldCommand &field, const std::wstring &text) const
{
    // The document's value; the user's typing in the field stays.
    if (const auto shown = field.edit.Show(text, Input(*item.node).HasKeyboardFocus()))
        Input(*item.node).SetText(*shown);
}

void EditorForm::Show(const Item &item, const EditorAction &, const std::wstring &text) const
{
    // A button picks its face for the text itself.
    auto *label = item.node->GetComponent<TextVisualComponent>();
    if (label != nullptr && label->Text() != text)
        label->SetText(text);
}

void EditorForm::Show(const Item &item, const Toggle &, const std::wstring &text) const
{
    auto &control = ui_kit::SwitchOf(*item.node);
    if (control.Caption() != text)
        control.SetCaption(text);
}

void EditorForm::Show(const Item &, const Choose &, const std::wstring &) const
{
    // A choice shows its options, set when it is declared.
}

void EditorForm::SetChosen(const Id id, const std::size_t index)
{
    const Item *item = Find(id);
    if (item != nullptr && std::holds_alternative<Choose>(item->command))
        ui_kit::TabsOf(*item->node).SetChosen(index);
}

void EditorForm::SetOn(const Id id, const bool on)
{
    const Item *item = Find(id);
    if (item != nullptr && std::holds_alternative<Toggle>(item->command))
        ui_kit::SwitchOf(*item->node).SetOn(on);
}

void EditorForm::SetVisible(const Id id, const bool visible)
{
    const Item *item = Find(id);
    if (item == nullptr)
        return;
    item->node->SetVisible(visible);
    if (item->frame != nullptr)
        item->frame->SetVisible(visible);
    if (item->caption != nullptr)
        item->caption->SetVisible(visible);
}

void EditorForm::SetEnabled(const Id id, const bool enabled)
{
    const Item *item = Find(id);
    if (item == nullptr)
        return;
    item->node->SetEnabled(enabled);
    // A field that takes no typing shows it in its box.
    if (item->frame != nullptr)
    {
        const auto &looks = theme_->Editor();
        item->frame->GetComponent<SpriteVisualComponent>()->SetTint(enabled ? looks.fieldFill : looks.fieldDisabled);
    }
}

void EditorForm::SetPlaceholder(const Id id, const std::wstring &text)
{
    const Item *item = Find(id);
    const bool field = item != nullptr && std::holds_alternative<FieldCommand>(item->command);
    if (field && Input(*item->node).Placeholder() != text)
        Input(*item->node).SetPlaceholder(text);
}

void EditorForm::SetStep(const Id id, Step step)
{
    Item *item = Find(id);
    if (auto *field = item != nullptr ? std::get_if<FieldCommand>(&item->command) : nullptr)
        field->step = std::move(step);
}

std::wstring EditorForm::Typed(const Id id) const
{
    const Item *item = Find(id);
    const bool field = item != nullptr && std::holds_alternative<FieldCommand>(item->command);
    return field ? std::wstring(Input(*item->node).Text()) : std::wstring{};
}

void EditorForm::StepTyped(const int by)
{
    for (Item &item : items_)
    {
        auto *field = std::get_if<FieldCommand>(&item.command);
        if (field == nullptr || !field->step || !Input(*item.node).HasKeyboardFocus())
            continue;
        // Like typing: the next Update reads the change, and leaving the field or Enter commits it.
        Input(*item.node)
            .SetText(utf8::ToWideLossy(field->step(utf8::ToUtf8Lossy(Input(*item.node).Text()), by)));
        return;
    }
}

void EditorForm::SetLook(const Id id, const ButtonStyle &look)
{
    const Item *item = Find(id);
    auto *button = item != nullptr ? item->node->GetComponent<ButtonStyleComponent>() : nullptr;
    if (button != nullptr)
        button->SetStyle(look);
}

void EditorForm::Place(const Id id, const Rect rect)
{
    const Item *item = Find(id);
    if (item == nullptr)
        return;
    if (item->frame != nullptr)
        PlaceField(*item, rect);
    else
        item->node->SetBounds(Local(rect));
    if (item->caption != nullptr)
        item->caption->SetBounds(Local(CaptionAbove(rect)));
}

void EditorForm::Reset()
{
    for (Item &item : items_)
    {
        if (auto *field = std::get_if<FieldCommand>(&item.command))
        {
            const auto &input = Input(*item.node);
            static_cast<void>(field->edit.Read(input.Text()));
            // Removing a field being typed in leaves it: what was typed commits at the next Update.
            const bool typedIn = field->edit.FocusLeft(false);
            if (typedIn || input.HasKeyboardFocus())
            {
                if (auto typed = field->edit.Take())
                    pending_.push_back({std::move(*typed), field->commit});
            }
        }
        // A field goes with its box. The item's borrows end before its nodes go.
        const NodeId top = (item.frame ? *item.frame : *item.node).Id();
        const auto caption = item.caption ? std::optional<NodeId>{item.caption->Id()} : std::nullopt;
        item.node.Reset();
        item.caption.Reset();
        item.frame.Reset();
        static_cast<void>(parent_->RemoveChild(top));
        if (caption)
            static_cast<void>(parent_->RemoveChild(*caption));
    }
    items_.clear();
    typed_ = nullptr;
    submitted_ = nullptr;
    ++generation_;
}

std::optional<EditorMessage> EditorForm::CommitField(const Id id, const EditorActionContext &context)
{
    Item *item = Find(id);
    auto *field = item != nullptr ? std::get_if<FieldCommand>(&item->command) : nullptr;
    if (field == nullptr)
        return std::nullopt;
    const auto typed = field->edit.Take();
    if (!typed.has_value())
        return std::nullopt;
    // A copy: the commit may declare the form again and remove this field with its command.
    const EditorFieldCommit commit = field->commit;
    return CommitTaken(*typed, commit, context, [this, id]() -> EditorFieldEdit * {
        Item *found = Find(id);
        auto *again = found != nullptr ? std::get_if<FieldCommand>(&found->command) : nullptr;
        return again != nullptr ? &again->edit : nullptr;
    });
}

EditorForm::Answer EditorForm::Handle(const Action &action, const EditorActionContext &context)
{
    for (std::size_t index = 0; index < items_.size(); ++index)
    {
        if (items_[index].node->Id() != action.source)
            continue;
        return std::visit([&](auto &command) { return Run(index, command, action, context); }, items_[index].command);
    }
    return {};
}

EditorForm::Answer EditorForm::Run(std::size_t, std::monostate, const Action &, const EditorActionContext &)
{
    return {true, {}};
}

EditorForm::Answer EditorForm::Run(const std::size_t index, FieldCommand &field, const Action &action,
                                   const EditorActionContext &context)
{
    auto &input = Input(*items_[index].node);
    if (action.Type() == ActionType::TextCanceled)
    {
        // Escape: the document's value comes back (the router already took the focus).
        input.SetText(field.edit.Cancel());
        Notify(typed_, context);
        return {true, {}};
    }
    if (action.Type() != ActionType::TextSubmitted)
        return {true, {}};
    static_cast<void>(field.edit.Read(input.Text()));
    const std::uint64_t generation = generation_;
    auto refused = CommitField({index, generation}, context);
    // A commit that declared the form again took the typing with it.
    if (!refused && generation_ == generation)
        Notify(submitted_, context);
    return {true, std::move(refused)};
}

void EditorForm::Notify(const EditorAction &listener, const EditorActionContext &context)
{
    // A copy: it may declare the form again, which drops it.
    if (const EditorAction run = listener)
        run(context);
}

// Each command below is copied out before it runs: it may declare the form again and remove the item that held it.
EditorForm::Answer EditorForm::Run(std::size_t, const EditorAction &click, const Action &action,
                                   const EditorActionContext &context)
{
    if (action.Type() == ActionType::Clicked)
    {
        const EditorAction run = click;
        run(context);
    }
    return {true, {}};
}

EditorForm::Answer EditorForm::Run(std::size_t, const Toggle &toggle, const Action &action,
                                   const EditorActionContext &context)
{
    if (action.Type() == ActionType::ValueCommitted)
    {
        const Toggle run = toggle;
        run(context, action.Value().value_or(0.0) != 0.0);
    }
    return {true, {}};
}

EditorForm::Answer EditorForm::Run(std::size_t, const Choose &choose, const Action &action,
                                   const EditorActionContext &context)
{
    if (const auto chosen = action.SelectedIndex())
    {
        const Choose run = choose;
        run(context, *chosen);
    }
    return {true, {}};
}

std::optional<EditorMessage> EditorForm::Update(const EditorActionContext &context)
{
    std::optional<EditorMessage> refused;
    // Fields removed while typed in commit first; their commits may declare the form again.
    for (const Pending &pending : std::exchange(pending_, {}))
    {
        if (auto failed = pending.commit(context, pending.typed))
            refused = std::move(failed);
    }
    const std::uint64_t generation = generation_;
    bool typed = false;
    // A commit that declares the form again ends the walk: the new fields start from their own state.
    for (std::size_t index = 0; index < items_.size() && generation_ == generation; ++index)
    {
        Item &item = items_[index];
        auto *field = std::get_if<FieldCommand>(&item.command);
        if (field == nullptr)
            continue;
        const auto &input = Input(*item.node);
        typed = field->edit.Read(input.Text()) || typed;
        if (!field->edit.FocusLeft(input.HasKeyboardFocus()))
            continue;
        if (auto failed = CommitField({index, generation}, context))
            refused = std::move(failed);
    }
    if (typed && generation_ == generation)
        Notify(typed_, context);
    return refused;
}

bool EditorForm::Editing() const
{
    return std::ranges::any_of(items_, [](const Item &item) {
        return std::holds_alternative<FieldCommand>(item.command) && Input(*item.node).HasKeyboardFocus();
    });
}
