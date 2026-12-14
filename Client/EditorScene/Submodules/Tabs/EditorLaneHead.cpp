#include "EditorLaneHead.h"
#include "Presentation/DisplayText.h"
#include <cmath>
#include <format>
#include <string>
using namespace PhantomCore;

namespace
{
    // The caption row with the count at its right end, and the Spacing row at the bottom with the −/+ steps around the
    // value at the right end.
    constexpr float CaptionRowHeight = 44, Inset = 16, RightInset = 8, CountWidth = 60;
    constexpr float StepSize = 24, SpacingWidth = 44, SpacingBottom = 12;
} // namespace

void EditorLaneHead::StepSpacing(EditorWorkspace &state, const int direction)
{
    if (const auto next = EditorScoreState::NextSpacing(state.Score().realtimeZoom, direction))
        state.ReportRefusal(state.SetRealtimeZoom(*next));
}

void EditorLaneHead::Declare(EditorForm &heads, const Rect head)
{
    const auto &looks = view_.Theme().Compose();
    const float right = head.x + head.width - RightInset, stepTop = head.y + head.height - SpacingBottom - StepSize;
    const float widerX = right - StepSize, spacingX = widerX - SpacingWidth, narrowerX = spacingX - StepSize;
    controls_.row = heads.Button({head.x, head.y, head.width, CaptionRowHeight}, L"", looks.laneRow,
                                 [](const EditorActionContext &context) { context.state.ClosePanel(); });
    controls_.caption = heads.Label({head.x + Inset, head.y, right - CountWidth - Inset - head.x, CaptionRowHeight},
                                    L"", looks.laneCaption);
    controls_.count = heads.Label({right - CountWidth, head.y, CountWidth, CaptionRowHeight}, L"", looks.laneValue,
                                  TextAlignment::Trailing);
    controls_.spacingCaption =
        heads.Label({head.x + Inset, stepTop, narrowerX - Inset - head.x, StepSize}, L"", looks.laneSpacingCaption);
    controls_.narrower = heads.Button({narrowerX, stepTop, StepSize, StepSize}, std::wstring(display_text::Minus),
                                      looks.laneStep,
                                      [](const EditorActionContext &context) { StepSpacing(context.state, -1); });
    controls_.spacing = heads.Label({spacingX, stepTop, SpacingWidth, StepSize}, L"", looks.laneSpacing,
                                    TextAlignment::Center);
    controls_.wider =
        heads.Button({widerX, stepTop, StepSize, StepSize}, std::wstring(display_text::Plus), looks.laneStep,
                     [](const EditorActionContext &context) { StepSpacing(context.state, 1); });
}

void EditorLaneHead::Show(EditorForm &heads) const
{
    heads.SetText(controls_.caption, std::wstring(texts_->Get("Editor.channelNotes")));
    heads.SetText(controls_.count, std::to_wstring(state_->Document().HeadCount()));
    heads.SetText(controls_.spacingCaption, std::wstring(Texts().realtimeZoom));
    heads.SetText(controls_.spacing, std::format(L"{}%", std::lround(state_->Score().realtimeZoom * 100)));
}
