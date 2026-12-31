#include "OptionsDisplay.h"
#include "OptionsPanelStyle.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace PhantomCore;

using namespace options_ui;

namespace
{
    // The smallest window the boxes take; the largest is the monitor (or the graphics limit without one).
    constexpr std::uint32_t MinimumWidth = 256, MinimumHeight = 144, LargestExtent = 16384;
    // Width and height row: a side letter and a number box each, as wide as half the field.
    constexpr float SideLetterWidth = 18, SideGap = 12;
    constexpr float SideBoxWidth = (FieldWidth - SideGap) * 0.5F;
    // After the drag threshold one Canvas unit is one pixel.
    constexpr float SidePixelsPerStep = 1.0F;
    constexpr std::size_t WidthSide = 0;
    constexpr std::array SideNames{"Width", "Height"};
    constexpr std::array SideLetterKeys{"Options.widthLetter", "Options.heightLetter"};

    [[nodiscard]] std::uint32_t &SideRef(WindowResolution &size, const std::size_t side) noexcept
    {
        return side == WidthSide ? size.width : size.height;
    }
    [[nodiscard]] std::uint32_t SideOf(const WindowResolution size, const std::size_t side) noexcept
    {
        return side == WidthSide ? size.width : size.height;
    }
    // A side's range: from its smallest to the monitor's, or to the window's own side when that is larger (a window
    // moved from a larger monitor shows and keeps its size).
    [[nodiscard]] NumberBoxRange SideRange(const std::size_t side, const std::uint32_t monitor,
                                           const std::uint32_t current)
    {
        const std::uint32_t minimum = side == WidthSide ? MinimumWidth : MinimumHeight;
        const std::uint32_t maximum = std::max({minimum, monitor, current});
        return {static_cast<double>(minimum), static_cast<double>(maximum), 1, 0};
    }
} // namespace

void OptionsDisplay::CreateResolutionControls()
{
    resolutionCombo_ = CreateComboField("Resolution", resolutionLabel_, {}, ResolutionControlHeight);
    auto &content = context_->Content();
    const float contentHeight = context_->ContentHeight();
    // The row under the drop-down, in the content's top-left coordinates.
    const float rowTop = contentHeight - resolutionCombo_->Bounds().y + ControlRowGap;
    for (std::size_t side = 0; side < resolutionBoxes_.size(); ++side)
    {
        const std::string name = std::string("Options.Resolution.") + SideNames[side];
        auto look = NumberBoxLook(context_->Theme(), SideBoxWidth - SideLetterWidth, L"");
        look.caption = {context_->Theme().Fonts().TextSet(), AxisLetterSize, AxisLetterWeight, LabelColor};
        look.captionWidth = SideLetterWidth;
        look.captionGap = 0;
        look.pixelsPerStep = SidePixelsPerStep;
        look.dragThreshold = NumberDragThreshold;
        const float left = ContentLeft + static_cast<float>(side) * (SideBoxWidth + SideGap);
        auto &box = resolutionBoxes_[side];
        box.Create(*context_, TopLeft({left, rowTop, SideBoxWidth, ControlHeight}, contentHeight),
                   SideRange(side, LargestExtent, 0), std::move(look), name, ShownSide(side));
        ui_node::Require<NumberBoxComponent>(box.Node())
            .SetCaption(std::wstring(context_->Texts().Get(SideLetterKeys[side])));
        const Rect line = TopLeft({left + SideLetterWidth, rowTop, SideBoxWidth - SideLetterWidth, ControlHeight},
                                  contentHeight);
        AddFieldLine(content, line, box.Node().ZIndex(), name + ".Line");
    }
}

WindowResolution OptionsDisplay::CurrentResolution() const
{
    const auto &saved = context_->Settings().Values();
    const auto *window = context_->Window();
    return window ? window->ClientSize() : WindowResolution{saved.windowWidth, saved.windowHeight};
}

double OptionsDisplay::ShownSide(const std::size_t side) const
{
    return static_cast<double>(SideOf(CurrentResolution(), side));
}

void OptionsDisplay::ApplySide(const std::size_t side, const double value)
{
    WindowResolution size = CurrentResolution();
    SideRef(size, side) = static_cast<std::uint32_t>(std::llround(value));
    ApplyResolution(size);
}

void OptionsDisplay::RefreshResolutionControls()
{
    const auto &texts = context_->Texts();
    auto *window = context_->Window();
    SetCaption(context_->Fonts(), *resolutionLabel_, std::wstring(Options(texts).resolution));
    resolutions_.clear();
    const auto current = CurrentResolution();
    if (window)
    {
        auto listed = window->DisplayResolutions();
        if (auto *const failure = std::get_if<std::string>(&listed))
        {
            // The monitor's mode query failed: shown in the status, and the list keeps only the current size.
            context_->SetStatus(OptionsStatus::WindowFailed);
            context_->StatusDetail() = std::move(*failure);
        }
        else
            resolutions_ = std::move(std::get<std::vector<WindowResolution>>(listed));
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
        auto &box = resolutionBoxes_[side];
        box.SetRange(SideRange(side, SideOf(largest, side), SideOf(current, side)));
        box.Refresh(static_cast<double>(SideOf(current, side)));
        box.Node().SetEnabled(window != nullptr);
    }
}

// A pick sets both sides, so a step a box still waited for is dropped, not applied first. The size is read before
// the typing ends.
void OptionsDisplay::SelectResolution(const std::size_t index)
{
    if (index >= resolutions_.size())
        return;
    const WindowResolution size = resolutions_[index];
    for (auto &box : resolutionBoxes_)
        static_cast<void>(box.TakePending());
    context_->CancelKeyboardEdit();
    ApplyResolution(size);
}

bool OptionsDisplay::ProcessResolutionAction(const Action &action)
{
    for (std::size_t side = 0; side < resolutionBoxes_.size(); ++side)
    {
        const auto handled = resolutionBoxes_[side].ProcessAction(*context_, *this, action);
        if (!handled)
            continue;
        if (handled->apply)
            ApplySide(side, *handled->apply);
        // The keys are this box's: a position number being typed ends. (The engine reports the other box's focus
        // loss first, so its waiting step has already applied.)
        if (action.FocusGained() == true)
            EndPositionEdit();
        return true;
    }
    return false;
}

void OptionsDisplay::ApplyResolution(const WindowResolution size)
{
    auto *window = context_->Window();
    if (!window)
        return;
    const auto previous = window->ClientSize();
    if (size == previous)
    {
        RefreshControls();
        return;
    }
    // The window says why it refused; a change it made starts with no detail.
    if (auto refused = window->SetClientSize(size))
    {
        context_->StatusDetail() = std::move(*refused);
        context_->SetStatus(OptionsStatus::WindowFailed);
    }
    else
    {
        context_->StatusDetail().clear();
        // Windows may keep the window smaller than asked (its largest tracking size): the size it took is saved.
        const auto taken = window->ClientSize();
        auto candidate = context_->Settings().Values();
        candidate.windowWidth = taken.width;
        candidate.windowHeight = taken.height;
        if (!context_->Save(candidate))
        {
            if (const auto restore = window->SetClientSize(previous))
                context_->StatusDetail() += " | Restore failed: " + *restore;
        }
    }
    RefreshControls();
    context_->RefreshStatus();
}
