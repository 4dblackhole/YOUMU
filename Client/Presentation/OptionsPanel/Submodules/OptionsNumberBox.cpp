#include "OptionsNumberBox.h"
#include "OptionsPanelStyle.h"
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

void OptionsNumberBox::Create(OptionsContext &context, const Rect bounds, const NumberBoxRange range,
                              NumberBoxStyle style, const std::string &name, Binding binding)
{
    binding_ = std::move(binding);
    node_ = &CreateNumberBox(context.Content(), bounds, range, binding_.read(), std::move(style), name);
}

void OptionsNumberBox::SetRange(const NumberBoxRange range)
{
    if (auto *box = Find())
        box->SetRange(range);
}

void OptionsNumberBox::Refresh()
{
    auto *box = Find();
    if (box == nullptr)
        return;
    if (!OwnsKeyboard() && !box->IsDragging())
        box->SetValue(binding_.read());
}

bool OptionsNumberBox::ProcessAction(OptionsContext &context, const OptionsCategory &owner, const Action &action)
{
    if (node_ == nullptr || action.source != node_->Id())
        return false;
    const auto type = action.Type();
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
        ApplyPending();
    }
    if (type != ActionType::ValueCommitted)
        return true;
    // The box keeps its value whole (or to its places) and in its range; a commit without a value changes nothing.
    const std::optional<double> value = action.Value();
    if (!value)
        return true;
    if (OwnsKeyboard())
    {
        pending_ = *value;
        return true;
    }
    pending_.reset();
    binding_.apply(*value);
    return true;
}

void OptionsNumberBox::EndEdit()
{
    ApplyPending();
    auto *box = Find();
    if (box == nullptr || !box->IsEditing())
        return;
    box->SetValue(binding_.read());
    box->ReleaseFocus();
    releasing_ = true;
}

void OptionsNumberBox::DropPending() noexcept
{
    pending_.reset();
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

void OptionsNumberBox::Finish() noexcept
{
    const std::optional<double> pending = std::exchange(pending_, std::nullopt);
    // A failed save is reported by OptionSettings::Save's result, not by an exception.
    if (pending && binding_.store)
        binding_.store(*pending);
}

void OptionsNumberBox::Shutdown() noexcept
{
    Finish();
    node_ = nullptr;
    binding_ = {};
    releasing_ = false;
}

NumberBoxComponent *OptionsNumberBox::Find() const noexcept
{
    return node_ != nullptr ? node_->GetComponent<NumberBoxComponent>() : nullptr;
}

void OptionsNumberBox::ApplyPending()
{
    const std::optional<double> pending = std::exchange(pending_, std::nullopt);
    if (pending)
        binding_.apply(*pending);
}
