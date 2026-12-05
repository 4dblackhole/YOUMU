#include "OptionsDisplay.h"
#include "App/SkinSetSelection.h"
#include "OptionsPanelStyle.h"
#include <algorithm>
#include <array>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    // In drop-down order.
    constexpr std::array RenderRateChoices{RenderRateMode::Display, RenderRateMode::DisplayDouble,
                                           RenderRateMode::Unlimited};
    constexpr std::size_t KeyBeamOpacitySlider = 0, BackgroundBrightnessSlider = 1;
} // namespace

std::vector<float> OptionsDisplay::FieldHeights() const
{
    constexpr float control = FieldHeight(ControlHeight);
    // Skin, resolution, window mode, screen position, notation, frame limit, key beam opacity, background brightness.
    return {control, control, control, FieldHeight(PositionControlHeight), control, control, control, control};
}

void OptionsDisplay::Create()
{
    CreateSkinControls();
    resolutionCombo_ = &CreateComboField("Resolution", resolutionLabel_);
    windowModeCombo_ = &CreateComboField("WindowMode", windowModeLabel_);
    CreatePositionControls();
    // Song and chart texts: the first notation of the file, or the romanized line.
    notationCombo_ = &CreateComboField("Notation", notationLabel_);
    // How often the engine renders: the display refresh rate, twice that rate, or after every update.
    renderRateCombo_ = &CreateComboField("RenderRate", renderRateLabel_);
    sliders_[KeyBeamOpacitySlider].Create(
        context_,
        {[](const OptionValues &values) { return values.keyBeamOpacity; },
         [](OptionValues &values, const int percent) { values.keyBeamOpacity = percent; }, "Options.keyBeamOpacity"},
        "Options.KeyBeamOpacity");
    sliders_[BackgroundBrightnessSlider].Create(
        context_,
        {[](const OptionValues &values) { return values.backgroundBrightness; },
         [](OptionValues &values, const int percent) { values.backgroundBrightness = percent; },
         "Options.backgroundBrightness"},
        "Options.BackgroundBrightness");
}

void OptionsDisplay::CreateSkinControls()
{
    skinNames_ = context_.Skin().AvailableNames();
    skinCombo_ = &CreateComboField("Skin", skinLabel_, skinNames_);
}

void OptionsDisplay::Refresh()
{
    SetCaption(context_.Fonts(), *skinLabel_, std::wstring(Options(context_.Texts()).skin));
    auto &skinCombo = ui_kit::DropdownOf(*skinCombo_);
    const auto selected = std::ranges::find(skinNames_, context_.Skin().CurrentName());
    if (selected != skinNames_.end())
        skinCombo.SetSelectedIndex(static_cast<std::size_t>(selected - skinNames_.begin()));
    for (auto &slider : sliders_)
        slider.Refresh(context_);
    RefreshControls();
}

void OptionsDisplay::RefreshSkinSets()
{
    skinNames_ = context_.Skin().AvailableNames();
    if (skinCombo_ == nullptr)
        return;
    ui_kit::DropdownOf(*skinCombo_).SetItems(skinNames_);
    context_.RefreshTexts();
}

