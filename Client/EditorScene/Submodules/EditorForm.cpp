#include "EditorForm.h"
#include "EditorSupport.h"
#include "Presentation/UiColors.h"
#include "Presentation/UiKit.h"
#include <type_traits>
#include <utility>

using namespace PhantomCore;

namespace
{
    namespace theme = ui_colors::theme;
    // A field's caption sits this far above it; a switch stands at its row's right end, its caption before it.
    constexpr float CaptionRise = 18, CaptionHeight = 16, CaptionSize = 12, SwitchCaptionSize = 14;
    constexpr float SwitchWidth = 44, SwitchHeight = 24, SwitchRoom = 56;
    constexpr std::uint16_t CaptionWeight = 600;
    // The gap between a segmented row's tabs.
    constexpr float ChoiceGap = 4;

    void StyleLabel(const UiFonts &fonts, Visual2DNode &node, const std::wstring &text, const ControlTextStyle &look,
                    const TextAlignment alignment)
    {
        auto &label = *node.GetComponent<TextVisualComponent>();
        if (label.Text() != text)
            label.SetText(text);
        label.SetFont(look.fonts == TextFontSet{} ? fonts.Text(text) : look.fonts.For(text));
        label.SetFontSize(look.size);
        label.SetFontWeight(look.weight);
        label.SetTextColor(look.color);
        label.SetHorizontalAlignment(alignment);
    }

    [[nodiscard]] TextFieldComponent &Input(Visual2DNode &node)
    {
        return *node.GetComponent<TextFieldComponent>();
    }
} // namespace

Visual2DNode *EditorForm::Child(const std::optional<NodeId> id) const noexcept
{
    if (!id.has_value())
        return nullptr;
    for (const auto &child : parent_.Children())
    {
        if (child->Id() == *id)
            return child.get();
    }
    return nullptr;
}

Visual2DNode *EditorForm::Node(const Id id) const noexcept
{
    return id < items_.size() ? Child(items_[id].node) : nullptr;
}

Rect EditorForm::Local(const Rect rect) const noexcept
{
    return {rect.x, parent_.NodeSize().height - rect.y - rect.height, rect.width, rect.height};
}

EditorForm::Id EditorForm::Add(Visual2DNode &node, Command command, Visual2DNode *caption)
{
    Item item{node.Id(), caption != nullptr ? std::optional<NodeId>{caption->Id()} : std::nullopt, std::move(command)};
    items_.push_back(std::move(item));
    return items_.size() - 1;
}

Visual2DNode &EditorForm::Caption(const Rect rect, std::wstring text)
{
    auto &caption = CreateLabel(parent_, Local(rect), L"", "Caption");
    StyleLabel(theme_.Fonts(), caption, text, {{}, CaptionSize, CaptionWeight, theme::Caption}, TextAlignment::Leading);
    return caption;
}

EditorForm::Id EditorForm::Label(const Rect rect, std::wstring text, const ControlTextStyle &look,
                                 const TextAlignment alignment)
{
    auto &node = CreateLabel(parent_, Local(rect), L"", "Label");
    StyleLabel(theme_.Fonts(), node, text, look, alignment);
    return Add(node, std::monostate{});
}

EditorForm::Id EditorForm::Field(const Rect rect, std::wstring caption, const bool number, EditorFieldCommit commit)
{
    auto &node = ui_kit::EditorField(theme_, parent_, Local(rect), number, "Field");
    Visual2DNode *label = caption.empty() ? nullptr
                                          : &Caption({rect.x, rect.y - CaptionRise, rect.width, CaptionHeight},
                                                     std::move(caption));
    return Add(node, FieldCommand{std::move(commit), {}}, label);
}

EditorForm::Id EditorForm::Button(const Rect rect, std::wstring text, const ButtonStyle &look, EditorAction action)
{
    auto &node = ui_kit::Button(look, parent_, Local(rect), std::move(text), "Button");
    return Add(node, std::move(action));
}

EditorForm::Id EditorForm::Switch(const Rect row, std::wstring caption, Toggle toggle)
{
    const Rect track{row.x + row.width - SwitchWidth, row.y + (row.height - SwitchHeight) * .5F, SwitchWidth,
                     SwitchHeight};
    auto &node = ui_kit::Switch(theme_, parent_, Local(track), "Switch");
    auto &label = CreateLabel(parent_, Local({row.x, row.y, row.width - SwitchRoom, row.height}), L"", "Caption");
    StyleLabel(theme_.Fonts(), label, caption, {{}, SwitchCaptionSize, CaptionWeight, theme::Ink}, TextAlignment::Leading);
    return Add(node, std::move(toggle), &label);
}

EditorForm::Id EditorForm::Choice(const Rect row, std::vector<std::wstring> options, const TabStyle &look, Choose choose)
{
    auto &node = ui_kit::Tabs(look, parent_, ChoiceGap, "Choice");
    node.SetBounds(Local(row));
    const float count = static_cast<float>(std::max<std::size_t>(options.size(), 1));
    const float width = (row.width - ChoiceGap * (count - 1)) / count;
    std::vector<Tab> tabs;
    for (auto &option : options)
        tabs.push_back({std::move(option), width});
    ui_kit::TabsOf(node).SetTabs(std::move(tabs));
    return Add(node, std::move(choose));
}

