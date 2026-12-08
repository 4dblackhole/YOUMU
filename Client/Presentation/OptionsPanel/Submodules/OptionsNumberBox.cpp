#include "OptionsNumberBox.h"
#include "OptionsPanelStyle.h"
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

void OptionsNumberBox::Create(OptionsContext &context, const Rect bounds, const NumberBoxRange range,
                              NumberBoxStyle style, const std::string &name, const double shown)
{
    node_ = CreateNumberBox(context.Content(), bounds, range, shown, std::move(style), name);
}

void OptionsNumberBox::SetRange(const NumberBoxRange range)
{
    if (auto *box = Find())
        box->SetRange(range);
}

void OptionsNumberBox::Refresh(const double shown)
{
    auto *box = Find();
    if (box == nullptr)
        return;
    if (!OwnsKeyboard() && !box->IsDragging())
        box->SetValue(shown);
}

std::optional<OptionsNumberBox::Handled> OptionsNumberBox::ProcessAction(OptionsContext &context,
                                                                        const OptionsCategory &owner,
                                                                        const Action &action)
{
    if (node_ == nullptr || action.source != node_->Id())
        return std::nullopt;
    const auto type = action.Type();
    // Giving the keyboard up applies the step that waited; a value the same action commits replaces it.
    Handled handled;
    if (type == ActionType::ValueChanged)
        context.CollapseCombos();
    else if (action.FocusGained() == true)
    {
        releasing_ = false;
        context.CancelOtherKeyboardEdits(owner);
    }
    else if (action.FocusGained() == false)
    {
        releasing_ = false;
        handled.apply = TakePending();
    }
    if (type != ActionType::ValueCommitted)
        return handled;
    // The box keeps its value whole (or to its places) and in its range; a commit without a value changes nothing.
    const std::optional<double> value = action.Value();
    if (!value)
        return handled;
    if (OwnsKeyboard())
    {
        pending_ = *value;
        return handled;
    }
    pending_.reset();
    handled.apply = value;
    return handled;
}

std::optional<double> OptionsNumberBox::TakePending() noexcept
{
    return std::exchange(pending_, std::nullopt);
}

void OptionsNumberBox::EndEdit(const double shown)
{
    auto *box = Find();
    if (box == nullptr || !box->IsEditing())
        return;
    box->SetValue(shown);
    box->ReleaseFocus();
    releasing_ = true;
}

bool OptionsNumberBox::OwnsKeyboard() const noexcept
{
    const auto *box = Find();
    return box != nullptr && box->IsEditing() && !releasing_;
}

bool OptionsNumberBox::IsDragging() const noexcept
{
    const auto *box = Find();
    return box != nullptr && box->IsDragging();
}

Visual2DNode &OptionsNumberBox::Node() const
{
    return *node_;
}

void OptionsNumberBox::Shutdown() noexcept
{
    pending_.reset();
    node_.Reset();
    releasing_ = false;
}

NumberBoxComponent *OptionsNumberBox::Find() const noexcept
{
    return node_ != nullptr ? node_->GetComponent<NumberBoxComponent>() : nullptr;
}