void OptionsDisplay::RefreshControls()
{
    auto &texts = context_.Texts();
    const auto &saved = context_.Settings().Values();
    auto *window = context_.Window();
    SetCaption(context_.Fonts(), *resolutionLabel_, std::wstring(Options(texts).resolution));
    resolutions_.clear();
    const auto current = window ? window->ClientSize() : WindowResolution{saved.windowWidth, saved.windowHeight};
    try
    {
        if (window)
            resolutions_ = window->DisplayResolutions();
    }
    catch (const std::exception &error)
    {
        context_.SetStatus(OptionsStatus::WindowFailed);
        context_.StatusDetail() = error.what();
    }
    if (std::ranges::find(resolutions_, current) == resolutions_.end())
        resolutions_.push_back(current);
    std::vector<std::wstring> names;
    for (const auto size : resolutions_)
        names.push_back(std::to_wstring(size.width) + L" × " + std::to_wstring(size.height));
    auto &combo = ui_kit::DropdownOf(*resolutionCombo_);
    combo.SetItems(std::move(names));
    combo.SetSelectedIndex(static_cast<std::size_t>(std::ranges::find(resolutions_, current) - resolutions_.begin()));
    resolutionCombo_->SetEnabled(window != nullptr);
    SetCaption(context_.Fonts(), *windowModeLabel_, std::wstring(texts.Get("Options.windowMode")));
    auto &windowMode = ui_kit::DropdownOf(*windowModeCombo_);
    windowMode.SetItems({std::wstring(texts.Get("Options.windowModeWindowed")),
                         std::wstring(texts.Get("Options.windowModeBorderless"))});
    const auto shownMode = window ? window->Mode() : saved.windowMode;
    windowMode.SetSelectedIndex(shownMode == WindowMode::Borderless ? 1 : 0);
    windowModeCombo_->SetEnabled(window != nullptr);
    RefreshPositionControls();
    SetCaption(context_.Fonts(), *notationLabel_, std::wstring(texts.Get("Options.notation")));
    auto &notation = ui_kit::DropdownOf(*notationCombo_);
    notation.SetItems({std::wstring(texts.Get("Options.notationFirst")), std::wstring(texts.Get("Options.notationRomanized"))});
    notation.SetSelectedIndex(saved.notation == TextNotation::Romanized ? 1 : 0);
    SetCaption(context_.Fonts(), *renderRateLabel_, std::wstring(texts.Get("Options.renderRate")));
    auto &renderRate = ui_kit::DropdownOf(*renderRateCombo_);
    renderRate.SetItems({std::wstring(texts.Get("Options.renderRateDisplay")),
                         std::wstring(texts.Get("Options.renderRateDouble")),
                         std::wstring(texts.Get("Options.renderRateUnlimited"))});
    const auto shown = std::ranges::find(RenderRateChoices, saved.renderRate);
    renderRate.SetSelectedIndex(shown == RenderRateChoices.end() ? 0
                                                                  : static_cast<std::size_t>(shown - RenderRateChoices.begin()));
}

bool OptionsDisplay::ProcessAction(const Action &action)
{
    for (auto &slider : sliders_)
        if (slider.ProcessAction(context_, action))
            return true;
    if (action.Type() == ActionType::Clicked)
        return ProcessPositionAction(action);
    const auto selected = action.SelectedIndex();
    if (!selected)
        return false;
    if (action.source == skinCombo_->Id())
        return SelectSkin(*selected);
    // The window and text choices end any number being typed first.
    const std::array choices{std::pair{resolutionCombo_, &OptionsDisplay::SelectResolution},
                             std::pair{windowModeCombo_, &OptionsDisplay::SelectWindowMode},
                             std::pair{notationCombo_, &OptionsDisplay::SelectNotation},
                             std::pair{renderRateCombo_, &OptionsDisplay::SelectRenderRate}};
    for (const auto &[combo, select] : choices)
        if (action.source == combo->Id())
        {
            context_.CancelKeyboardEdit();
            (this->*select)(*selected);
            return true;
        }
    return false;
}

bool OptionsDisplay::SelectSkin(const std::size_t index)
{
    if (index >= skinNames_.size())
        return false;
    auto candidate = context_.Settings().Values();
    candidate.skinSet = skinNames_[index];
    if (context_.Save(candidate))
    {
        std::string error;
        if (!context_.Skin().Select(candidate.skinSet, error))
        {
            context_.SetStatus(OptionsStatus::SaveFailed);
            context_.StatusDetail() = std::move(error);
        }
        context_.SkinChanged();
    }
    context_.RefreshTexts();
    return true;
}

void OptionsDisplay::SelectRenderRate(const std::size_t index)
{
    if (index >= RenderRateChoices.size())
        return;
    auto candidate = context_.Settings().Values();
    candidate.renderRate = RenderRateChoices[index];
    // The game applies the saved value to the engine on its next update.
    static_cast<void>(context_.Save(candidate));
    RefreshControls();
    context_.RefreshStatus();
}

