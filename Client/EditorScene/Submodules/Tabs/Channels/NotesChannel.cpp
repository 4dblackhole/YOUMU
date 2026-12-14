#include "NotesChannel.h"
#include "Presentation/DisplayText.h"
#include <cmath>
#include <format>
#include <string>
using namespace PhantomCore;

namespace layout = editor_layout;

namespace
{
    // The lane head: its caption row with the count at the right end, and the Spacing row at its bottom with the −/+
    // steps around the value at the right end.
    constexpr float CaptionRowHeight = 44, Inset = 16, RightInset = 8, CountWidth = 60;
    constexpr float StepSize = 24, SpacingWidth = 44, SpacingBottom = 12, MarkWidth = 4;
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
    constexpr float Top = layout::LaneTop, Right = layout::HeadWidth - RightInset;
    constexpr float StepTop = Top + layout::LaneHeight - SpacingBottom - StepSize;
    constexpr float WiderX = Right - StepSize, SpacingX = WiderX - SpacingWidth, NarrowerX = SpacingX - StepSize;
    // The caption row opens the Notes panel; the spacing steps below keep their own presses.
    lane_.row = heads.Button({0, Top, layout::HeadWidth, CaptionRowHeight}, L"", looks.laneCaption,
                             PanelToggle(channel_));
    lane_.caption = heads.Label({Inset, Top, Right - CountWidth - Inset, CaptionRowHeight}, L"",
                                looks.laneCaption.text);
    lane_.mark = heads.Box({0, Top, MarkWidth, layout::LaneHeight}, looks.headMark);
    lane_.value = heads.Label({Right - CountWidth, Top, CountWidth, CaptionRowHeight}, L"", looks.laneValue,
                              TextAlignment::Trailing);
    lane_.spacingCaption = heads.Label({Inset, StepTop, NarrowerX - Inset, StepSize}, L"", looks.laneSpacingCaption);
    lane_.narrower = heads.Button({NarrowerX, StepTop, StepSize, StepSize}, std::wstring(display_text::Minus),
                                  looks.laneStep,
                                  [](const EditorActionContext &context) { StepSpacing(context.state, -1); });
    lane_.spacing = heads.Label({SpacingX, StepTop, SpacingWidth, StepSize}, L"", looks.laneSpacing,
                                TextAlignment::Center);
    lane_.wider = heads.Button({WiderX, StepTop, StepSize, StepSize}, std::wstring(display_text::Plus),
                               looks.laneStep,
                               [](const EditorActionContext &context) { StepSpacing(context.state, 1); });
}

void NotesChannel::ShowHead(EditorForm &heads, const MusicalPosition cursor)
{
    heads.SetVisible(lane_.mark, state_->Panel() == channel_);
    heads.SetText(lane_.caption, std::wstring(texts_->Get(CaptionKey())));
    heads.SetText(lane_.value, HeadValue(cursor));
    heads.SetText(lane_.spacingCaption, std::wstring(Texts().realtimeZoom));
    heads.SetText(lane_.spacing, std::format(L"{}%", std::lround(state_->Score().realtimeZoom * 100)));
}
