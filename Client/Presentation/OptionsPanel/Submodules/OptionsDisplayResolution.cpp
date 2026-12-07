#include "OptionsDisplay.h"
#include "OptionsPanelStyle.h"
#include <algorithm>
#include <cmath>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    // The smallest window the boxes take; the largest is the monitor (or the graphics limit without one).
    constexpr std::uint32_t MinimumWidth = 256, MinimumHeight = 144, LargestExtent = 16384;
    // Width and height row: a side letter and a number box each, as wide as half the field.
    constexpr float SideLetterWidth = 18, SideGap = 12;
    constexpr float SideBoxWidth = (FieldWidth - SideGap) * 0.5F;
    // A drag moves a pixel per Canvas unit, after the same threshold as the offset box.
    constexpr float SidePixelsPerStep = 1.0F, SideDragThreshold = 4.0F;
    constexpr std::size_t WidthSide = 0, HeightSide = 1;
    constexpr std::array SideNames{"Width", "Height"};
    constexpr std::array SideLetters{L"W", L"H"};

    [[nodiscard]] std::uint32_t &SideOf(WindowResolution &size, const std::size_t side) noexcept
    {
        return side == WidthSide ? size.width : size.height;
    }
    [[nodiscard]] NumberBoxRange SideRange(const std::uint32_t minimum, const std::uint32_t monitor) noexcept
    {
        return {static_cast<double>(minimum), static_cast<double>(std::max(minimum, monitor)), 1, 0};
    }
} // namespace

void OptionsDisplay::CreateResolutionControls()
{
    resolutionCombo_ = &CreateComboField("Resolution", resolutionLabel_, {}, ResolutionControlHeight);
    auto &content = context_.Content();
    const float contentHeight = context_.ContentHeight();
    const Rect combo = resolutionCombo_->Bounds();
    // The row under the drop-down, in the content's top-left coordinates.
    const float rowTop = contentHeight - combo.y + PositionRowGap;
    for (std::size_t side = 0; side < resolutionBoxes_.size(); ++side)
    {
        const std::string name = std::string("Options.Resolution.") + SideNames[side];
        auto look = NumberBoxLook(context_.Theme(), SideBoxWidth - SideLetterWidth, L"");
        look.caption = {context_.Theme().Fonts().TextSet(), 13, 600, LabelColor};
        look.captionWidth = SideLetterWidth;
        look.captionGap = 0;
        look.pixelsPerStep = SidePixelsPerStep;
        look.dragThreshold = SideDragThreshold;
        const float left = ContentLeft + static_cast<float>(side) * (SideBoxWidth + SideGap);
        auto &box = CreateNumberBox(content, TopLeft({left, rowTop, SideBoxWidth, ControlHeight}, contentHeight),
                                    SideRange(side == WidthSide ? MinimumWidth : MinimumHeight, LargestExtent), 0,
                                    std::move(look), name);
        RequireComponent<NumberBoxComponent>(box).SetCaption(SideLetters[side]);
        AddFieldLine(content,
                     TopLeft({left + SideLetterWidth, rowTop, SideBoxWidth - SideLetterWidth, ControlHeight}, contentHeight),
                     box.ZIndex(), name + ".Line");
        resolutionBoxes_[side] = &box;
    }
}

