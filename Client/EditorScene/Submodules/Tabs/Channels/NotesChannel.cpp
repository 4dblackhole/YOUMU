#include "NotesChannel.h"
#include "Presentation/DisplayText.h"
#include <cmath>
#include <format>
#include <string>
#include <tuple>
using namespace PhantomCore;

namespace layout = editor_layout;

namespace
{
    // The lane head: its caption row, the count at its right end, the Spacing caption and the −/+ steps under it.
    constexpr float CaptionRowHeight = 40, Inset = 8, RightInset = 10, CountTop = 10, CountWidth = 60, CountHeight = 20;
    constexpr float SpacingCaptionTop = 78, SpacingCaptionWidth = 100, SpacingCaptionHeight = 16;
    constexpr float StepWidth = 30, StepHeight = 28, StepBottom = 14, MarkWidth = 4;
} // namespace

std::wstring NotesChannel::HeadValue(MusicalPosition) const
{
    return std::to_wstring(state_->Document().HeadCount());
}

void NotesChannel::DrawPanel(PhantomCore::Rect)
{
    state_->Mode().DrawNotePanel(view_, *state_, *texts_);
}

void NotesChannel::StepSpacing(EditorWorkspace &state, const int direction)
{
    if (const auto next = EditorScoreState::NextSpacing(state.Score().realtimeZoom, direction))
        state.ReportRefusal(state.SetRealtimeZoom(*next));
}

void NotesChannel::DeclareHead(EditorForm &heads)
{
    // The lane's cobalt picture is drawn on the surface under these controls.
    const auto &looks = view_.Theme().Editor();
    std::tie(columnLook_, columnOpenLook_) = ColumnLooks(looks.laneColumn, looks.laneColumnOpen);
    shownOpen_.reset();
    const float top = layout::LaneTop, h = layout::LaneHeight;
    const float left = layout::HeadButtonWidth + Inset, right = layout::HeadWidth - RightInset;
    const float stepTop = top + h - StepBottom - StepHeight;
    lane_.column = heads.Button({0, top, layout::HeadButtonWidth, h}, L"", columnLook_, PanelToggle(channel_));
    lane_.mark = heads.Box({0, top, MarkWidth, h}, looks.headMark);
    // The caption row opens the Notes panel too; the spacing steps below keep their own presses.
    lane_.caption = heads.Button({layout::HeadButtonWidth, top, layout::HeadWidth - layout::HeadButtonWidth,
                                  CaptionRowHeight},
                                 L"", looks.laneCaption, PanelToggle(channel_));
    lane_.value = heads.Label({right - CountWidth, top + CountTop, CountWidth, CountHeight}, L"", looks.laneValue,
                              TextAlignment::Trailing);
    lane_.spacingCaption = heads.Label({left, top + SpacingCaptionTop, SpacingCaptionWidth, SpacingCaptionHeight}, L"",
                                       looks.laneSpacingCaption);
    lane_.narrower = heads.Button({left, stepTop, StepWidth, StepHeight}, std::wstring(display_text::Minus),
                                  looks.laneStep,
                                  [](const EditorActionContext &context) { StepSpacing(context.state, -1); });
    lane_.spacing = heads.Label({left + StepWidth, stepTop, right - StepWidth * 2 - left, StepHeight}, L"",
                                looks.laneSpacing, TextAlignment::Center);
    lane_.wider = heads.Button({right - StepWidth, stepTop, StepWidth, StepHeight}, std::wstring(display_text::Plus),
                               looks.laneStep,
                               [](const EditorActionContext &context) { StepSpacing(context.state, 1); });
}

void NotesChannel::ShowHead(EditorForm &heads, const MusicalPosition cursor)
{
    ShowOpen(heads, lane_.column, lane_.mark);
    heads.SetText(lane_.caption, std::wstring(texts_->Get(CaptionKey())));
    heads.SetText(lane_.value, HeadValue(cursor));
    heads.SetText(lane_.spacingCaption, std::wstring(Texts().realtimeZoom));
    heads.SetText(lane_.spacing, std::format(L"{}%", std::lround(state_->Score().realtimeZoom * 100)));
}
