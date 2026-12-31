#include "OptionsDisplay.h"
#include "App/SkinSetSelection.h"
#include "OptionsPanelStyle.h"
#include <algorithm>
#include <array>
#include <utility>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    // A list of one of the difficulty options (App/DifficultyDisplay.h) with the saved value chosen.
    template <class Choices, class Value>
    void ShowDifficultyChoices(Visual2DNode &combo, const TextCatalog &texts, const Choices &choices, const Value saved)
    {
        std::vector<std::wstring> items;
        for (const auto &choice : choices)
            items.emplace_back(texts.Get(choice.textKey));
        auto &list = ui_kit::DropdownOf(combo);
        list.SetItems(std::move(items));
        list.SetSelectedIndex(static_cast<std::size_t>(&DifficultyChoiceOf(choices, saved) - choices.data()));
    }

    // In tab order.
    constexpr std::array RenderRateChoices{RenderRateMode::Display, RenderRateMode::DisplayDouble,
                                           RenderRateMode::Unlimited};
    constexpr std::size_t KeyBeamOpacitySlider = 0, BackgroundBrightnessSlider = 1;

    // The skins' drop-down and, under it, the button of the window that mixes them.
    constexpr float SkinMixHeight = 32, SkinControlHeight = ControlHeight + ControlRowGap + SkinMixHeight;
} // namespace

std::vector<float> OptionsDisplay::FieldHeights() const
{
    constexpr float control = FieldHeight(ControlHeight);
    // Skin, resolution, window mode, screen position, notation, difficulty scale, goal and type, frame limit,
    // key beam opacity, background brightness.
    return {FieldHeight(SkinControlHeight), FieldHeight(ResolutionControlHeight), control, FieldHeight(PositionControlHeight),
            control, control, control, control, control, control, control};
}

void OptionsDisplay::Create()
{
    CreateSkinControls();
    CreateResolutionControls();
    windowModeCombo_ = CreateComboField("WindowMode", windowModeLabel_);
    CreatePositionControls();
    // Song and chart texts: the first notation of the file, or the romanized line.
    notationCombo_ = CreateComboField("Notation", notationLabel_);
    difficultyScaleCombo_ = CreateComboField("DifficultyScale", difficultyScaleLabel_);
    difficultyGoalCombo_ = CreateComboField("DifficultyGoal", difficultyGoalLabel_);
    difficultyTypeCombo_ = CreateComboField("DifficultyType", difficultyTypeLabel_);
    // How often the engine renders: the display refresh rate, twice that rate, or after every update.
    renderRateTabs_ = CreateTabField("RenderRate", renderRateLabel_);
    sliders_[KeyBeamOpacitySlider].Create(
        *context_,
        {[](const OptionValues &values) { return values.keyBeamOpacity; },
         [](OptionValues &values, const int percent) { values.keyBeamOpacity = percent; }, "Options.keyBeamOpacity"},
        "Options.KeyBeamOpacity");
    sliders_[BackgroundBrightnessSlider].Create(
        *context_,
        {[](const OptionValues &values) { return values.backgroundBrightness; },
         [](OptionValues &values, const int percent) { values.backgroundBrightness = percent; },
         "Options.backgroundBrightness"},
        "Options.BackgroundBrightness");
}

void OptionsDisplay::CreateSkinControls()
{
    skinNames_ = context_->Skin().AvailableNames();
    skinCombo_ = CreateComboField("Skin", skinLabel_, skinNames_, SkinControlHeight);
    const auto combo = skinCombo_->Bounds();
    const Rect below{combo.x, combo.y - ControlRowGap - SkinMixHeight, combo.width, SkinMixHeight};
    skinMix_ = CreateButton(context_->Content(), below, L"", "Options.SkinMix.Open");
    SetFieldColors(*skinMix_);
    AddOutline(*skinMix_);
    StyleCaption(context_->Fonts(), ui_node::TextOf(*skinMix_), 13, 800, ui_colors::theme::BrandText, TextAlignment::Center);
}

void OptionsDisplay::OpenSkinMix()
{
    context_->CancelKeyboardEdit();
    context_->CollapseCombos();
    if (!skinMixDialog_)
        skinMixDialog_ = std::make_unique<SkinMixDialog>(*context_);
    skinMixDialog_->Open();
    context_->InvalidateHitTest();
}

void OptionsDisplay::CloseSkinMix() noexcept
{
    if (skinMixDialog_)
        skinMixDialog_->Close();
}