void OptionsDisplay::RefreshResolutionControls()
{
    const auto &texts = context_.Texts();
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
    catch (const std::exception &error) // style-allow(catch): the display-mode query throws on a driver failure; shown in the status line.
    {
        context_.SetStatus(OptionsStatus::WindowFailed);
        context_.StatusDetail() = error.what();
    }
    std::vector<std::wstring> names;
    for (const auto size : resolutions_)
        names.push_back(std::to_wstring(size.width) + L" × " + std::to_wstring(size.height));
    // A size the monitor does not list (typed in the boxes, or saved on another monitor) is the last, Custom, item.
    if (std::ranges::find(resolutions_, current) == resolutions_.end())
    {
        resolutions_.push_back(current);
        names.push_back(texts.Format("Options.resolutionCustom", current.width, current.height));
    }
    auto &combo = ui_kit::DropdownOf(*resolutionCombo_);
    combo.SetItems(std::move(names));
    combo.SetSelectedIndex(static_cast<std::size_t>(std::ranges::find(resolutions_, current) - resolutions_.begin()));
    resolutionCombo_->SetEnabled(window != nullptr);
    const std::optional<WindowResolution> monitor = window ? window->MonitorSize() : std::nullopt;
    const WindowResolution largest = monitor.value_or(WindowResolution{LargestExtent, LargestExtent});
    for (std::size_t side = 0; side < resolutionBoxes_.size(); ++side)
    {
        auto &box = ResolutionBox(side);
        box.SetRange(side == WidthSide ? SideRange(MinimumWidth, largest.width) : SideRange(MinimumHeight, largest.height));
        // Only a value that differs is set again: a box that has just taken the keyboard keeps its text and selection.
        // (A box giving the keyboard up still reports IsEditing until the keyboard's next turn.)
        const double shown = side == WidthSide ? current.width : current.height;
        if (box.Value() != shown)
            box.SetValue(shown);
        resolutionBoxes_[side]->SetEnabled(window != nullptr);
    }
}

void OptionsDisplay::SelectResolution(const std::size_t index)
{
    if (index < resolutions_.size())
        ApplyResolution(resolutions_[index]);
}

bool OptionsDisplay::ProcessResolutionAction(const Action &action)
{
    const auto found = std::ranges::find_if(resolutionBoxes_, [&](const Visual2DNode *box) {
        return box != nullptr && action.source == box->Id();
    });
    if (found == resolutionBoxes_.end())
        return false;
    const auto side = static_cast<std::size_t>(found - resolutionBoxes_.begin());
    const auto type = action.Type();
    if (type == ActionType::ValueChanged)
        context_.CollapseCombos();
    else if (action.FocusGained() == true)
    {
        // The keys are this box's: other typing ends, the other box's waiting step applies first.
        context_.CancelOtherKeyboardEdits(*this);
        EndPositionEdit();
        ApplyPendingResolution();
    }
    else if (action.FocusGained() == false)
        ApplyPendingResolution();
    if (type != ActionType::ValueCommitted)
        return true;
    auto *window = context_.Window();
    if (window == nullptr)
        return true;
    // The other side is the waiting size's, else the window's; the box keeps its value whole and in range.
    WindowResolution size = pendingResolution_.value_or(window->ClientSize());
    SideOf(size, side) = static_cast<std::uint32_t>(std::llround(action.Value().value_or(0.0)));
    if (ResolutionBox(side).IsEditing())
    {
        pendingResolution_ = size;
        return true;
    }
    pendingResolution_.reset();
    ApplyResolution(size);
    return true;
}

void OptionsDisplay::ApplyResolution(const WindowResolution size)
{
    auto *window = context_.Window();
    if (!window)
        return;
    const auto previous = window->ClientSize();
    if (size == previous)
    {
        RefreshControls();
        return;
    }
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

void OptionsDisplay::ApplyPendingResolution()
{
    const std::optional<WindowResolution> pending = std::exchange(pendingResolution_, std::nullopt);
    if (pending)
        ApplyResolution(*pending);
}

void OptionsDisplay::EndResolutionEdit()
{
    ApplyPendingResolution();
    auto *window = context_.Window();
    const auto &saved = context_.Settings().Values();
    const auto current = window ? window->ClientSize() : WindowResolution{saved.windowWidth, saved.windowHeight};
    for (std::size_t side = 0; side < resolutionBoxes_.size(); ++side)
    {
        if (resolutionBoxes_[side] == nullptr)
            continue;
        auto &box = ResolutionBox(side);
        if (!box.IsEditing())
            continue;
        box.SetValue(side == WidthSide ? current.width : current.height);
        box.ReleaseFocus();
    }
}

NumberBoxComponent &OptionsDisplay::ResolutionBox(const std::size_t side) const
{
    return RequireComponent<NumberBoxComponent>(*resolutionBoxes_[side]);
}

bool OptionsDisplay::ResolutionBoxDragging() const
{
    return std::ranges::any_of(resolutionBoxes_, [](const Visual2DNode *node) {
        const auto *box = node != nullptr ? node->GetComponent<NumberBoxComponent>() : nullptr;
        return box != nullptr && box->IsDragging();
    });
}
