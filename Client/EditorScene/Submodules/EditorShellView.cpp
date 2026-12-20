#include "EditorView.h"
#include "Presentation/UiKit.h"
#include <algorithm>
#include <cmath>
using namespace PhantomCore;

namespace
{
    // A rate step: 0.05, or 0.25 with Shift; the rate stays on the 0.05 grid.
    constexpr double FineRateStep = .05, CoarseRateStep = .25, RateGrid = 20;
} // namespace

EditorShellCommands EditorView::ShellCommands()
{
    // Each reaches the view through the context it is lent, like every EditorAction (it captures nothing).
    return {[](const EditorActionContext &context) { context.view.leaveRequested_ = true; },
            [](const EditorActionContext &context) { static_cast<void>(context.view.SaveDocument()); },
            {[](const EditorActionContext &context) { context.state.ReportRefusal(context.state.TogglePlayback()); },
             [](const EditorActionContext &context) { context.view.StepPlaybackRate(-1, context.view.shiftDown_); },
             [](const EditorActionContext &context) { context.view.StepPlaybackRate(1, context.view.shiftDown_); },
             [](const EditorActionContext &context) {
                 context.state.ReportRefusal(context.state.SetPlaybackRate(1));
             }}};
}

void EditorView::StepPlaybackRate(int direction, bool coarse)
{
    const double step = coarse ? CoarseRateStep : FineRateStep;
    const double next = std::round((state_->PlaybackRate() + step * direction) * RateGrid) / RateGrid;
    state_->ReportRefusal(state_->SetPlaybackRate(std::clamp(next, EditorPlayback::MinimumRate, EditorPlayback::MaximumRate)));
}

void EditorView::SyncInputControls()
{
    const auto current = static_cast<std::size_t>(state_->Tab());
    for (std::size_t index = 0; index < tabs_.size(); ++index)
        tabs_[index]->SyncInput(index == current && !buildFailed_);
    const bool showDivision = divisionRect_.has_value() && !buildFailed_;
    if (divisionSliderNode_->IsVisible() != showDivision)
    {
        if (!showDivision)
            ReleaseControls();
        divisionSliderNode_->SetVisible(showDivision);
        pointer_.InvalidateHitTest();
    }
    if (showDivision)
        PlaceNode(*divisionSliderNode_, *divisionRect_);
    if (divisionTheme_ != theme_->Revision())
    {
        divisionTheme_ = theme_->Revision();
        ui_kit::SliderOf(*divisionSliderNode_).SetStyle(theme_->Editor().division);
    }
    SyncDivisionSlider();
}

void EditorView::SyncDivisionSlider()
{
    ui_kit::SliderOf(*divisionSliderNode_).SetValue(
        static_cast<float>(EditorScoreState::SliderDivision(state_->Score().division)));
}
