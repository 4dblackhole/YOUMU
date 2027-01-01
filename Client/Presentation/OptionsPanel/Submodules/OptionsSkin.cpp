#include "OptionsSkin.h"
#include "App/SkinSetSelection.h"
#include "OptionsPanelStyle.h"
#include <algorithm>
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    // The skins' drop-down and, under it, the button of the window that mixes them.
    constexpr float MixHeight = 32, SkinControlHeight = ControlHeight + ControlRowGap + MixHeight;
} // namespace

std::vector<float> OptionsSkin::FieldHeights() const
{
    return {BareFieldHeight(HeadingHeight), BareFieldHeight(SkinControlHeight)};
}

void OptionsSkin::Create()
{
    heading_.Create(*context_, "Skin");
    names_ = context_->Skin().AvailableNames();
    combo_ = CreateCombo("Skin", context_->NextBareField(SkinControlHeight), names_);
    const auto combo = combo_->Bounds();
    const Rect below{combo.x, combo.y - ControlRowGap - MixHeight, combo.width, MixHeight};
    mix_ = CreateButton(context_->Content(), below, L"", "Options.SkinMix.Open");
    SetFieldColors(*mix_);
    AddOutline(*mix_);
    StyleText(context_->Fonts(), ui_node::TextOf(*mix_), 13, 800, ui_colors::theme::BrandText, TextAlignment::Center);
}

void OptionsSkin::Refresh()
{
    heading_.Refresh(*context_, "Options.skin");
    SetCaption(context_->Fonts(), *mix_, std::wstring(context_->Texts().Get("Options.skinMix")));
    if (mixDialog_)
        mixDialog_->RefreshTexts();
    const auto selected = std::ranges::find(names_, context_->Skin().CurrentName());
    if (selected != names_.end())
        ui_kit::DropdownOf(*combo_).SetSelectedIndex(static_cast<std::size_t>(selected - names_.begin()));
}

void OptionsSkin::Update(const double elapsedSeconds)
{
    heading_.Update();
    if (mixDialog_)
        mixDialog_->Update(elapsedSeconds);
}

bool OptionsSkin::ProcessAction(const Action &action)
{
    if (VisibleModal() != nullptr)
        return mixDialog_->ProcessAction(action);
    if (action.Type() == ActionType::Clicked && action.source == mix_->Id())
    {
        OpenMix();
        return true;
    }
    const auto selected = action.SelectedIndex();
    return selected && action.source == combo_->Id() && SelectSkin(*selected);
}

bool OptionsSkin::SelectSkin(const std::size_t index)
{
    if (index >= names_.size())
        return false;
    // A skin whose folder is gone since the list was read, or one that cannot be saved, changes nothing.
    auto failed = context_->Skin().Select(names_[index]);
    context_->SetStatus(failed ? OptionsStatus::SaveFailed : OptionsStatus::None);
    context_->StatusDetail() = std::move(failed).value_or(std::string{});
    context_->SkinChanged();
    context_->RefreshTexts();
    return true;
}

void OptionsSkin::OpenMix()
{
    context_->CancelKeyboardEdit();
    context_->CollapseCombos();
    if (!mixDialog_)
        mixDialog_ = std::make_unique<SkinMixDialog>(*context_);
    mixDialog_->Open();
    context_->InvalidateHitTest();
}

void OptionsSkin::CloseMix() noexcept
{
    if (mixDialog_)
        mixDialog_->Close();
}

const Visual2DNode *OptionsSkin::VisibleModal() const noexcept
{
    return mixDialog_ ? mixDialog_->Panel() : nullptr;
}

bool OptionsSkin::OwnsKeyboard() const noexcept
{
    return VisibleModal() != nullptr;
}

void OptionsSkin::EscapeModal()
{
    CloseMix();
}

bool OptionsSkin::ProcessModalInput(const InputState &input, const KeyboardResult &keys)
{
    mixDialog_->ProcessInput(input, keys);
    return true;
}

bool OptionsSkin::ProcessDismissed(const Action &action)
{
    if (!mixDialog_ || !mixDialog_->WasDismissed(action))
        return false;
    CloseMix();
    return true;
}

void OptionsSkin::AppendCombos(std::vector<Visual2DNode *> &combos) const
{
    combos.push_back(combo_.Get());
}

void OptionsSkin::OnToggle()
{
    CloseMix();
}

void OptionsSkin::OnClosed()
{
    CloseMix();
}

void OptionsSkin::OnOpened()
{
    // Skin folders may have come or gone while the drawer was closed.
    names_ = context_->Skin().AvailableNames();
    ui_kit::DropdownOf(*combo_).SetItems(names_);
    context_->RefreshTexts();
}

void OptionsSkin::Shutdown() noexcept
{
    mixDialog_.reset();
    heading_.Shutdown();
    combo_.Reset();
    mix_.Reset();
    names_.clear();
}
