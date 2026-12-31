#include "OptionsGeneral.h"
#include "OptionsPanelStyle.h"

using namespace PhantomCore;

using namespace options_ui;

std::vector<float> OptionsGeneral::FieldHeights() const
{
    return {FieldHeight(ControlHeight), FieldHeight(folders_.ControlHeight())};
}

void OptionsGeneral::Create()
{
    CreateLanguageControls();
    folders_.Create(context_->NextField(folders_.ControlHeight()));
}

void OptionsGeneral::CreateLanguageControls()
{
    std::vector<std::wstring> languageNames;
    for (const LanguageProfile &profile : context_->Texts().Languages())
        languageNames.emplace_back(profile.displayName);
    languageCombo_ = CreateComboField("Language", languageLabel_, std::move(languageNames));
}

void OptionsGeneral::Refresh()
{
    auto &texts = context_->Texts();
    SetCaption(context_->Fonts(), *languageLabel_, std::wstring(Options(texts).language));
    auto &combo = ui_kit::DropdownOf(*languageCombo_);
    const auto languages = texts.Languages();
    for (std::size_t index = 0; index < languages.size(); ++index)
    {
        if (languages[index].language == texts.CurrentLanguage())
        {
            combo.SetSelectedIndex(index);
            break;
        }
    }
    // The folders may have changed elsewhere, so the list's height too.
    context_->FieldHeightsChanged();
    folders_.Refresh();
}

void OptionsGeneral::Update(double)
{
    // The window is centred and scaled again after the Canvas's size changed.
    const auto screen = context_->Canvas().LogicalSize();
    if (screen.width == screen_.width && screen.height == screen_.height)
        return;
    screen_ = screen;
    folders_.Dialog()->Layout();
}

bool OptionsGeneral::ProcessAction(const Action &action)
{
    if (const auto selected = action.SelectedIndex(); selected && action.source == languageCombo_->Id())
        return SelectLanguage(*selected);
    return folders_.ProcessAction(action);
}

bool OptionsGeneral::SelectLanguage(const std::size_t index)
{
    auto &texts = context_->Texts();
    const auto languages = texts.Languages();
    if (index >= languages.size())
        return false;
    auto candidate = context_->Settings().Values();
    candidate.language = languages[index].language;
    if (context_->Save(candidate))
        texts.SetLanguage(candidate.language);
    context_->RefreshTexts();
    return true;
}

bool OptionsGeneral::ProcessDismissed(const Action &action)
{
    if (!folders_.Dialog()->WasDismissed(action))
        return false;
    CloseDialog();
    return true;
}

bool OptionsGeneral::ScrollAt(const Point pointer, const float wheel)
{
    return folders_.ScrollAt(pointer, wheel);
}

void OptionsGeneral::OnToggle()
{
    CloseDialog();
}

void OptionsGeneral::OnClosed()
{
    CloseDialog();
}

void OptionsGeneral::CloseDialog() noexcept
{
    if (auto *dialog = folders_.Dialog())
        dialog->Close();
}

bool OptionsGeneral::OwnsKeyboard() const noexcept
{
    return VisibleModal() != nullptr;
}

const Visual2DNode *OptionsGeneral::VisibleModal() const noexcept
{
    const auto *dialog = folders_.Dialog();
    return dialog ? dialog->Panel() : nullptr;
}

void OptionsGeneral::EscapeModal()
{
    CloseDialog();
}

bool OptionsGeneral::ProcessModalInput(const InputState &input, const KeyboardResult &keys)
{
    folders_.Dialog()->ProcessInput(input, keys);
    folders_.FollowDialog();
    return true;
}

std::optional<NodeId> OptionsGeneral::TakeFocusRequest() noexcept
{
    auto *dialog = folders_.Dialog();
    return dialog ? dialog->TakeFocusRequest() : std::nullopt;
}

void OptionsGeneral::AppendCombos(std::vector<Visual2DNode *> &combos) const
{
    combos.push_back(languageCombo_.Get());
}

void OptionsGeneral::Shutdown() noexcept
{
    languageLabel_.Reset();
    languageCombo_.Reset();
    folders_.Shutdown();
}