const Visual2DNode *OptionsDisplay::VisibleModal() const noexcept
{
    return skinMixDialog_ ? skinMixDialog_->Panel() : nullptr;
}

void OptionsDisplay::EscapeModal()
{
    CloseSkinMix();
}

bool OptionsDisplay::ProcessModalInput(const InputState &input, const KeyboardResult &keys)
{
    skinMixDialog_->ProcessInput(input, keys);
    return true;
}

bool OptionsDisplay::ProcessDismissed(const Action &action)
{
    if (!skinMixDialog_ || !skinMixDialog_->WasDismissed(action))
        return false;
    CloseSkinMix();
    return true;
}

void OptionsDisplay::Update(const double elapsedSeconds)
{
    if (skinMixDialog_)
        skinMixDialog_->Update(elapsedSeconds);
}

void OptionsDisplay::Refresh()
{
    SetCaption(context_->Fonts(), *skinLabel_, std::wstring(Options(context_->Texts()).skin));
    SetCaption(context_->Fonts(), *skinMix_, std::wstring(context_->Texts().Get("Options.skinMix")));
    if (skinMixDialog_)
        skinMixDialog_->RefreshTexts();
    auto &skinCombo = ui_kit::DropdownOf(*skinCombo_);
    const auto selected = std::ranges::find(skinNames_, context_->Skin().CurrentName());
    if (selected != skinNames_.end())
        skinCombo.SetSelectedIndex(static_cast<std::size_t>(selected - skinNames_.begin()));
    for (auto &slider : sliders_)
        slider.Refresh(*context_);
    RefreshControls();
}

void OptionsDisplay::RefreshSkinSets()
{
    skinNames_ = context_->Skin().AvailableNames();
    if (skinCombo_ == nullptr)
        return;
    ui_kit::DropdownOf(*skinCombo_).SetItems(skinNames_);
    context_->RefreshTexts();
}

void OptionsDisplay::RefreshControls()
{
    auto &texts = context_->Texts();
    const auto &saved = context_->Settings().Values();
    auto *window = context_->Window();
    RefreshResolutionControls();
    SetCaption(context_->Fonts(), *windowModeLabel_, std::wstring(texts.Get("Options.windowMode")));
    auto &windowMode = ui_kit::DropdownOf(*windowModeCombo_);
    windowMode.SetItems({std::wstring(texts.Get("Options.windowModeWindowed")),
                         std::wstring(texts.Get("Options.windowModeBorderless"))});
    const auto shownMode = window ? window->Mode() : saved.windowMode;
    windowMode.SetSelectedIndex(shownMode == WindowMode::Borderless ? 1 : 0);
    windowModeCombo_->SetEnabled(window != nullptr);
    RefreshPositionControls();
    SetCaption(context_->Fonts(), *notationLabel_, std::wstring(texts.Get("Options.notation")));
    auto &notation = ui_kit::DropdownOf(*notationCombo_);
    notation.SetItems({std::wstring(texts.Get("Options.notationFirst")),
                       std::wstring(texts.Get("Options.notationRomanized"))});
    notation.SetSelectedIndex(saved.notation == TextNotation::Romanized ? 1 : 0);
    SetCaption(context_->Fonts(), *difficultyScaleLabel_, std::wstring(texts.Get("Difficulty.scale")));
    ShowDifficultyChoices(*difficultyScaleCombo_, texts, DifficultyScaleChoices, saved.difficultyScale);
    SetCaption(context_->Fonts(), *difficultyGoalLabel_, std::wstring(texts.Get("Difficulty.goal")));
    ShowDifficultyChoices(*difficultyGoalCombo_, texts, DifficultyGoalChoices, saved.difficultyGoal);
    SetCaption(context_->Fonts(), *difficultyTypeLabel_, std::wstring(texts.Get("Difficulty.type")));
    ShowDifficultyChoices(*difficultyTypeCombo_, texts, DifficultyTypeChoices, saved.difficultyType);
    SetCaption(context_->Fonts(), *renderRateLabel_, std::wstring(texts.Get("Options.renderRate")));
    auto &renderRate = ui_kit::TabsOf(*renderRateTabs_);
    ShowSegmentTabs(renderRate, {std::wstring(texts.Get("Options.renderRateDisplay")),
                                 std::wstring(texts.Get("Options.renderRateDouble")),
                                 std::wstring(texts.Get("Options.renderRateUnlimited"))});
    const auto shown = std::ranges::find(RenderRateChoices, saved.renderRate);
    renderRate.SetChosen(shown == RenderRateChoices.end()
                             ? std::nullopt
                             : std::optional{static_cast<std::size_t>(shown - RenderRateChoices.begin())});
}

