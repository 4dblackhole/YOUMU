#include "EditorNotesSpacing.h"
#include "Presentation/DisplayText.h"
#include <cmath>
#include <format>
#include <string>
using namespace PhantomCore;

namespace
{
    // The Notes row with the count at its right end, and the Spacing row with the −/+ steps around the value at the
    // right end.
    constexpr float CountWidth = 60, StepSize = EditorNotesSpacing::StepRowHeight, SpacingWidth = 44;
} // namespace

void EditorNotesSpacing::StepSpacing(EditorWorkspace &state, const int direction)
{
    if (const auto next = EditorScoreState::NextSpacing(state.Score().realtimeZoom, direction))
        state.ReportRefusal(state.SetRealtimeZoom(*next));
}

void EditorNotesSpacing::Declare(EditorForm &heads, const Rect head)
{
    // The Tools' own looks: their captions, their numbers and their step buttons.
    const auto &looks = view_->Theme().Compose();
    const float right = head.x + head.width, stepTop = head.y + RowHeight + RowGap;
    const float widerX = right - StepSize, spacingX = widerX - SpacingWidth, narrowerX = spacingX - StepSize;
    controls_.row = heads.Button({head.x, head.y, head.width, RowHeight}, L"", looks.headRow,
                                 [](const EditorActionContext &context) { context.state.ClosePanel(); });
    controls_.caption =
        heads.Label({head.x, head.y, head.width - CountWidth, RowHeight}, L"", looks.beatCaption);
    controls_.count = heads.Label({right - CountWidth, head.y, CountWidth, RowHeight}, L"", looks.beatValue,
                                  TextAlignment::Trailing);
    controls_.spacingCaption =
        heads.Label({head.x, stepTop, narrowerX - head.x, StepSize}, L"", looks.beatCaption);
    controls_.narrower = heads.Button({narrowerX, stepTop, StepSize, StepSize}, std::wstring(display_text::Minus),
                                      looks.toggle,
                                      [](const EditorActionContext &context) { StepSpacing(context.state, -1); });
    controls_.spacing = heads.Label({spacingX, stepTop, SpacingWidth, StepSize}, L"", looks.beatValue,
                                    TextAlignment::Center);
    controls_.wider =
        heads.Button({widerX, stepTop, StepSize, StepSize}, std::wstring(display_text::Plus), looks.toggle,
                     [](const EditorActionContext &context) { StepSpacing(context.state, 1); });
}

void EditorNotesSpacing::Show(EditorForm &heads) const
{
    heads.SetText(controls_.caption, std::wstring(texts_->Get("Editor.channelNotes")));
    heads.SetText(controls_.count, std::to_wstring(state_->Document().HeadCount()));
    heads.SetText(controls_.spacingCaption, std::wstring(Texts().realtimeZoom));
    heads.SetText(controls_.spacing, std::format(L"{}%", std::lround(state_->Score().realtimeZoom * 100)));
}