void EditorForm::SetText(const Id id, const std::wstring &text)
{
    Visual2DNode *node = Node(id);
    if (node == nullptr)
        return;
    if (auto *field = std::get_if<FieldCommand>(&items_[id].command))
    {
        // The document's value; the user's typing in the field stays.
        if (const auto shown = field->edit.Show(text, Input(*node).HasKeyboardFocus()))
            Input(*node).SetText(*shown);
        return;
    }
    if (auto *label = node->GetComponent<TextVisualComponent>(); label != nullptr && label->Text() != text)
    {
        label->SetText(text);
        label->SetFont(theme_.Fonts().Text(text));
    }
}

void EditorForm::SetChosen(const Id id, const std::size_t index)
{
    if (Visual2DNode *node = Node(id); node != nullptr && std::holds_alternative<Choose>(items_[id].command))
        ui_kit::TabsOf(*node).SetChosen(index);
}

void EditorForm::SetOn(const Id id, const bool on)
{
    if (Visual2DNode *node = Node(id); node != nullptr && std::holds_alternative<Toggle>(items_[id].command))
        ui_kit::SwitchOf(*node).SetOn(on);
}

void EditorForm::SetVisible(const Id id, const bool visible)
{
    if (Visual2DNode *node = Node(id))
        node->SetVisible(visible);
    if (Visual2DNode *caption = id < items_.size() ? Child(items_[id].caption) : nullptr)
        caption->SetVisible(visible);
}

void EditorForm::SetEnabled(const Id id, const bool enabled)
{
    if (Visual2DNode *node = Node(id))
        node->SetEnabled(enabled);
}

void EditorForm::PlaceItem(const Item &item, const Rect rect)
{
    if (Visual2DNode *node = Child(item.node))
        node->SetBounds(Local(rect));
    if (Visual2DNode *caption = Child(item.caption))
    {
        const Rect above{rect.x, rect.y - CaptionRise, rect.width, CaptionHeight};
        caption->SetBounds(Local(above));
    }
}

void EditorForm::Place(const Id id, const Rect rect)
{
    if (id < items_.size())
        PlaceItem(items_[id], rect);
}

void EditorForm::Reset() noexcept
{
    for (const Item &item : items_)
    {
        static_cast<void>(parent_.RemoveChild(item.node));
        if (item.caption.has_value())
            static_cast<void>(parent_.RemoveChild(*item.caption));
    }
    items_.clear();
}

EditorForm::Answer EditorForm::Handle(const Action &action, const EditorActionContext &context)
{
    for (std::size_t index = 0; index < items_.size(); ++index)
    {
        if (items_[index].node != action.source)
            continue;
        Visual2DNode *node = Node(index);
        // The command is copied: running it may declare the form again.
        Command command = items_[index].command;
        if (auto *field = std::get_if<FieldCommand>(&items_[index].command); field != nullptr && node != nullptr)
        {
            if (action.Type() == ActionType::TextCanceled)
            {
                // Escape: the document's value comes back (the router already took the focus).
                Input(*node).SetText(field->edit.Cancel());
                return {true, {}};
            }
            if (action.Type() != ActionType::TextSubmitted)
                return {true, {}};
            static_cast<void>(field->edit.Read(Input(*node).Text()));
            return {true, field->edit.Commit(field->commit, context)};
        }
        if (const auto *click = std::get_if<EditorAction>(&command); click != nullptr && action.Type() == ActionType::Clicked)
            (*click)(context);
        else if (const auto *toggle = std::get_if<Toggle>(&command);
                 toggle != nullptr && action.Type() == ActionType::ValueCommitted)
            (*toggle)(context, action.Value().value_or(0.0) != 0.0);
        else if (const auto *choose = std::get_if<Choose>(&command); choose != nullptr)
        {
            const auto chosen = action.SelectedIndex();
            if (chosen.has_value())
                (*choose)(context, static_cast<std::size_t>(*chosen));
        }
        return {true, {}};
    }
    return {};
}

std::optional<std::string> EditorForm::Update(const EditorActionContext &context)
{
    std::optional<std::string> refused;
    for (std::size_t index = 0; index < items_.size(); ++index)
    {
        auto *field = std::get_if<FieldCommand>(&items_[index].command);
        Visual2DNode *node = field != nullptr ? Node(index) : nullptr;
        if (node == nullptr)
            continue;
        static_cast<void>(field->edit.Read(Input(*node).Text()));
        if (field->edit.FocusLeft(Input(*node).HasKeyboardFocus()))
        {
            if (auto failed = field->edit.Commit(field->commit, context))
                refused = std::move(failed);
        }
    }
    return refused;
}

bool EditorForm::Editing() const
{
    for (std::size_t index = 0; index < items_.size(); ++index)
    {
        Visual2DNode *node = std::holds_alternative<FieldCommand>(items_[index].command) ? Node(index) : nullptr;
        if (node != nullptr && Input(*node).HasKeyboardFocus())
            return true;
    }
    return false;
}