bool OptionsDisplay::ProcessAction(const Action &action)
{
    if (VisibleModal() != nullptr)
        return skinMixDialog_->ProcessAction(action);
    if (action.Type() == ActionType::Clicked && action.source == skinMix_->Id())
    {
        OpenSkinMix();
        return true;
    }
    for (auto &slider : sliders_)
        if (slider.ProcessAction(*context_, action))
            return true;
    if (ProcessResolutionAction(action))
        return true;
    if (action.Type() == ActionType::Clicked)
        return ProcessPositionAction(action);
    const auto selected = action.SelectedIndex();
    if (!selected)
        return false;
    if (action.source == skinCombo_->Id())
        return SelectSkin(*selected);
    // The window and text choices end any number being typed first.
    if (action.source == resolutionCombo_->Id())
    {
        SelectResolution(*selected);
        return true;
    }
    const std::array choices{std::pair{windowModeCombo_, &OptionsDisplay::SelectWindowMode},
                             std::pair{notationCombo_, &OptionsDisplay::SelectNotation},
                             std::pair{difficultyScaleCombo_, &OptionsDisplay::SelectDifficultyScale},
                             std::pair{difficultyGoalCombo_, &OptionsDisplay::SelectDifficultyGoal},
                             std::pair{difficultyTypeCombo_, &OptionsDisplay::SelectDifficultyType},
                             std::pair{renderRateTabs_, &OptionsDisplay::SelectRenderRate}};
    for (const auto &[combo, select] : choices)
        if (action.source == combo->Id())
        {
            context_->CancelKeyboardEdit();
            (this->*select)(*selected);
            return true;
        }
    return false;
}

bool OptionsDisplay::SelectSkin(const std::size_t index)
{
    if (index >= skinNames_.size())
        return false;
    // A skin whose folder is gone since the list was read, or one that cannot be saved, changes nothing.
    auto failed = context_->Skin().Select(skinNames_[index]);
    context_->SetStatus(failed ? OptionsStatus::SaveFailed : OptionsStatus::None);
    context_->StatusDetail() = std::move(failed).value_or(std::string{});
    context_->SkinChanged();
    context_->RefreshTexts();
    return true;
}

void OptionsDisplay::SelectRenderRate(const std::size_t index)
{
    if (index >= RenderRateChoices.size())
        return;
    auto candidate = context_->Settings().Values();
    candidate.renderRate = RenderRateChoices[index];
    // The game applies the saved value to the engine on its next update.
    static_cast<void>(context_->Save(candidate));
    RefreshControls();
    context_->RefreshStatus();
}

void OptionsDisplay::SelectDifficultyScale(const std::size_t index)
{
    if (index >= DifficultyScaleChoices.size())
        return;
    auto candidate = context_->Settings().Values();
    candidate.difficultyScale = DifficultyScaleChoices[index].value;
    // Song select reads the saved value on its next update; nothing is measured again.
    static_cast<void>(context_->Save(candidate));
    RefreshControls();
    context_->RefreshStatus();
}

void OptionsDisplay::SelectDifficultyGoal(const std::size_t index)
{
    if (index >= DifficultyGoalChoices.size())
        return;
    auto candidate = context_->Settings().Values();
    candidate.difficultyGoal = DifficultyGoalChoices[index].value;
    static_cast<void>(context_->Save(candidate));
    RefreshControls();
    context_->RefreshStatus();
}

void OptionsDisplay::SelectDifficultyType(const std::size_t index)
{
    if (index >= DifficultyTypeChoices.size())
        return;
    auto candidate = context_->Settings().Values();
    candidate.difficultyType = DifficultyTypeChoices[index].value;
    static_cast<void>(context_->Save(candidate));
    RefreshControls();
    context_->RefreshStatus();
}

void OptionsDisplay::SelectNotation(const std::size_t index)
{
    auto candidate = context_->Settings().Values();
    candidate.notation = index == 1 ? TextNotation::Romanized : TextNotation::First;
    // Screens read the saved value, so a failed save leaves the shown notation unchanged.
    static_cast<void>(context_->Save(candidate));
    RefreshControls();
    context_->RefreshStatus();
}