void OptionsDisplay::SelectNotation(const std::size_t index)
{
    auto candidate = context_.Settings().Values();
    candidate.notation = index == 1 ? TextNotation::Romanized : TextNotation::First;
    // Screens read the saved value, so a failed save leaves the shown notation unchanged.
    static_cast<void>(context_.Save(candidate));
    RefreshControls();
    context_.RefreshStatus();
}

void OptionsDisplay::SelectWindowMode(const std::size_t index)
{
    auto *window = context_.Window();
    if (!window)
        return;
    const auto previous = window->Mode();
    const auto mode = index == 1 ? WindowMode::Borderless : WindowMode::Windowed;
    if (!window->SetMode(mode, context_.StatusDetail()))
        context_.SetStatus(OptionsStatus::WindowFailed);
    else
    {
        auto candidate = context_.Settings().Values();
        candidate.windowMode = mode;
        if (!context_.Save(candidate))
        {
            std::string error;
            if (!window->SetMode(previous, error))
                context_.StatusDetail() += " | Restore failed: " + error;
        }
    }
    RefreshControls();
    context_.RefreshStatus();
}

void OptionsDisplay::SelectResolution(const std::size_t index)
{
    auto *window = context_.Window();
    if (!window || index >= resolutions_.size())
        return;
    const auto previous = window->ClientSize();
    const auto size = resolutions_[index];
    if (!window->SetClientSize(size, context_.StatusDetail()))
        context_.SetStatus(OptionsStatus::WindowFailed);
    else
    {
        auto candidate = context_.Settings().Values();
        candidate.windowWidth = size.width;
        candidate.windowHeight = size.height;
        if (!context_.Save(candidate))
        {
            std::string error;
            if (!window->SetClientSize(previous, error))
                context_.StatusDetail() += " | Restore failed: " + error;
        }
    }
    RefreshControls();
    context_.RefreshStatus();
}

OptionsPointer OptionsDisplay::ProcessPointer(const InputState &input, const std::optional<Point> canvasPointer,
                                              const NodeId hoveredNode)
{
    for (auto &slider : sliders_)
        if (slider.IsDragging())
            return OptionsPointer::Sliding;
    return ProcessPositionDrag(input, canvasPointer, hoveredNode) ? OptionsPointer::Consumed : OptionsPointer::Free;
}

void OptionsDisplay::HandleKey(const std::uint16_t virtualKey)
{
    EditPosition(virtualKey);
}

void OptionsDisplay::CancelKeyboardEdit()
{
    positionEdit_.reset();
    replacePositionDraft_ = false;
    if (positionBox_)
        RefreshPositionControls();
}

void OptionsDisplay::AppendCombos(std::vector<Visual2DNode *> &combos) const
{
    combos.insert(combos.end(), {skinCombo_, resolutionCombo_, notationCombo_, renderRateCombo_, windowModeCombo_});
}

void OptionsDisplay::OnToggle()
{
    for (auto &slider : sliders_)
        slider.Stop();
    positionDrag_.reset();
}

void OptionsDisplay::OnOpened()
{
    RefreshSkinSets();
    RefreshControls();
}

void OptionsDisplay::OnClosed()
{
    // Only toggling stops a screen position drag; after Escape it still moves the window on its release.
    for (auto &slider : sliders_)
        slider.Stop();
}

void OptionsDisplay::Shutdown() noexcept
{
    skinLabel_ = skinCombo_ = nullptr;
    skinNames_.clear();
    resolutionLabel_ = resolutionCombo_ = nullptr;
    resolutions_.clear();
    windowModeLabel_ = windowModeCombo_ = nullptr;
    notationLabel_ = notationCombo_ = nullptr;
    renderRateLabel_ = renderRateCombo_ = nullptr;
    for (auto &slider : sliders_)
        slider.Shutdown();
    positionLabel_ = positionBox_ = positionMonitor_ = positionPicture_ = positionCenter_ = nullptr;
    positionFields_ = {};
    positionDrag_.reset();
    positionEdit_.reset();
    positionDraft_.clear();
    replacePositionDraft_ = false;
}