void OptionsDisplay::SelectWindowMode(const std::size_t index)
{
    auto *window = context_->Window();
    if (!window)
        return;
    const auto previous = window->Mode();
    const auto mode = index == 1 ? WindowMode::Borderless : WindowMode::Windowed;
    // The window says why it refused; a change it made starts with no detail.
    if (auto refused = window->SetMode(mode))
    {
        context_->StatusDetail() = std::move(*refused);
        context_->SetStatus(OptionsStatus::WindowFailed);
    }
    else
    {
        context_->StatusDetail().clear();
        auto candidate = context_->Settings().Values();
        candidate.windowMode = mode;
        if (!context_->Save(candidate))
        {
            if (const auto restore = window->SetMode(previous))
                context_->StatusDetail() += " | Restore failed: " + *restore;
        }
    }
    RefreshControls();
    context_->RefreshStatus();
}

OptionsPointer OptionsDisplay::ProcessPointer(const InputState &input, const std::optional<Point> canvasPointer,
                                              const NodeId hoveredNode)
{
    for (auto &slider : sliders_)
        if (slider.IsDragging())
            return OptionsPointer::Sliding;
    // A resolution box's drag is the engine box's own; it holds the frame while it lasts.
    for (const auto &box : resolutionBoxes_)
        if (box.IsDragging())
            return OptionsPointer::Sliding;
    return ProcessPositionDrag(input, canvasPointer, hoveredNode) ? OptionsPointer::Consumed : OptionsPointer::Free;
}

// The drawer routes key presses to the category that types; here only a position number takes them (a resolution
// box takes its keys from the engine's keyboard router).
void OptionsDisplay::HandleKey(const std::uint16_t virtualKey)
{
    if (positionEdit_)
        EditPosition(virtualKey);
}

bool OptionsDisplay::OwnsKeyboard() const noexcept
{
    const auto typing = [](const OptionsNumberBox &box) { return box.OwnsKeyboard(); };
    const bool editing = positionEdit_.has_value() || std::ranges::any_of(resolutionBoxes_, typing);
    return editing || VisibleModal() != nullptr;
}

void OptionsDisplay::CancelKeyboardEdit()
{
    EndPositionEdit();
    // Each box's waiting step applies before it shows the window's size again.
    for (std::size_t side = 0; side < resolutionBoxes_.size(); ++side)
    {
        auto &box = resolutionBoxes_[side];
        if (const auto pending = box.TakePending())
            ApplySide(side, *pending);
        box.EndEdit(ShownSide(side));
    }
}

void OptionsDisplay::EndPositionEdit()
{
    positionEdit_.reset();
    replacePositionDraft_ = false;
    if (positionBox_.Get())
        RefreshPositionControls();
}

void OptionsDisplay::AppendCombos(std::vector<Visual2DNode *> &combos) const
{
    combos.insert(combos.end(), {skinCombo_.Get(), resolutionCombo_.Get(), notationCombo_.Get(),
                                 windowModeCombo_.Get(), difficultyScaleCombo_.Get(), difficultyGoalCombo_.Get(),
                                 difficultyTypeCombo_.Get()});
}

void OptionsDisplay::OnToggle()
{
    positionDrag_.reset();
    CloseSkinMix();
}

void OptionsDisplay::OnClosed()
{
    CloseSkinMix();
}

void OptionsDisplay::OnOpened()
{
    RefreshSkinSets();
    RefreshControls();
}

void OptionsDisplay::Shutdown() noexcept
{
    // A resolution step still waiting is dropped: the window service may not be used once the screen shuts down.
    for (auto &box : resolutionBoxes_)
        box.Shutdown();
    skinMixDialog_.reset();
    skinMix_.Reset();
    skinLabel_.Reset();
    skinCombo_.Reset();
    skinNames_.clear();
    resolutionLabel_.Reset();
    resolutionCombo_.Reset();
    resolutions_.clear();
    windowModeLabel_.Reset();
    windowModeCombo_.Reset();
    notationLabel_.Reset();
    notationCombo_.Reset();
    difficultyScaleLabel_.Reset();
    difficultyScaleCombo_.Reset();
    difficultyGoalLabel_.Reset();
    difficultyGoalCombo_.Reset();
    difficultyTypeLabel_.Reset();
    difficultyTypeCombo_.Reset();
    renderRateLabel_.Reset();
    renderRateTabs_.Reset();
    for (auto &slider : sliders_)
        slider.Shutdown();
    positionLabel_.Reset();
    positionBox_.Reset();
    positionMonitor_.Reset();
    positionPicture_.Reset();
    positionCenter_.Reset();
    positionFields_ = {};
    positionDrag_.reset();
    positionEdit_.reset();
    positionDraft_.clear();
    replacePositionDraft_ = false;
}
